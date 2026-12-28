#pragma once
#include "AudioBus.h"
#include <atomic>
#include <algorithm>
#include <cstddef>

namespace mpe {
// These offsets are used by the statistics reader in panel_vm.py.
static_assert(sizeof(MPEAudioBus)==262352);
static_assert(offsetof(MPEAudioBus,frames)==8 && offsetof(MPEAudioBus,peaks)==56);
static_assert(__atomic_always_lock_free(8,nullptr));
class SharedAudio {
    bool primed=false;
    unsigned waiting=0,stable=0;
    double phase=0, filtered=0, integral=0;
    uint64_t initialLoss=0;
public:
    MPEAudioBus* bus;
    std::atomic<int> target{512}, ppm{0};
    std::atomic<uint64_t> underruns{0}, skipped{0}, silentTrim{0};
    explicit SharedAudio(MPEAudioBus* mapped):bus(mapped){}
    void start(){
        MPE_SET(bus->read_index,MPE_GET(bus->write_index));
        initialLoss=MPE_GET(bus->lost);
        primed=false; waiting=stable=0; phase=filtered=integral=0;
        underruns=0; skipped=0; silentTrim=0; target=512; ppm=0;
        MPE_SET(bus->enabled,1);
    }
    void stop(){MPE_SET(bus->enabled,0);}
    uint64_t lost()const{return skipped.load()+MPE_GET(bus->lost)-initialLoss;}
    uint32_t buffered()const{
        auto r=MPE_GET(bus->read_index);
        return std::min(MPE_CAPACITY,MPE_GET(bus->write_index)-r);
    }
    // Called once per render block. Never wait for the guest or touch AppKit.
    void prepare(unsigned frames){
        auto count=buffered();
        int goal=target.load(std::memory_order_relaxed);
        // Re-anchor preview after a burst of digital silence. Preserve every
        // nonzero sample, including the other stereo pair. Limit the scan.
        if(count>goal+frames+128){
            auto r=MPE_GET(bus->read_index);
            auto trim=std::min(4096u,count-goal-frames);
            uint32_t n=0;
            while(n<trim){
                const auto* v=bus->pcm[(r+n)%MPE_CAPACITY];
                if(v[0] || v[1] || v[2] || v[3])break;
                ++n;
            }
            if(n){
                MPE_SET(bus->read_index,r+n);
                silentTrim+=n;
                count-=n;
                phase=0;
            }
        }
        if(count>4096+frames){
            auto discard=count-(goal+frames);
            MPE_SET(bus->read_index,MPE_GET(bus->read_index)+discard);
            skipped+=discard;
            count-=discard;
            phase=0;
        }
        if(!primed && count){
            waiting+=frames;
            if(count>=frames+goal || waiting>=1024){
                primed=true; waiting=0; filtered=0;
            }
        }
        if(primed){
            stable+=frames;
            if(stable>=96000){
                target=std::max(128,goal-128);
                stable=0;
            }
            // Smooth block jitter before making small rate corrections.
            filtered+=.02*(double(count)-frames-goal-filtered);
            integral=std::clamp(integral+.002*filtered*frames/128.,-1000.,1000.);
            ppm=std::clamp(int(filtered*8+integral),-1500,1500);
        }
    }
    void next(float& left,float& right){
        left=right=0;
        if(!primed)return;
        auto r=MPE_GET(bus->read_index);
        auto count=MPE_GET(bus->write_index)-r;
        if(!count){
            ++underruns; primed=false; phase=integral=0; stable=0;
            target=std::min(1024,target.load()+128);
            return;
        }
        const auto* a=bus->pcm[r%MPE_CAPACITY];
        const auto* b=count>1?bus->pcm[(r+1)%MPE_CAPACITY]:a;
        auto mix=[&](int ch){
            return float((a[ch]+(double(b[ch])-a[ch])*phase)/2147483648.);
        };
        left=mix(0); right=mix(1);
        phase+=1.+ppm.load(std::memory_order_relaxed)*.000001;
        auto advance=uint32_t(phase);
        phase-=advance;
        MPE_SET(bus->read_index,r+std::min(advance,count));
    }
};
}
