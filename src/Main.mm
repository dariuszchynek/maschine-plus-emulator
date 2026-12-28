#import <AppKit/AppKit.h>
#import <AVFoundation/AVFoundation.h>
#import <CoreMIDI/CoreMIDI.h>
#include <atomic>
#include <climits>
#include "Face.hpp"
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <unistd.h>
#include <fcntl.h>
#include <cerrno>
#include <cstring>
#include <mutex>
#include <set>
#include <thread>
#include <memory>
#include <chrono>
#include <cstdlib>
#include <cstdio>
static bool guestMode=false,localMonitor=false;
static double guestStart=0;
static int guestSeconds=0,labRequest=0;
static uint64_t usbFrames=0,usbWindows[2]{},usbMidiOut=0;
static uint32_t usbPeak=0;
static std::string midiLast;
#include "Draw.inc"
#include "Firmware.hpp"

static mp::Panel panel;
static const auto areas=mp::layout();
static double now(){return NSProcessInfo.processInfo.systemUptime;}
static NSString *hexBytes(const mp::Bytes& b){
    static constexpr char digits[]="0123456789abcdef";
    std::string h;
    for(auto byte:b){h+=digits[byte>>4];h+=digits[byte&15];}
    return str(h);
}
static NSArray *numbers(const auto& values){
    NSMutableArray *result=[NSMutableArray array];
    for(auto v:values)[result addObject:@(int(v))];
    return result;
}
static NSDictionary *hostState();
static NSDictionary *snapshot(){
    NSMutableArray *held=[NSMutableArray array];
    NSMutableDictionary *leds=[NSMutableDictionary dictionary];
    for(int i=0;i<80;i++)if(panel.held[i])[held addObject:str(mp::bits[i])];
    for(int i=0;i<103;i++)leds[str(mp::lampName(i))]=@(panel.leds[i]);
    return @{@"host":hostState(),@"seq":@(panel.serial),@"held":held,@"leds":leds,@"knobs":numbers(panel.knobs),
        @"wheel":@(panel.wheel),@"velocity":numbers(panel.velocity),@"pressure":numbers(panel.pressure),
        @"strip":numbers(panel.strip),@"analog":numbers(panel.analog),@"page":@(panel.page+1),
        @"controls_hex":hexBytes(panel.controls()),@"custom_lcd":@[@(panel.external[0]),@(panel.external[1])]};
}
static NSDictionary *executeCommand(NSDictionary *cmd);
static void startEndpoint();
@interface Surface : NSView <NSWindowDelegate>
-(void)clearGesture;
-(void)pointer:(NSString*)action x:(double)x y:(double)y;
@end
static Surface *surface;
#include "Host.inc"
#include "VirtualMachine.inc"
#include "Inspector.inc"
static NSDictionary *hostState(){
    syncAudio();
    return @{@"guest":@(guestMode),@"local_monitor":@(localMonitor),@"usb_frames":@(usbFrames),@"usb_windows":@[@(usbWindows[0]),@(usbWindows[1])],
             @"usb_midi_out":@(usbMidiOut),@"midi_last":str(midiLast),@"audio":@(audioRunning()),@"midi":@(destination!=0),@"sd":cardPath?:@"",
             @"audio_frames":@(renderedFrames.load()),@"signal_frames":@(signalFrames.load())};
}
static std::string binding(unsigned short code){
    switch(code){
      case 6:return "PAD1"; case 7:return "PAD2"; case 8:return "PAD3"; case 9:return "PAD4";
      case 0:return "PAD5"; case 1:return "PAD6"; case 2:return "PAD7"; case 3:return "PAD8";
      case 12:return "PAD9"; case 13:return "PAD10"; case 14:return "PAD11"; case 15:return "PAD12";
      case 18:return "PAD13"; case 19:return "PAD14"; case 20:return "PAD15"; case 21:return "PAD16";
      case 49:return "PLAY";case 53:return "STOP";case 36:return "ENTER";
      case 123:return "LEFT";case 124:return "RIGHT";case 125:return "DOWN";case 126:return "UP";
      default:return "";
    }
}
static void press(const std::string& id,bool down,int v=3200){
    if(id.size()>3 && id.substr(0,3)=="PAD" && id[3]>='0'&&id[3]<='9'){
        panel.pad(std::stoi(id.substr(3)),down?1:3,v);
    }else if(!id.empty())panel.button(id,down);
}
@implementation Surface {
    const mp::Area *_drag;
    std::string _active;
    std::set<std::string> _keyboard;
    double _originY;
    int _lastStep;
    BOOL _physicalShift;
    BOOL _remoteGesture;
}
-(void)toggleHost:(NSMenuItem*)item{
    try {
        if(item.tag==1)setAudio(!audioRunning());
        else if(item.tag==2)setMidi(!destination);
        else setLocalMonitor(!localMonitor);
    }catch(const std::exception& e){NSLog(@"%s",e.what());NSBeep();}
}
-(void)inspectPanel:(id)sender{toggleInspector();}
-(void)machine:(NSMenuItem*)item{
    try{
        if(item.tag==4)stopVM();
        else if(item.tag>=5)requestLab(int(item.tag));
        else startVM(int(item.tag));
    }catch(const std::exception& e){NSLog(@"%s",e.what());NSBeep();}
}
-(BOOL)validateMenuItem:(NSMenuItem*)item{
    if(item.action==@selector(machine:)){
        if(item.tag==4)return vmTask.running;
        if(item.tag>=5)return labAvailable() && (item.tag==5 || bool(labPanel));
        NSDictionary *conf=vmSettings();
        return conf && !vmTask.running && !guestMode && (item.tag!=3 || [conf[@"EFI"] boolValue]);
    }
    if(item.action==@selector(toggleHost:) && item.tag==3){
        item.state=localMonitor?NSControlStateValueOn:NSControlStateValueOff;
        return guestMode;
    }
    if(item.action==@selector(toggleHost:))
        item.state=(item.tag==1?audioRunning():destination!=0)?NSControlStateValueOn:NSControlStateValueOff;
    return YES;
}
-(BOOL)isFlipped{return YES;}
-(BOOL)acceptsFirstResponder{return YES;}
-(BOOL)acceptsFirstMouse:(NSEvent*)e{return YES;}
-(double)scale{return std::min(self.bounds.size.width/mp::W,self.bounds.size.height/mp::H);}
-(NSPoint)origin{
    double s=self.scale;
    return NSMakePoint((self.bounds.size.width-mp::W*s)*.5-mp::X*s,(self.bounds.size.height-mp::H*s)*.5-mp::Y*s);
}
-(NSPoint)point:(NSEvent*)event{
    NSPoint pt=[self convertPoint:event.locationInWindow fromView:nil],o=self.origin;
    return NSMakePoint((pt.x-o.x)/self.scale,(pt.y-o.y)/self.scale);
}
-(const mp::Area*)area:(NSPoint)pt{
    for(auto& a:areas)if(a.contains(pt.x,pt.y))return &a;
    return nullptr;
}
-(void)drawRect:(NSRect)dirty{
    box(self.bounds,rgb(0x121315));
    NSPoint o=self.origin;
    auto c=NSGraphicsContext.currentContext.CGContext;
    CGContextSaveGState(c); CGContextTranslateCTM(c,o.x,o.y); CGContextScaleCTM(c,self.scale,self.scale);
    face(panel,areas,now());
    CGContextRestoreGState(c);
}
-(void)mouseDown:(NSEvent*)e{
    if(labRequest)return;
    [self clearGesture];
    auto pt=[self point:e];
    _drag=[self area:pt]; if(!_drag)return;
    auto& a=*_drag;
    _originY=pt.y; _lastStep=0;
    using K=mp::Kind;
    if(a.kind==K::Strip){[self mouseDragged:e];return;}
    if(a.kind==K::Dial)_active="TOUCH"+std::to_string(a.number);
    else if(a.kind==K::Wheel){
        panel.button("TOUCH_4D",true);
        _active=mp::wheelKey(pt.x-279,pt.y-667);
        if(e.modifierFlags&NSEventModifierFlagOption)_active.clear();
    }else _active=a.id;
    int velocity=a.kind==K::Pad?std::clamp(int(4095*(1-(pt.y-a.y)/a.h)),1,4095):3200;
    press(_active,true,velocity);
    self.needsDisplay=YES;
}
-(void)mouseDragged:(NSEvent*)e{
    if(labRequest)return;
    if(!_drag)return;
    auto& a=*_drag; auto pt=[self point:e]; using K=mp::Kind;
    if(a.kind==K::Dial||a.kind==K::Wheel){
        int next=int(std::lround((_originY-pt.y)/(a.kind==K::Wheel?7.:1.3)));
        if(next!=_lastStep)panel.turn(a.number,std::clamp(next-_lastStep,-10000,10000));
        _lastStep=next;
    }else if(a.kind==K::Strip)panel.slide(std::clamp(int(4095*(pt.x-a.x)/a.w),1,4095));
    else if(a.kind==K::Pad && panel.velocity[a.number-1])
        panel.pad(a.number,4,std::clamp(int(4095*(1-(pt.y-a.y)/a.h)),0,4095));
    self.needsDisplay=YES;
}
-(void)scrollWheel:(NSEvent*)e{
    if(labRequest)return;
    auto a=[self area:[self point:e]];
    if(!a || (a->kind!=mp::Kind::Dial&&a->kind!=mp::Kind::Wheel)||e.scrollingDeltaY==0)return;
    panel.turn(a->number,e.scrollingDeltaY>0?1:-1); self.needsDisplay=YES;
}
-(void)clearGesture{
    _remoteGesture=NO;
    if(!_drag)return;
    press(_active,false);
    if(_drag->kind==mp::Kind::Wheel)panel.button("TOUCH_4D",false);
    if(_drag->kind==mp::Kind::Strip)panel.slide(0);
    _drag=nullptr; _active.clear(); self.needsDisplay=YES;
}
-(void)mouseUp:(NSEvent*)e{[self clearGesture];}
-(void)pointer:(NSString*)action x:(double)x y:(double)y{
    bool down=[action isEqualToString:@"down"],drag=[action isEqualToString:@"drag"];
    if(!down&&!drag&&![action isEqualToString:@"up"])throw std::invalid_argument("unknown pointer action");
    if(down&&_drag)throw std::invalid_argument("pointer already down");
    if(!down&&!_drag)throw std::invalid_argument("no active pointer");
    if(down&&![self area:NSMakePoint(x+mp::X,y+mp::Y)])throw std::invalid_argument("outside controls");
    NSPoint o=self.origin;
    NSPoint pt=NSMakePoint(o.x+(x+mp::X)*self.scale,o.y+(y+mp::Y)*self.scale);
    auto type=down?NSEventTypeLeftMouseDown:drag?NSEventTypeLeftMouseDragged:NSEventTypeLeftMouseUp;
    NSEvent *event=[NSEvent mouseEventWithType:type location:[self convertPoint:pt toView:nil]
                        modifierFlags:0 timestamp:now() windowNumber:self.window.windowNumber
                        context:nil eventNumber:0 clickCount:1 pressure:down?1:0];
    if(down){[self mouseDown:event];_remoteGesture=YES;}
    else if(drag)[self mouseDragged:event];
    else [self mouseUp:event];
}
-(void)keyDown:(NSEvent*)e{
    if(labRequest)return;
    if(e.modifierFlags&NSEventModifierFlagCommand){[super keyDown:e];return;}
    auto k=binding(e.keyCode);
    if(k.empty()||e.isARepeat)return;
    if(_keyboard.insert(k).second)press(k,true);
    self.needsDisplay=YES;
}
-(void)keyUp:(NSEvent*)e{
    auto k=binding(e.keyCode);
    if(_keyboard.erase(k))press(k,false);
    self.needsDisplay=YES;
}
-(void)flagsChanged:(NSEvent*)e{
    BOOL down=(e.modifierFlags&NSEventModifierFlagShift)!=0;
    if(labRequest && down)return;
    if(_physicalShift!=down){panel.button("SHIFT",down);_physicalShift=down;self.needsDisplay=YES;}
}
-(void)windowDidResignKey:(NSNotification*)n{
    // The local user's focus can change between two independent MCP calls.
    if(!_remoteGesture)[self clearGesture];
    for(auto& k:_keyboard)press(k,false);
    _keyboard.clear();
    if(_physicalShift)panel.button("SHIFT",false);
    _physicalShift=NO;
}
-(void)windowWillClose:(NSNotification*)n{[NSApp terminate:nil];}
@end

