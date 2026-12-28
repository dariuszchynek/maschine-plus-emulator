// The same drawing routine serves the inspector window and MCP captures.
static constexpr int inspectorWidth=1024,inspectorHeight=620;
static void inspectorContent(){
    auto ink=rgb(0xeff4fa),muted=rgb(0x9aaaba),accent=rgb(0x56deca),orange=rgb(0xff9358);
    box(NSMakeRect(0,0,1024,620),rgb(0x11151b));
    auto caption=[&](NSString *s,double x,double y,NSColor *color){
        label(s,x,y,13,color,NSFontWeightSemibold,true);
    };
    for(int i=0;i<2;++i){
        double x=24+i*496;
        caption(i?@"02    RIGHT LCD":@"01    LEFT LCD",x,17,ink);
        caption(panel.external[i]?@"EXTERNAL":@"MONITOR",x+405,17,accent);
        blit(lcd(panel,i),NSMakeRect(x,46,480,272));
    }
    box(NSMakeRect(24,340,480,249),rgb(0x1c232b),8);
    box(NSMakeRect(520,340,480,249),rgb(0x1c232b),8);
    caption(@"INPUT HISTORY",42,356,accent);
    caption(@"VALUE",250,356,muted);
    caption(@"HID    FIRST 8 BYTES",314,356,muted);
    if(panel.history.empty())caption(@"Press a pad or turn a knob",42,399,muted);
    int row=0;
    for(auto it=panel.history.rbegin();it!=panel.history.rend()&&row<8;++it,++row){
        auto y=387+row*24;
        auto raw=hexBytes(it->packet);
        caption(str(it->name),42,y,row?ink:orange);
        caption([NSString stringWithFormat:@"%5d",it->value],250,y,ink);
        caption([raw substringToIndex:std::min<NSUInteger>(16,raw.length)],314,y,muted);
    }
    caption(guestMode?(localMonitor?@"NATIVEOS    /    LOCAL PADS":(sharedAudio?@"NATIVEOS    /    SHARED PCM":@"NATIVEOS    /    USB")):@"NATIVE    /    SAMPLER",538,356,accent);
    caption(audioRunning()?@"AUDIO ON":@"AUDIO OFF",900,356,audioRunning()?accent:muted);
    for(int i=0;i<2;++i){
        double y=390+i*27;
        double level=audioRunning()?(i?rmsPPM.load():peakPPM.load())/1e6:0;
        double db=20*std::log10(std::max(level,.000001));
        caption(i?@"RMS":@"PEAK",538,y,muted);
        box(NSMakeRect(600,y+3,282,10),rgb(0x313d49),3);
        if(db>-60)box(NSMakeRect(600,y+3,282*std::min(1.,(db+60)/60.),10),level>1?orange:accent,3);
        caption(level?[NSString stringWithFormat:@"%5.1f dB",db]:@"  —   dB",900,y,ink);
    }
    auto stat=[&](NSString *name,uint64_t value,int col,int line){
        double x=538+col*226,y=458+line*40;
        caption(name,x,y,muted);
        caption([NSString stringWithFormat:@"%10llu",(unsigned long long)value],x+119,y,ink);
    };
    stat(@"Host frames",renderedFrames.load(),0,0);
    stat(@"USB frames",usbFrames,1,0);
    stat(@"Clipped",clippedFrames.load(),0,1);
    stat(@"Underruns",audioUnderruns(),1,1);
    stat(@"Queued",audioBuffered(),0,2);
    stat(@"Dropped",audioLost(),1,2);
    if(sharedAudio && !localMonitor){
        auto gap=MPE_GET(sharedAudio->bus->max_gap_us)/1000.;
        caption([NSString stringWithFormat:@"Target %4d     Clock %+5d ppm    Max gap %.1f ms",
                 sharedAudio->target.load(),sharedAudio->ppm.load(),gap],538,565,muted);
    }
    caption(destination?@"MIDI IN    ON":@"MIDI IN    OFF",24,596,muted);
    caption([NSString stringWithFormat:@"USB MIDI OUT    %llu",(unsigned long long)usbMidiOut],520,596,muted);
    caption(@"48 kHz",942,596,muted);
}
@interface MPEInspector : NSView
@end
@implementation MPEInspector
-(BOOL)isFlipped{return YES;}
-(void)drawRect:(NSRect)dirty{
    CGContextRef context=NSGraphicsContext.currentContext.CGContext;
    CGContextSaveGState(context);
    CGContextScaleCTM(context,self.bounds.size.width/inspectorWidth,self.bounds.size.height/inspectorHeight);
    CGContextSetInterpolationQuality(context,kCGInterpolationNone);
    inspectorContent();
    CGContextRestoreGState(context);
}
@end
static NSWindow *inspector;
static void toggleInspector(){
    if(!inspector){
        auto rect=NSMakeRect(0,0,inspectorWidth,inspectorHeight);
        auto mask=NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskResizable|NSWindowStyleMaskMiniaturizable;
        inspector=[[NSWindow alloc] initWithContentRect:rect styleMask:mask backing:NSBackingStoreBuffered defer:NO];
        inspector.releasedWhenClosed=NO;
        inspector.title=@"Maschine+ emulator  /  Inspector";
        inspector.contentAspectRatio=rect.size;
        inspector.contentMinSize=NSMakeSize(640,388);
        inspector.contentView=[[MPEInspector alloc] initWithFrame:rect];
        [inspector center];
    }
    if(inspector.visible)[inspector orderOut:nil];
    else [inspector orderFront:nil];
}
