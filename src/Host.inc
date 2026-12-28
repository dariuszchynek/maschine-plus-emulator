#include "../sdk/Sampler.hpp"
#include "../sdk/GuestAudio.hpp"
static mpe::GuestAudio guestAudio;
#include "AudioBus.inc"

// Optional macOS I/O. Audio render code never touches AppKit or the UI model.
static AVAudioEngine *engine;
static AVAudioSourceNode *sourceNode;
static MIDIClientRef midiClient;
static MIDIEndpointRef destination;
static std::atomic<uint64_t> triggers[16]{};
static std::atomic<uint64_t> renderedFrames{},signalFrames{};
static_assert(std::atomic<uint64_t>::is_always_lock_free);
static uint32_t sampleMask=0;
static std::atomic<uint64_t> clippedFrames{},peakPPM{},rmsPPM{};
static NSString *cardPath;
static bool audioRunning(){return engine && engine.isRunning;}
static void stopAudio(){
    [engine stop];engine=nil;sourceNode=nil;
    if(sharedAudio)sharedAudio->stop();
}
static void setAudio(bool enabled){
    if(!enabled){stopAudio();return;}
    if(audioRunning())return;
    stopAudio();
    guestAudio.reset();
    const bool remote=guestMode && !localMonitor;
    auto stream=remote?sharedAudio:nullptr;
    if(stream)stream->start();
    renderedFrames=0; signalFrames=0;
    engine=[AVAudioEngine new];
    auto format=[[AVAudioFormat alloc] initStandardFormatWithSampleRate:48000 channels:2];
    struct Voices {
        mpe::Sampler bank;
        uint64_t seen[16]{};
    };
    auto voices=std::make_shared<Voices>();
    if(!remote)voices->bank.defaults();
    sampleMask=0; clippedFrames=0; peakPPM=0; rmsPPM=0;
    for(int i=0;!remote && i<16;i++){
        voices->seen[i]=triggers[i].load();
        NSString *name=[NSString stringWithFormat:@"PAD%02d.wav",i+1];
        NSString *path=[cardPath stringByAppendingPathComponent:name];
        if(!path || ![NSFileManager.defaultManager fileExistsAtPath:path])continue;
        NSURL *url=[NSURL fileURLWithPath:path];
        AVAudioFile *file=[[AVAudioFile alloc] initForReading:url error:nil];
        if(!file || file.processingFormat.sampleRate!=48000 || file.processingFormat.channelCount!=1 ||
           file.length<=0 || file.length>48000*10)continue;
        AVAudioPCMBuffer *buf=[[AVAudioPCMBuffer alloc] initWithPCMFormat:file.processingFormat
                                                          frameCapacity:AVAudioFrameCount(file.length)];
        if(!buf || ![file readIntoBuffer:buf error:nil] || !buf.floatChannelData || !buf.frameLength)continue;
        auto data=buf.floatChannelData[0];
        if(!std::all_of(data,data+buf.frameLength,[](float x){ return std::isfinite(x)&&fabsf(x)<=1; }))continue;
        voices->bank.load(i,std::vector<float>(data,data+buf.frameLength));
        sampleMask|=1u<<i;
    }
    sourceNode=[[AVAudioSourceNode alloc] initWithFormat:format renderBlock:^OSStatus(
        BOOL *silent,const AudioTimeStamp *,AVAudioFrameCount count,AudioBufferList *output){
        auto& v=*voices;
        for(int i=0;!remote && i<16;i++){
            uint64_t current=triggers[i].load(std::memory_order_relaxed);
            if(current!=v.seen[i]){
                v.seen[i]=current;v.bank.hit(i,current&4095);
            }
        }
        if(stream)stream->prepare(count);
        *silent=NO;
        UInt32 nonzero=0,clipped=0; double peak=0,power=0;
        for(UInt32 frame=0;frame<count;frame++){
            float l=0,r=0;
            if(remote){if(stream)stream->next(l,r);else guestAudio.next(l,r);l*=.1f;r*=.1f;}
            else {l=r=v.bank.next();firmwareAudio(l,r);}
            if(!std::isfinite(l)||!std::isfinite(r)){l=r=0;++clipped;}
            double level=std::max(std::abs(l),std::abs(r));
            peak=std::max(peak,level);
            power+=.5*(double(l)*l+double(r)*r);
            if(level>1)++clipped;
            if(std::abs(l)>1e-6f || std::abs(r)>1e-6f)++nonzero;
            for(UInt32 c=0;c<output->mNumberBuffers;c++)
                static_cast<float*>(output->mBuffers[c].mData)[frame]=std::clamp(c?r:l,-1.f,1.f);
        }
        clippedFrames.fetch_add(clipped,std::memory_order_relaxed);
        peakPPM.store(std::min(peak,1000.)*1e6,std::memory_order_relaxed);
        rmsPPM.store(count?std::min(std::sqrt(power/count),1000.)*1e6:0,std::memory_order_relaxed);
        renderedFrames.fetch_add(count,std::memory_order_relaxed);
        if(nonzero){
            auto armed=armTime.load();
            if(armed && !firstRendered.load())firstRendered=audioMicros()-armed;
        }
        signalFrames.fetch_add(nonzero,std::memory_order_relaxed);
        return noErr;
    }];
    [engine attachNode:sourceNode];
    [engine connect:sourceNode to:engine.mainMixerNode format:format];
    NSError *err=nil;
    if(![engine startAndReturnError:&err]){
        auto reason=std::string(err.localizedDescription.UTF8String?:"CoreAudio error");
        stopAudio();throw std::runtime_error(reason);
    }
}
static void setLocalMonitor(bool enabled){
    if(!guestMode)throw std::invalid_argument("Local monitoring requires a guest");
    if(enabled==localMonitor)return;
    const bool running=audioRunning();
    stopAudio();
    guestAudio.reset();
    localMonitor=enabled;
    sampleMask=0;
    if(running)setAudio(true);
}
static void midiInput(int status,int note,int value){
    if(note<36||note>=52)return;
    if(labRequest && (status&240)==144 && value)return;
    int pad=note-35;
    switch(status&240){
      case 144: if(value){panel.pad(pad,1,(value*4095+63)/127);break;} [[fallthrough]];
      case 128: panel.pad(pad,3,0);break;
      case 160: if(panel.velocity[pad-1])panel.pad(pad,4,(value*4095+63)/127);break;
    }
    surface.needsDisplay=YES;
}
static void setMidi(bool enabled){
    if(!enabled){
        if(destination)MIDIEndpointDispose(destination);
        if(midiClient)MIDIClientDispose(midiClient);
        destination=0;midiClient=0;return;
    }
    if(destination)return;
    OSStatus rc=MIDIClientCreateWithBlock(CFSTR("Maschine+ emulator Local"),&midiClient,nil);
    if(!rc)rc=MIDIDestinationCreateWithProtocol(midiClient,CFSTR("Maschine+ emulator"),kMIDIProtocol_1_0,
        &destination,^(const MIDIEventList *events,void *){
            auto packet=&events->packet[0];
            for(UInt32 i=0;i<events->numPackets;i++){
                for(UInt32 j=0;j<packet->wordCount;){
                    UInt32 word=packet->words[j],kind=word>>28;
                    constexpr int sizes[]={1,1,1,2,2,4,1,1,2,2,2,3,3,4,4,4};
                    j+=sizes[kind];
                    if(kind!=2)continue;
                    int status=(word>>16)&255,note=(word>>8)&127,value=word&127;
                    dispatch_async(dispatch_get_main_queue(),^{if(destination)midiInput(status,note,value);});
                }
                packet=MIDIEventPacketNext(packet);
            }
        });
    if(rc){setMidi(false);throw std::runtime_error("CoreMIDI destination failed");}
}
static void installHost(){
    cardPath=NSProcessInfo.processInfo.environment[@"MPE_SD"] ?: [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Application Support/Maschine+ emulator/SD"];
    NSError *err=nil;
    if(![NSFileManager.defaultManager createDirectoryAtPath:cardPath withIntermediateDirectories:YES attributes:nil error:&err]){
        NSLog(@"SD directory unavailable: %@",err);cardPath=nil;
    }
    panel.onHit=[](int pad,int raw,uint64_t serial){
        triggers[pad-1].store((serial<<12)|uint64_t(raw),std::memory_order_relaxed);
    };
}
