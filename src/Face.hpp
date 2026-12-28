#pragma once
#include "Panel.hpp"
#include <cmath>

namespace mp {
// Drawing space of the NI top-panel illustration, trimmed to the chassis.
constexpr double X=110,Y=14,W=1478,H=1347;
enum class Kind { Key, Soft, Group, Pad, Dial, Wheel, Strip };
struct Area {
    Kind kind;
    double x,y,w,h;
    std::string id,label,sub;
    int number=0;
    bool contains(double a,double b)const{
        if(kind==Kind::Wheel||kind==Kind::Dial)return std::hypot(a-x-w/2,b-y-h/2)<=w/2;
        return a>=x && b>=y && a<x+w && b<y+h;
    }
};
inline std::vector<Area> layout(){
    std::vector<Area> a;
    auto key=[&](int i,double x,double y,double w,double h,std::string title,std::string alt=""){
        a.push_back({Kind::Key,x,y,w,h,keys[i],title,alt});
    };
    constexpr double rows[]={60,134,216,299,354,409};
    const char* names[]={"CHANNEL","PLUG-IN","IDEAS","MIXER","BROWSER","SAMPLING","◀","▶","FILE","SETTINGS","AUTO","MACRO"};
    const char* subs[]={"MIDI","Instance","Song","","+Plug-In","","","","Save","","","Set"};
    for(int i=0;i<12;i++) key(i,157+130*(i%2),rows[i/2],112,(i>=2&&i<=5)?66:39,names[i],subs[i]);
    for(int i=0;i<8;i++){
        a.push_back({Kind::Soft,492+128.55*i,60,110,37,keys[12+i],"","",i+1});
        a.push_back({Kind::Dial,498+128.7*i,463,93,93,"KNOB"+std::to_string(i+1),"","",i+1});
        a.push_back({Kind::Group,159+128.7*(i%4),987+82.5*(i/4),110,65,keys[29+i],keys[29+i],"",i});
    }
    a.push_back({Kind::Wheel,190,578,178,178,"4D","",""});
    key(20,416,589,111,39,"VOLUME","[Velocity]");
    key(21,416,644,111,39,"SWING","[Position]");
    key(23,416,700,111,39,"TEMPO","[Tune]");
    key(22,544,589,112,94,"NOTE REPEAT","Arp");
    key(24,544,700,112,39,"LOCK","Ext Lock");
    const char* modes[]={"PITCH","MOD","PERFORM","NOTES"};
    const char* transport[]={"RESTART","ERASE","TAP","FOLLOW","▶ PLAY","● REC","■ STOP","SHIFT"};
    const char* shifted[]={"Loop","Replace","Metro","Grid","","Count-In","",""};
    for(int i=0;i<4;i++){
        double x=159+128.7*i;
        key(25+i,x,795,111,39,modes[i],i==2?"FX Select":"");
        key(37+i,x,1189,111,39,transport[i],shifted[i]);
        key(41+i,x,1244,111,65,transport[4+i],shifted[4+i]);
    }
    a.push_back({Kind::Strip,158,869,498,64,"STRIP","",""});
    key(45,747,589,111,39,"FIXED VEL","16 Vel");
    const char* top[]={"PAD MODE","KEYBOARD","CHORDS","STEP"};
    const char* side[]={"SCENE","PATTERN","EVENTS","VARIATION","DUPLICATE","SELECT","SOLO","MUTE"};
    const char* alt[]={"Section","Clip","","","Double","","","Choke"};
    const char* legend[]={"Undo","Redo","Step Undo","Step Redo","Quantize","Quantize 50%","Nudge <","Nudge >","Clear","Clear Auto","Copy","Paste","Semitone -","Semitone +","Octave -","Octave +"};
    for(int i=0;i<4;i++)key(46+i,895+165*i,589,148,39,top[i]);
    for(int i=0;i<8;i++)key(50+i,747,666+i*82.65,111,65,side[i],alt[i]);
    for(int i=0;i<16;i++){
        int n=(i^12)+1;
        a.push_back({Kind::Pad,895+165.2*(i%4),667+165.5*(i/4),147,147,"PAD"+std::to_string(n),std::to_string(n),legend[n-1],n});
    }
    return a;
}
inline std::string wheelKey(double dx,double dy){
    if(std::hypot(dx,dy)<49)return "ENTER";
    if(std::abs(dx)>std::abs(dy))return dx>0?"RIGHT":"LEFT";
    return dy>0?"DOWN":"UP";
}
}
