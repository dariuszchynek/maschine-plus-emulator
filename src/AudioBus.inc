#include "../sdk/SharedAudio.hpp"
#include <sys/mman.h>
static std::shared_ptr<mpe::SharedAudio> sharedAudio;
static std::atomic<uint64_t> armTime{},firstRendered{};
static uint64_t audioMicros(){
    timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return uint64_t(t.tv_sec)*1000000+t.tv_nsec/1000;
}
static void attachAudio(NSString* path){
    sharedAudio.reset();
    if(!path)return;
    if(![path isKindOfClass:NSString.class] || ![path.lastPathComponent isEqual:@"mpe.pcm"])
        throw std::invalid_argument("Invalid PCM path");
    int fd=open(path.fileSystemRepresentation,O_RDWR|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    struct stat st{};
    if(fd<0 || fstat(fd,&st) || !S_ISREG(st.st_mode) || st.st_uid!=getuid() ||
        st.st_nlink!=1 || (st.st_mode&077) || st.st_size!=sizeof(MPEAudioBus)){
        if(fd>=0)close(fd);
        throw std::invalid_argument("Invalid PCM mapping");
    }
    void* data=mmap(nullptr,sizeof(MPEAudioBus),PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
    close(fd);
    if(data==MAP_FAILED)throw std::runtime_error("PCM mmap failed");
    auto bus=static_cast<MPEAudioBus*>(data);
    if(MPE_GET(bus->magic)!=MPE_MAGIC){
        munmap(data,sizeof(MPEAudioBus));
        throw std::invalid_argument("PCM version mismatch");
    }
    sharedAudio.reset(new mpe::SharedAudio(bus),[](auto* stream){
        munmap(stream->bus,sizeof(MPEAudioBus));
        delete stream;
    });
}
static void syncAudio(){
    if(!sharedAudio)return;
    auto b=sharedAudio->bus;
    usbFrames=MPE_GET(b->frames);
    usbPeak=audioMicros()-MPE_GET(b->last_us)<100000?MPE_GET(b->level):0;
}
static uint64_t audioUnderruns(){return sharedAudio?sharedAudio->underruns.load():guestAudio.underruns.load();}
static uint64_t audioLost(){return sharedAudio?sharedAudio->lost():guestAudio.lost.load();}
static uint32_t audioBuffered(){return sharedAudio?sharedAudio->buffered():guestAudio.buffered();}
