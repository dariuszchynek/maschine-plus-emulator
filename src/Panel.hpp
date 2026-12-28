#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>
#include <iterator>

namespace mp {
using Bytes = std::vector<uint8_t>;
using Frame = std::array<uint32_t,480*272>; // XRGB8888, row-major
inline constexpr const char* bits[] = {
 "ENTER","PEDAL_PRESENT","UP","RIGHT","DOWN","LEFT","SHIFT","SOFT8",
 "A","B","C","D","E","F","G","H",
 "NOTES","VOLUME","SWING","TEMPO","NOTE_REPEAT","LOCK","FOOT_TIP","FOOT_RING",
 "PAD_MODE","KEYBOARD","CHORDS","STEP","FIXED_VEL","SCENE","PATTERN","EVENTS",
 "MIC_PRESENT","VARIATION","DUPLICATE","SELECT","SOLO","MUTE","PITCH","MOD",
 "PERFORM","RESTART","ERASE","TAP","FOLLOW","PLAY","REC","STOP",
 "MACRO","SETTINGS","PAGE_RIGHT","SAMPLING","MIXER","PLUGIN","","",
 "CHANNEL","IDEAS","BROWSER","PAGE_LEFT","FILE","AUTO","","DC_PRESENT",
 "SOFT1","SOFT2","SOFT3","SOFT4","SOFT5","SOFT6","SOFT7","TOUCH_4D",
 "TOUCH8","TOUCH7","TOUCH6","TOUCH5","TOUCH4","TOUCH3","TOUCH2","TOUCH1"
};
inline constexpr const char* keys[] = {
 "CHANNEL","PLUGIN","IDEAS","MIXER","BROWSER","SAMPLING","PAGE_LEFT","PAGE_RIGHT",
 "FILE","SETTINGS","AUTO","MACRO","SOFT1","SOFT2","SOFT3","SOFT4","SOFT5","SOFT6","SOFT7","SOFT8",
 "VOLUME","SWING","NOTE_REPEAT","TEMPO","LOCK","PITCH","MOD","PERFORM","NOTES",
 "A","B","C","D","E","F","G","H","RESTART","ERASE","TAP","FOLLOW","PLAY","REC","STOP","SHIFT",
 "FIXED_VEL","PAD_MODE","KEYBOARD","CHORDS","STEP","SCENE","PATTERN","EVENTS","VARIATION","DUPLICATE",
 "SELECT","SOLO","MUTE","UP","LEFT","RIGHT","DOWN"
};
static_assert(std::size(bits)==80 && std::size(keys)==62);
inline constexpr uint32_t palette[] = {
 0,0xff4047,0xff7629,0xff9931,0xffbf43,0xffea52,0xa6ec49,0x44e776,
 0x36e6a2,0x3ce2e5,0x42baff,0x5086ff,0x7967ff,0xab62fc,0xd449fc,0xf462ce,
 0xff547f,0xe6887f,0xffb792,0xffd5a5,0xf1df9b,0xc0e2a4,0x95e3ae,0x99decc,
 0x88e2ef,0x9dc6ff,0xb6b8fc,0xc8acec,0xf0acd8,0xffb0b8,0xbcc4d0,0xffffff
};
inline int bounded(int v,int lo,int hi){
 if(v<lo||v>hi) throw std::invalid_argument("out of range");
 return v;
}
inline int bit(const std::string& name){
 for(int i=0;i<80;i++) if(!name.empty() && name==bits[i]) return i;
 throw std::invalid_argument("unknown control: "+name);
}
inline int wire(int n){return (bounded(n,1,16)-1)^12;}
inline std::string lampName(int i){
 bounded(i,0,102);
 if(i<62)return keys[i];
 if(i<87)return "STRIP"+std::to_string(i-61);
 return "PAD"+std::to_string(1+((i-87)^12));
}
inline int lamp(const std::string& name){
 for(int i=0;i<103;i++) if(lampName(i)==name)return i;
 throw std::invalid_argument("unknown LED: "+name);
}
struct Event { uint64_t serial; std::string name; int value; Bytes packet;
    int64_t micros=std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
};
struct Panel {
 std::array<bool,80> held{};
 std::array<int,16> velocity{}, pressure{};
 std::array<int,8> knobs{};
 std::array<int,2> strip{};
 std::array<int,4> analog{}; // pedal, mic, phones, line
 std::array<uint8_t,103> leds{};
 std::array<std::optional<uint8_t>,103> overrides{};
 std::array<Frame,2> frames{};
 std::array<bool,2> external{};
 std::deque<Event> history;
 uint64_t serial=0;
 int wheel=0, page=0, lastPad=0, lastVelocity=0;
 uint16_t stamp=0;
 // Hook for native firmware. Called synchronously on the main thread.
 std::function<void(Panel&,const Event&)> onInput;
 std::function<void(Panel&,double)> onTick;
 std::function<void(int,int,uint64_t)> onHit;
 std::string sdRoot;
 Panel(){held[63]=true; refresh();}
 void reset(){
    auto hit=std::move(onHit);auto card=std::move(sdRoot);
    auto seq=serial;
    *this=Panel();
    serial=seq; onHit=std::move(hit);sdRoot=std::move(card);
    emit("RESET",0,controls());
 }
 Bytes controls()const{
    Bytes b(42);
    b[0]=1;
    for(int i=0;i<80;i++) if(held[i]) b[1+i/8]|=1u<<(i%8);
    b[11]=wheel;
    int pos=12;
    auto word=[&](int n){b[pos++]=n&255; b[pos++]=(n>>8)&255;};
    for(int v:knobs)word(v);
    word(stamp); for(int v:strip)word(v); for(int v:analog)word(v);
    return b;
 }
 void refresh(){
    leds.fill(0);
    for(int i=0;i<62;i++) if(held[bit(keys[i])])leds[i]=126;
    for(int i=0;i<8;i++){
        constexpr int groups[]={3,8,12,11,15,16,2,2};
        leds[29+i]=(groups[i]<<2)|(held[8+i]?2:0);
        leds[12+i]=held[bit(keys[12+i])]||page==i?126:0;
    }
    for(int i=0;i<25;i++)if(i*4095<strip[0]*25)leds[62+i]=38;
    constexpr int colors[]={9,15,8,8,15,15,20,8,11,11,11,11,2,2,2,2};
    for(int i=0;i<16;i++)leds[87+wire(i+1)]=(colors[i]<<2)|(velocity[i]?2:0);
    for(int i=0;i<103;i++)if(overrides[i])leds[i]=*overrides[i];
 }
 void emit(std::string name,int value,Bytes packet){
    if(history.size()==256)history.pop_front();
    history.push_back({++serial,std::move(name),value,std::move(packet)});
    refresh();
    if(onInput)onInput(*this,history.back());
 }
 void button(const std::string& name,bool down){
    int i=bit(name);
    if(held[i]==down)return;
    held[i]=down;
    if(down)for(int j=0;j<8;j++)if(name==keys[j+12])page=j;
    emit(name,down,controls());
 }
 void pad(int n,int type,int value){
    int id=wire(n), i=n-1;
    bounded(value,0,4095);
    if(type==1){
        bounded(value,1,4095);
        velocity[i]=pressure[i]=value; lastPad=n; lastVelocity=value;
    }else if(type==3){
        if(!velocity[i])return;
        velocity[i]=pressure[i]=value=0;
    }else if(type==4 && velocity[i]) pressure[i]=value;
    else throw std::invalid_argument("pressure requires a held pad");
    Bytes packet(64); packet[0]=2; packet[1]=id;
    packet[2]=(type<<4)|(value>>8); packet[3]=value&255;
    emit("PAD"+std::to_string(n)+(type==1?" HIT":type==3?" UP":" PRESSURE"),value,std::move(packet));
    if(type==1&&onHit)onHit(n,value,serial);
 }
 void turn(int n,int delta){
    bounded(n,0,8); bounded(delta,-10000,10000);
    int &v=n?knobs[n-1]:wheel;
    int mod=n?1000:16;
    // Split large turns so wrapped positions have an unambiguous direction.
    while(delta){
        int step=std::clamp(delta,1-mod/2,mod/2-1);
        v=(v+step+mod)%mod; delta-=step;
        emit(n?"KNOB"+std::to_string(n):"4D",step,controls());
    }
 }
 void slide(int a,int b=0){
    strip={bounded(a,0,4095),bounded(b,0,4095)}; ++stamp;
    emit("STRIP",a,controls());
 }
 void setAnalog(int i,int v){
    bounded(i,0,3); analog[i]=bounded(v,0,4095);
    emit(std::array<const char*,4>{"PEDAL","MIC","PHONES","LINE"}[i],v,controls());
 }
 void output(const Bytes& data){
    int offset;
    if(data.size()==63 && data[0]==128)offset=0;
    else if(data.size()==42 && data[0]==129)offset=62;
    else throw std::invalid_argument("expected LED report 80 or 81");
    for(size_t i=1;i<data.size();i++)overrides[offset+i-1]=data[i];
    refresh();
 }
 void setFrame(int screen,const Frame& data){
    frames.at(screen)=data; external.at(screen)=true;
 }
};
} // mp
