#include "../sdk/GuestAudio.hpp"
#include "../src/Face.hpp"
#include "../sdk/Sampler.hpp"
#include <cassert>
#include <cstdio>

int main() {
    static mp::Panel p;
    assert(mp::layout().size()==84);
    for(int n=1;n<=16;++n) {
        p.pad(n,1,n*250);
        auto hit=p.history.back().packet;
        assert(hit.size()==64 && hit[0]==2 && hit[1]==((n-1)^12));
        assert((hit[2]>>4)==1 && ((hit[2]&15)*256+hit[3])==n*250);
        p.pad(n,4,125);
        assert(p.pressure[n-1]==125);
        p.pad(n,3,0);
        assert(p.pressure[n-1]==0);
    }
    for(int i=0;i<80;i++) {
        if(!*mp::bits[i])continue;
        p.button(mp::bits[i],true);
        assert(p.controls()[1+i/8]&(1<<(i%8)));
        p.button(mp::bits[i],false);
        assert(!(p.controls()[1+i/8]&(1<<(i%8))));
    }
    p.turn(0,-1);
    p.turn(1,-1001);
    assert(p.wheel==15 && p.knobs[0]==999);
    p.turn(0,10000);
    assert(p.history.size()==256);
    for(int i=0;i<103;i++)assert(mp::lamp(mp::lampName(i))==i);
    auto seq=p.serial;
    p.reset();
    assert(p.serial==seq+1 && p.history.size()==1);
    mpe::Sampler bank;
    bank.load(0,{.5f,-.5f});
    bank.load(1,{.25f});
    assert(bank.next()==0);
    bank.hit(0,4095);
    bank.hit(1,4095);
    assert(bank.next()==.75f && bank.next()==-.5f && bank.next()==0);
    bank.hit(0,2048);
    assert(std::abs(bank.next()-.250061f)<.00001);
    static mpe::GuestAudio stream;
    static int32_t interleaved[16384][4]{};
    interleaved[0][0]=1<<29;
    interleaved[0][2]=1<<30;
    interleaved[0][3]=-(1<<30);
    auto bytes=reinterpret_cast<const uint8_t*>(interleaved);
    float l,r;
    stream.push(bytes,1,1);
    for(int i=0;i<3839;++i){
        stream.next(l,r);
        assert(l==0 && r==0);
    }
    stream.next(l,r);
    assert(l==.5f && r==-.5f && stream.buffered()==0);
    stream.next(l,r);
    assert(l==0 && r==0 && stream.underruns==1);
    stream.push(bytes,16384,0);
    stream.push(bytes,3,0);
    assert(stream.lost==3 && stream.buffered()==16384);
    stream.next(l,r);
    assert(l==.25f && r==0);
    stream.reset();
    assert(!stream.buffered() && !stream.underruns && !stream.lost);
    puts("PASS: panel, HID packets, history, sampler and USB audio queue");
}
