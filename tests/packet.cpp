// Diagnostic 1 ms packet producer, for tests/bridge.py only.
#include "../sdk/AudioBus.h"
#include <ctime>
#include <cstring>
extern "C" size_t mpe_init(MPEAudioBus* b){
    if(b)MPE_SET(b->magic,MPE_MAGIC);
    return sizeof(MPEAudioBus);
}
extern "C" uint64_t mpe_packet(MPEAudioBus* b,const void* bytes){
    int32_t pcm[48][4];
    std::memcpy(pcm,bytes,sizeof pcm);
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC,&ts);
    auto now=uint64_t(ts.tv_sec)*1000000+ts.tv_nsec/1000;
    if(b)mpe_publish(b,pcm,48,now);
    return now;
}
