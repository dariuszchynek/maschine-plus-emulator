// A process-local panel for the Python stdio adapter and CI. Single caller.
#include "Panel.hpp"
#include <cstring>

static mp::Panel panel;
static std::string lastError;
extern "C" {
const char* mpe_error() { return lastError.c_str(); }
uint64_t mpe_sequence() { return panel.serial; }

int mpe_input(const char* type, const char* name, int a, int b, int c) {
    try {
        std::string op=type;
        if(op=="button") panel.button(name,a);
        else if(op=="pad") panel.pad(a,b,c);
        else if(op=="turn") panel.turn(a,b);
        else if(op=="analog") panel.setAnalog(a,b);
        else if(op=="strip") panel.slide(a,b);
        else if(op=="reset") panel.reset();
        else if(op=="led"){
            int i=mp::lamp(name);
            if(a<0)panel.overrides[i].reset();
            else panel.overrides[i]=mp::bounded(a,0,127);
            panel.refresh();
        }else if(op=="midi"){
            mp::Bytes data(64);
            data[0]=127;data[1]=a>>4;data[2]=a;data[3]=b;data[4]=c;
            panel.emit("MIDI",a,std::move(data));
        }else throw std::invalid_argument("Unknown input");
        return 0;
    } catch(const std::exception& e){lastError=e.what();return -1;}
}

int mpe_output(const uint8_t* data, unsigned length){
    try{
        if(length!=63 && length!=42)throw std::invalid_argument("Invalid LED report");
        panel.output(mp::Bytes(data,data+length));
        return 0;
    } catch(const std::exception& e){lastError=e.what();return -1;}
}

void mpe_state(uint8_t* controls,uint8_t* leds,int* values){
    auto report=panel.controls();
    std::copy(report.begin(),report.end(),controls);
    std::copy(panel.leds.begin(),panel.leds.end(),leds);
    std::copy(panel.velocity.begin(),panel.velocity.end(),values);
    std::copy(panel.pressure.begin(),panel.pressure.end(),values+16);
    values[32]=panel.page+1;
}

const char* mpe_event(uint64_t seq,uint8_t* bytes,int* length,int* value,int64_t* timestamp){
    if(panel.history.empty()||seq<panel.history.front().serial||seq>panel.serial)return nullptr;
    auto& e=panel.history[seq-panel.history.front().serial];
    if(e.packet.size()>64)return nullptr;
    *length=int(e.packet.size());
    std::copy(e.packet.begin(),e.packet.end(),bytes);
    *value=e.value;
    *timestamp=e.micros;
    return e.name.c_str();
}
}

#ifdef MPE_QT
#include "Desktop.inc"
#endif
