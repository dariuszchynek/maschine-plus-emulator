#import <Foundation/Foundation.h>
#import <CoreMIDI/CoreMIDI.h>
#include <cstdio>
#include <cstdlib>

int main(int argc,char **argv){
    @autoreleasepool {
        if(argc!=3)return 1;
        MIDIClientRef client=0;
        MIDIPortRef port=0;
        if(MIDIClientCreateWithBlock(CFSTR("Local simulation test"),&client,nil) ||
            MIDIOutputPortCreate(client,CFSTR("Test output"),&port))return 2;
        for(ItemCount i=0;i<MIDIGetNumberOfDestinations();i++){
            MIDIEndpointRef dest=MIDIGetDestination(i);
            CFStringRef name=nullptr;
            if(MIDIObjectGetStringProperty(dest,kMIDIPropertyName,&name))continue;
            bool match=CFEqual(name,CFSTR("Maschine+ emulator"));
            CFRelease(name);
            if(!match)continue;
            MIDIEventList list;
            auto packet=MIDIEventListInit(&list,kMIDIProtocol_1_0);
            UInt32 word=0x20000000u|(std::atoi(argv[1])<<16)|(36<<8)|std::atoi(argv[2]);
            if(!MIDIEventListAdd(&list,sizeof(list),packet,0,1,&word))return 3;
            auto result=MIDISendEventList(port,dest,&list);
            [NSThread sleepForTimeInterval:.06];
            MIDIClientDispose(client);
            return result?4:0;
        }
        fprintf(stderr,"Virtual Maschine+ emulator endpoint unavailable\n");return 5;
    }
}
