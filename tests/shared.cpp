#include "../sdk/SharedAudio.hpp"
#include <cassert>
#include <cstdio>


static MPEAudioBus b{};
static int32_t pcm[48][4];
int main(){
    mpe::SharedAudio out(&b);
    b.magic=MPE_MAGIC;
    b.write_index=UINT32_MAX-200;
    out.start();
    for(auto& frame:pcm){
        frame[0]=1<<28; frame[1]=-(1<<28);
        frame[2]=INT32_MIN; frame[3]=INT32_MAX;
    }
    b.armed_us=900;
    mpe_publish(&b,pcm,48,1000);
    assert(b.first_usb==100 && b.peaks[2]==2147483648u);
    for(int i=1;i<14;i++)mpe_publish(&b,pcm,48,1000+i*1000);
    assert(b.max_gap_us==1000 && out.buffered()==672);
    out.prepare(128);
    float l,r;
    out.next(l,r);
    assert(l==.125f && r==-.125f);
    for(int i=0;i<700;i++)out.next(l,r);
    assert(l==0 && r==0 && out.underruns==1);
    for(int i=0;i<400;i++)mpe_publish(&b,pcm,48,24000);
    assert(out.buffered()==MPE_CAPACITY && out.lost()==19200-MPE_CAPACITY);
    out.prepare(128);
    assert(out.buffered()<=1152 && out.lost()>15000);
    out.stop();
    out.start();
    int32_t quiet[48][4]{};
    for(int i=0;i<10;i++)mpe_publish(&b,quiet,48,100000);
    quiet[0][2]=1;
    mpe_publish(&b,quiet,48,101000);
    quiet[0][2]=0;
    for(int i=0;i<20;i++)mpe_publish(&b,quiet,48,102000);
    out.prepare(128);
    assert(out.silentTrim==480 && out.buffered()==1008);
    assert(b.pcm[b.read_index%MPE_CAPACITY][2]==1 && !out.lost());
    for(int drift:{500,-500}){
        out.stop();
        out.start();
        // Simulate 60 seconds of steady clock drift.
        int64_t clock=0;
        for(int i=0;i<22500;i++){
            clock+=128*(10000+drift/100);
            while(clock>=480000){
                mpe_publish(&b,pcm,48,25000+int64_t(i)*2667);
                clock-=480000;
            }
            out.prepare(128);
            for(int j=0;j<128;j++)out.next(l,r);
        }
        printf("drift %+d ppm: depth %u, correction %d ppm, underruns %llu\n",
               drift,out.buffered(),out.ppm.load(),(unsigned long long)out.underruns.load());
        assert(!out.underruns && !out.lost() && out.buffered()<1024);
        assert(std::abs(out.ppm.load()-drift)<100);
    }
    out.stop();
    puts("PASS: shared PCM wrap, channels, overload, recovery and rate correction");
}