#include "Endpoint.inc"

int main(int argc,char **argv){
 @autoreleasepool {
    NSApplication *app=[NSApplication sharedApplication];
    [app setActivationPolicy:NSApplicationActivationPolicyRegular];
    NSMenu *bar=[NSMenu new]; NSMenuItem *item=[NSMenuItem new]; [bar addItem:item];
    NSMenu *menu=[NSMenu new];item.submenu=menu;app.mainMenu=bar;
    [menu addItemWithTitle:@"Quit Maschine+ emulator" action:@selector(terminate:) keyEquivalent:@"q"];
    NSRect available=NSScreen.mainScreen.visibleFrame;
    double zoom=std::min((available.size.width-40)/mp::W,(available.size.height-65)/mp::H);
    NSRect rect=NSMakeRect(0,0,mp::W*zoom,mp::H*zoom);
    auto mask=NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskResizable|NSWindowStyleMaskMiniaturizable;
    __attribute__((objc_precise_lifetime)) NSWindow *window=[[NSWindow alloc] initWithContentRect:rect styleMask:mask backing:NSBackingStoreBuffered defer:NO];
    window.releasedWhenClosed=NO; window.title=@"Maschine+ emulator  /  Native";
    window.contentAspectRatio=NSMakeSize(mp::W,mp::H); window.contentMinSize=NSMakeSize(548,500);
    surface=[[Surface alloc] initWithFrame:rect];
    window.contentView=surface; window.delegate=surface;
    [window center]; [window makeFirstResponder:surface];
    NSMenuItem *hostItem=[NSMenuItem new];[bar addItem:hostItem];
    NSMenu *hostMenu=[[NSMenu alloc] initWithTitle:@"Simulator"];hostItem.submenu=hostMenu;
    for(int i=1;i<=3;i++){
        NSMenuItem *toggle=[hostMenu addItemWithTitle:(i==1?@"Audio preview":i==2?@"Virtual MIDI input":@"Monitor local pads during VM") action:@selector(toggleHost:) keyEquivalent:@""];
        toggle.tag=i;toggle.target=surface;
    }
    [hostMenu addItem:NSMenuItem.separatorItem];
    NSMenuItem *inspect=[hostMenu addItemWithTitle:@"Toggle Inspector" action:@selector(inspectPanel:) keyEquivalent:@"i"];
    inspect.target=surface;
    NSMenuItem *vmItem=[NSMenuItem new];[bar addItem:vmItem];
    NSMenu *vmMenu=[[NSMenu alloc] initWithTitle:@"NativeOS"];vmItem.submenu=vmMenu;
    int command=0;
    for(NSString *title in @[@"Start Developer Image",@"Start Demo Lab",@"Start via EFI and barebox",@"Stop VM",@"Save Lab checkpoint",@"Restore Lab checkpoint"]){
        if(command==3 || command==4)[vmMenu addItem:NSMenuItem.separatorItem];
        NSMenuItem *mode=[vmMenu addItemWithTitle:title action:@selector(machine:) keyEquivalent:@""];
        mode.tag=++command;mode.target=surface;
    }
    [NSNotificationCenter.defaultCenter addObserverForName:NSApplicationWillTerminateNotification
            object:app queue:nil usingBlock:^(NSNotification *note){stopVM();}];
    startEndpoint();
    installHost();
    if(cardPath)panel.sdRoot=cardPath.UTF8String;
    installFirmware(panel);
    if(!getenv("MPE_AUTOMATED_PANEL")){
        [window makeKeyAndOrderFront:nil]; [app activateIgnoringOtherApps:YES];
    }
    NSTimer *timer=[NSTimer timerWithTimeInterval:1./30 repeats:YES block:^(NSTimer *timer){
        static int phase=-1;
        static int ticks=0;
        if(inspector.visible && ++ticks%3==0)inspector.contentView.needsDisplay=YES;
        double t=now();
        if(sharedAudio){
            auto prev=usbFrames;
            auto peak=usbPeak;
            syncAudio();
            if((prev!=usbFrames || peak!=usbPeak) && !panel.external[1])surface.needsDisplay=YES;
        }
        if(guestMode && !panel.external[0] && guestSeconds!=int(t-guestStart)){
            guestSeconds=int(t-guestStart);
            surface.needsDisplay=YES;
        }
        if(panel.onTick){panel.onTick(panel,t);surface.needsDisplay=YES;}
        int next=int(fmod(t,1.)*2);
        if(phase!=next){
            phase=next;
            for(auto v:panel.leds)if(v&1){surface.needsDisplay=YES;break;}
        }
    }];
    [NSRunLoop.mainRunLoop addTimer:timer forMode:NSRunLoopCommonModes];
    id activity=[NSProcessInfo.processInfo beginActivityWithOptions:NSActivityUserInitiatedAllowingIdleSystemSleep
                                                        reason:@"Render the local instrument and USB panel"];
    [app run];
    [NSProcessInfo.processInfo endActivity:activity];
    (void)window;
 }
 return 0;
}
