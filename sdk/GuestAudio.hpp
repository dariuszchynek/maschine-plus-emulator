#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>

namespace mpe {
// Single producer on the app thread, single consumer on the render thread.
class GuestAudio {
    static constexpr uint32_t capacity=16384;
    struct Pair {float left,right;};
    std::array<Pair,capacity> pcm{};
    std::atomic<uint32_t> read{0},written{0};
    uint32_t waiting=0;
    bool primed=false; // audio thread only
public:
    std::atomic<uint64_t> lost{0},underruns{0};
    uint32_t buffered() const {
        auto r=read.load(std::memory_order_acquire);
        return written.load(std::memory_order_acquire)-r;
    }
    void push(const uint8_t* src, uint32_t frames, int pair){
        uint32_t w=written.load(std::memory_order_relaxed);
        auto available=capacity-(w-read.load(std::memory_order_acquire));
        if(frames>available){lost+=frames-available;frames=available;}
        for(uint32_t i=0;i<frames;++i){
            int32_t sample[2];
            std::memcpy(sample,src+16*i+8*pair,8);
            pcm[(w+i)%capacity]={sample[0]/2147483648.f,sample[1]/2147483648.f};
        }
        written.store(w+frames,std::memory_order_release);
    }
    void next(float& l,float& r){
        auto index=read.load(std::memory_order_relaxed);
        auto count=written.load(std::memory_order_acquire)-index;
        // A slow guest can stop sending before a whole prebuffer arrives.
        // Drain short bursts after at most 80 ms at the 48 kHz render rate.
        if(!primed && count && (count>=3072 || ++waiting>=3840)){
            primed=true;
            waiting=0;
        }
        if(!count && primed){++underruns;primed=false;}
        if(!primed){l=r=0;return;}
        auto sample=pcm[index%capacity];
        l=sample.left;r=sample.right;
        read.store(index+1,std::memory_order_release);
    }
    // Call only after stopping the render thread.
    void reset(){read=0;written=0;waiting=0;primed=false;lost=0;underruns=0;}
};
}
