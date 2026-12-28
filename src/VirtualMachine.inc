// Configuration lives next to the development .app and stays outside releases.
static NSTask *vmTask;
static bool labSession=false;
static std::unique_ptr<mp::Panel> labPanel;
static bool labAvailable(){
    return labSession && vmTask.running && guestMode && usbFrames && usbWindows[0] && !labRequest;
}
static void requestLab(int operation){
    if(!labAvailable() || (operation==6 && !labPanel))
        throw std::invalid_argument("No active Lab or checkpoint");
    labRequest=operation;
    surface.window.title=operation==5?@"Maschine+ emulator  /  Saving Lab…":@"Maschine+ emulator  /  Restoring Lab…";
}
static NSDictionary *exchangeLab(NSString *status){
    if(!labSession || !vmTask.running)throw std::invalid_argument("No active Lab");
    if([status isEqualToString:@"poll"])return @{@"request":@(labRequest)};
    if(![status isEqualToString:@"done"] && ![status isEqualToString:@"busy"])
        throw std::invalid_argument("Invalid Lab status");
    if(!labRequest)throw std::invalid_argument("No Lab operation pending");
    if([status isEqualToString:@"busy"]){
        surface.window.title=@"Maschine+ emulator  /  Release controls and try again";
    }else if(labRequest==5){
        labPanel=std::make_unique<mp::Panel>(panel);
        surface.window.title=@"Maschine+ emulator  /  Lab saved";
    }else if(labPanel){
        [surface clearGesture];
        auto seq=panel.serial;
        panel=*labPanel;
        panel.serial=seq;
        panel.history.clear();
        surface.needsDisplay=YES;
        surface.window.title=@"Maschine+ emulator  /  Lab restored";
    }
    labRequest=0;
    return @{};
}
static NSString *vmDirectory(){
    return NSBundle.mainBundle.bundlePath.stringByDeletingLastPathComponent;
}
static NSDictionary *vmSettings(){
    return [NSDictionary dictionaryWithContentsOfFile:[vmDirectory() stringByAppendingPathComponent:@"VM.plist"]];
}
static void stopVM(){
    if(vmTask.running)[vmTask interrupt];
}
static void startVM(int mode){
    if(vmTask.running || guestMode)throw std::runtime_error("VM already attached");
    NSDictionary *conf=vmSettings();
    for(NSString *key in @[@"Directory",@"Binary",@"BIOS",@"Python",@"Adapter"]){
        if(![conf[key] isKindOfClass:NSString.class] || ![conf[key] isAbsolutePath])
            throw std::runtime_error("Run vm/configure.py first");
    }
    if(mode==3 && ![conf[@"EFI"] boolValue])throw std::runtime_error("Missing EFI files");
    NSMutableArray *args=[@[@"-Bu",conf[@"Adapter"],conf[@"Directory"],@"--binary",
                          conf[@"Binary"],@"--bios",conf[@"BIOS"]] mutableCopy];
    if(mode==2)[args addObjectsFromArray:@[@"--lab",@"--menu-checkpoint"]];
    if(mode==3)[args addObject:@"--efi"];
    NSString *path=[vmDirectory() stringByAppendingPathComponent:@"NativeOS.log"];
    int fd=open(path.fileSystemRepresentation,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW|O_CLOEXEC,0600);
    if(fd<0)throw std::runtime_error("Cannot create VM log");
    NSFileHandle *log=[[NSFileHandle alloc] initWithFileDescriptor:fd closeOnDealloc:YES];
    NSTask *task=[NSTask new];
    task.executableURL=[NSURL fileURLWithPath:conf[@"Python"]];
    task.arguments=args;
    task.standardInput=[NSFileHandle fileHandleWithNullDevice];
    task.standardOutput=log;
    task.standardError=log;
    task.terminationHandler=^(NSTask *finished){
        dispatch_async(dispatch_get_main_queue(),^{
            if(vmTask!=finished)return;
            vmTask=nil;labSession=false;labRequest=0;labPanel.reset();
            if(guestMode)executeCommand(@{@"op":@"guest",@"enabled":@0});
            surface.window.title=finished.terminationStatus?@"Maschine+ emulator  /  See NativeOS.log":@"Maschine+ emulator  /  Native";
        });
    };
    NSError *error=nil;
    if(![task launchAndReturnError:&error])throw std::runtime_error(error.localizedDescription.UTF8String);
    vmTask=task;labSession=mode==2;labRequest=0;labPanel.reset();
    surface.window.title=@"Maschine+ emulator  /  Starting NativeOS…";
}
