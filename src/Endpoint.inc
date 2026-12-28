// JSON RPC to the local MCP adapter. One bounded request per connection.
static int integer(NSDictionary *d,NSString *key,int lo,int hi){
    NSNumber *v=d[key];
    if(![v isKindOfClass:NSNumber.class] || v.doubleValue<lo || v.doubleValue>hi || v.doubleValue!=v.intValue)
        throw std::invalid_argument(std::string("invalid ")+key.UTF8String);
    return v.intValue;
}
static std::string stringArg(NSDictionary *d,NSString *key){
    NSString *s=d[key];
    if(![s isKindOfClass:NSString.class] || !s.length)throw std::invalid_argument("missing string");
    return s.UTF8String;
}
static NSDictionary *executeCommand(NSDictionary *cmd){
    auto op=stringArg(cmd,@"op");
    if(labRequest && (op=="pointer" || op=="button" || op=="pad" || op=="turn" ||
                       op=="strip" || op=="analog" || op=="midi" || op=="reset"))
        throw std::invalid_argument("Wait for the Lab checkpoint");
    if(op=="state")return snapshot();
    if(op=="lab_status")return exchangeLab(cmd[@"status"]);
    if(op=="vm"){
        auto action=stringArg(cmd,@"action");
        if(action!="status"){
            if(![NSProcessInfo.processInfo.environment[@"MPE_ALLOW_VM"] isEqualToString:@"1"])
                throw std::invalid_argument("Remote VM control is disabled");
            if(action=="stop")stopVM();
            else if(action=="save")requestLab(5);
            else if(action=="restore")requestLab(6);
            else if(action=="system")startVM(1);
            else if(action=="lab")startVM(2);
            else if(action=="efi")startVM(3);
            else throw std::invalid_argument("Unknown VM action");
        }
        return @{@"configured":@(vmSettings()!=nil),@"running":@(vmTask.running),@"attached":@(guestMode),
            @"pending":@(labRequest),@"saved":@(bool(labPanel))};
    }
    if(op=="checkpoint"){
        static std::unique_ptr<mp::Panel> saved;
        auto action=stringArg(cmd,@"action");
        if(action=="clear")saved.reset();
        else if(guestMode)throw std::invalid_argument("Checkpoints require native mode");
        else if(action=="save"){
            saved=std::make_unique<mp::Panel>(panel);
        }else if(action=="restore"){
            if(!saved)throw std::invalid_argument("No panel checkpoint");
            [surface clearGesture];
            auto seq=panel.serial;
            panel=*saved;
            panel.serial=seq;
            panel.history.clear();
            panel.emit("RESTORE",0,panel.controls());
            surface.needsDisplay=YES;
        }else throw std::invalid_argument("Unknown checkpoint action");
        return @{@"saved":@(bool(saved)),@"seq":@(panel.serial)};
    }
    if(op=="guest"){
        bool enabled=integer(cmd,@"enabled",0,1);
        if(guestMode!=enabled){
            stopAudio();
            guestAudio.reset();
            attachAudio(enabled?cmd[@"bus"]:nil);
            guestMode=enabled;
            localMonitor=false;
            guestStart=now();
            guestSeconds=0;
            usbFrames=usbWindows[0]=usbWindows[1]=usbMidiOut=usbPeak=0;
            midiLast.clear();
            panel.external.fill(false);
            panel.overrides.fill(std::nullopt);
            panel.refresh();
            surface.needsDisplay=YES;
            sampleMask=0;
            surface.window.title=enabled?@"Maschine+ emulator  /  NativeOS USB":@"Maschine+ emulator  /  Native";
        }
        return hostState();
    }
    if(op=="midi"){
        if(!guestMode)throw std::invalid_argument("No guest attached");
        int status=integer(cmd,@"status",128,239);
        mp::Bytes bytes(64);
        bytes[0]=127;bytes[1]=status>>4;bytes[2]=status;
        bytes[3]=integer(cmd,@"first",0,127);
        bytes[4]=integer(cmd,@"second",0,127);
        panel.emit("MIDI",status,std::move(bytes));
        return @{@"seq":@(panel.serial)};
    }
    if(op=="midiout"){
        auto data=stringArg(cmd,@"hex");
        if(!guestMode || data.size()>1024 || data.size()%8 || data.find_first_not_of("0123456789abcdefABCDEF")!=std::string::npos)
            throw std::invalid_argument("Invalid USB MIDI packet");
        usbMidiOut+=data.size()/8;
        midiLast=data.substr(data.size()-8);
        return hostState();
    }
    if(op=="pcm"){
        if(sharedAudio)throw std::invalid_argument("QEMU owns the shared audio stream");
        if(!guestMode)throw std::invalid_argument("No guest attached");
        int pair=integer(cmd,@"pair",0,1);
        NSData *bytes=[[NSData alloc] initWithBase64EncodedString:str(stringArg(cmd,@"data")) options:0];
        if(!bytes.length || bytes.length%16 || bytes.length>16384*16)
            throw std::invalid_argument("Expected four channels S32_LE");
        usbFrames+=bytes.length/16;
        auto raw=static_cast<const uint8_t*>(bytes.bytes);
        usbPeak=0;
        for(size_t i=0;i<bytes.length;i+=4){
            int32_t sample;
            std::memcpy(&sample,raw+i,4);
            usbPeak=std::max(usbPeak,uint32_t(std::abs(int64_t(sample))));
        }
        if(!panel.external[1])surface.needsDisplay=YES;
        if(audioRunning() && !localMonitor)guestAudio.push(static_cast<const uint8_t*>(bytes.bytes),bytes.length/16,pair);
        return @{@"buffered":@(audioBuffered())};
    }
    if(op=="profile_pads" && getenv("MPE_AUTOMATED_PANEL") && !labRequest){
        int count=integer(cmd,@"count",1,16);
        bool down=integer(cmd,@"down",0,1);
        constexpr int pads[]={13,9,10,11,12,14,15,16,1,2,3,4,5,6,7,8};
        if(down)executeCommand(@{@"op":@"arm_audio"});
        for(int i=0;i<count;++i)panel.pad(pads[i],down?1:3,down?700:0);
        return @{@"seq":@(panel.serial)};
    }
    if(op=="arm_audio"){
        auto t=audioMicros();
        firstRendered=0;
        armTime=t;
        if(sharedAudio){
            auto b=sharedAudio->bus;
            MPE_SET(b->first_usb,0);
            MPE_SET(b->first_hid,0);
            MPE_SET(b->armed_us,t);
        }
        return @{@"armed_us":@(t)};
    }
    if(op=="meters"){
        auto b=sharedAudio?sharedAudio->bus:nullptr;
        return @{@"guest":@(guestMode),@"underruns":@(audioUnderruns()),
            @"silent_trim":@(b?sharedAudio->silentTrim.load():0),@"shared":@(b!=nullptr),@"target":@(b?sharedAudio->target.load():0),
            @"ppm":@(b?sharedAudio->ppm.load():0),@"max_gap_us":@(b?MPE_GET(b->max_gap_us):0),
            @"first_usb_us":@(b?MPE_GET(b->first_usb):0),@"first_hid_us":@(b?MPE_GET(b->first_hid):0),
            @"first_render_us":@(firstRendered.load()),@"usb_packets":@(b?MPE_GET(b->packets):0),
            @"dropped_frames":@(audioLost()),@"buffered":@(audioBuffered()),
            @"peak":@(peakPPM.load()/1e6),@"rms":@(rmsPPM.load()/1e6),
            @"clipped_frames":@(clippedFrames.load()),@"loaded_pad_mask":@(sampleMask),
            @"frames":@(renderedFrames.load()),@"running":@(audioRunning())};
    }
    if(op=="layout"){
        NSMutableArray *result=[NSMutableArray array],*buttons=[NSMutableArray array],*leds=[NSMutableArray array];
        for(auto& a:areas)[result addObject:@{@"id":str(a.id),@"rect":@[@(a.x-mp::X),@(a.y-mp::Y),@(a.w),@(a.h)]}];
        for(auto key:mp::bits)[buttons addObject:str(key)];
        for(int i=0;i<103;i++)[leds addObject:str(mp::lampName(i))];
        return @{@"areas":result,@"bits":buttons,@"leds":leds,@"size":@[@1478,@1347],
            @"lcd":@[@[@400,@140,@449,@255],@[@923,@140,@449,@255]]};
    }
    if(op=="events"){
        auto since=integer(cmd,@"since",0,INT_MAX);
        NSMutableArray *out=[NSMutableArray array];
        for(auto& ev:panel.history)if(ev.serial>uint64_t(since))
            [out addObject:@{@"seq":@(ev.serial),@"us":@(ev.micros),@"control":str(ev.name),@"value":@(ev.value),@"hex":hexBytes(ev.packet)}];
        return @{@"seq":@(panel.serial),@"events":out,@"lost":@(!panel.history.empty() && panel.history.front().serial>uint64_t(since)+1)};
    }
    if(op=="capture"){
        auto which=stringArg(cmd,@"target");
        NSBitmapImageRep *b;
        if(which=="panel")b=render(mp::W,mp::H,[&]{
            CGContextTranslateCTM(NSGraphicsContext.currentContext.CGContext,-mp::X,-mp::Y);
            face(panel,areas,now());
        });
        else if(which=="inspector")b=render(inspectorWidth,inspectorHeight,[]{inspectorContent();});
        else if(which=="left"||which=="right")b=lcd(panel,which=="right");
        else throw std::invalid_argument("unknown screenshot target");
        NSData *png=[b representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        if(!png)throw std::runtime_error("PNG failure");
        return @{@"png":[png base64EncodedStringWithOptions:0]};
    }
    if(op=="host"){
        bool enabled=integer(cmd,@"enabled",0,1);
        auto device=stringArg(cmd,@"device");
        if(device=="audio")setAudio(enabled);
        else if(device=="midi")setMidi(enabled);
        else if(device=="local_monitor")setLocalMonitor(enabled);
        else throw std::invalid_argument("unknown device");
        return hostState();
    }else if(op=="reset"){
        [surface clearGesture];panel.reset();installFirmware(panel);
    }else if(op=="pointer"){
        [surface pointer:str(stringArg(cmd,@"action")) x:integer(cmd,@"x",0,1477) y:integer(cmd,@"y",0,1346)];
    }else if(op=="button"){
        auto key=stringArg(cmd,@"id"),action=stringArg(cmd,@"action");
        if(action=="tap"){
            if(panel.held[mp::bit(key)])throw std::invalid_argument("already held");
            panel.button(key,true);panel.button(key,false);
        }else if(action=="down"||action=="up")panel.button(key,action=="down");
        else throw std::invalid_argument("unknown button action");
    }else if(op=="pad"){
        int n=integer(cmd,@"pad",1,16); auto action=stringArg(cmd,@"action");
        if(action=="up")panel.pad(n,3,0);
        else if(action=="pressure")panel.pad(n,4,integer(cmd,@"value",0,4095));
        else if(action=="down"||action=="tap"){
            panel.pad(n,1,integer(cmd,@"value",1,4095));if(action=="tap")panel.pad(n,3,0);
        }else throw std::invalid_argument("unknown pad action");
    }else if(op=="turn")panel.turn(integer(cmd,@"encoder",0,8),integer(cmd,@"delta",-10000,10000));
    else if(op=="strip")panel.slide(integer(cmd,@"first",0,4095),integer(cmd,@"second",0,4095));
    else if(op=="analog")panel.setAnalog(integer(cmd,@"channel",0,3),integer(cmd,@"value",0,4095));
    else if(op=="led"){
        auto i=mp::lamp(stringArg(cmd,@"id"));int value=integer(cmd,@"value",-1,127);
        if(value<0)panel.overrides[i].reset();else panel.overrides[i]=value;
        panel.refresh();
    }else if(op=="report"){
        auto hex=stringArg(cmd,@"hex");
        if(hex.size()%2 || hex.size()>126 || hex.find_first_not_of("0123456789abcdefABCDEF")!=std::string::npos)
            throw std::invalid_argument("invalid report hex");
        mp::Bytes bytes;
        for(size_t i=0;i<hex.size();i+=2)bytes.push_back(std::stoi(hex.substr(i,2),nullptr,16));
        panel.output(bytes);
    }else if(op=="rgb565"){
        int n=integer(cmd,@"screen",0,1);
        auto data=stringArg(cmd,@"data");
        NSData *pixels=[[NSData alloc] initWithBase64EncodedString:str(data) options:0];
        if(pixels.length!=480*272*2)throw std::invalid_argument("expected 480x272 RGB565 pixels");
        ++usbWindows[n];
        auto bytes=static_cast<const uint8_t*>(pixels.bytes);
        for(auto& dst:panel.frames[n]){
            unsigned v=(bytes[0]<<8)|bytes[1];
            bytes+=2;
            unsigned r=v>>11,g=(v>>5)&63,b=v&31;
            dst=((r*255/31)<<16)|((g*255/63)<<8)|(b*255/31);
        }
        panel.external[n]=true;
    }else if(op=="lcd"){
        int n=integer(cmd,@"screen",0,1);
        auto data=stringArg(cmd,@"data");
        if(data=="auto")panel.external[n]=false;
        else{
            NSData *pixels=[[NSData alloc] initWithBase64EncodedString:str(data) options:0];
            if(pixels.length!=480*272*4)throw std::invalid_argument("expected 480x272 BGRX bytes");
            std::memcpy(panel.frames[n].data(),pixels.bytes,pixels.length);panel.external[n]=true;
        }
    }else throw std::invalid_argument("unknown operation");
    surface.needsDisplay=YES;
    return @{@"seq":@(panel.serial)};
}

static void handleClient(int fd){
    timeval limit{5,0};
    setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&limit,sizeof(limit));
    setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&limit,sizeof(limit));
    int noPipe=1;setsockopt(fd,SOL_SOCKET,SO_NOSIGPIPE,&noPipe,sizeof(noPipe));
    std::string line;
    while(line.size()<800000){
        char b[8192];ssize_t n=read(fd,b,sizeof(b));if(n<=0)return;
        line.append(b,n); if(line.back()=='\n')break;
    }
    if(line.size()>800000||line.back()!='\n')return;
    NSData *request=[NSData dataWithBytes:line.data() length:line.size()];
    id obj=[NSJSONSerialization JSONObjectWithData:request options:0 error:nullptr];
    if(![obj isKindOfClass:NSDictionary.class])return;
    __block NSDictionary *response=nil;
    dispatch_sync(dispatch_get_main_queue(),^{
        @try {
            try {response=executeCommand(obj);}
            catch(const std::exception& e){response=@{@"error":str(e.what())};}
        } @catch(NSException *exception){response=@{@"error":exception.reason?:@"AppKit error"};}
    });
    NSData *encoded=[NSJSONSerialization dataWithJSONObject:response options:0 error:nullptr];
    const char *ptr=static_cast<const char*>(encoded.bytes);
    size_t left=encoded.length;
    while(left){
        ssize_t sent=write(fd,ptr,left);
        if(sent<0&&errno==EINTR)continue;
        if(sent<=0)return;
        ptr+=sent;left-=sent;
    }
}
static void startEndpoint(){
    std::string dir="/tmp/maschine_plus_emulator-"+std::to_string(getuid());
    if(mkdir(dir.c_str(),0700)<0&&errno!=EEXIST){perror("mkdir");exit(1);}
    struct stat st{};
    if(lstat(dir.c_str(),&st)||!S_ISDIR(st.st_mode)||st.st_uid!=getuid()||(st.st_mode&077)){
        fprintf(stderr,"Unsafe IPC directory\n");exit(1);
    }
    int lockFile=open((dir+"/lock").c_str(),O_CREAT|O_RDWR|O_NOFOLLOW|O_CLOEXEC,0600);
    if(lockFile<0||flock(lockFile,LOCK_EX|LOCK_NB)){fprintf(stderr,"Simulator already running or locked\n");exit(1);}
    sockaddr_un addr{};addr.sun_family=AF_UNIX;addr.sun_len=sizeof(addr);
    std::string path=dir+"/panel.sock";strlcpy(addr.sun_path,path.c_str(),sizeof(addr.sun_path));
    unlink(addr.sun_path);
    int server=socket(AF_UNIX,SOCK_STREAM,0);
    if(server<0||bind(server,reinterpret_cast<sockaddr*>(&addr),sizeof(addr))||listen(server,8)){
        perror("panel socket");exit(1);
    }
    std::thread([server]{
        while(true){
            int client=accept(server,nullptr,nullptr);
            if(client<0){if(errno==EINTR)continue;break;}
            @autoreleasepool {
                uid_t uid;gid_t gid;
                if(!getpeereid(client,&uid,&gid)&&uid==getuid())handleClient(client);
                close(client);
            }
        }
    }).detach();
}
