// AppKit drawing in a flipped coordinate system. All geometry uses Face.hpp.
static NSString *str(const std::string& s){return [NSString stringWithUTF8String:s.c_str()];}
static NSColor *rgb(unsigned c,double alpha=1){
    return [NSColor colorWithSRGBRed:((c>>16)&255)/255. green:((c>>8)&255)/255. blue:(c&255)/255. alpha:alpha];
}
static NSColor *blend(NSColor *a,NSColor *b,double f){return [a blendedColorWithFraction:f ofColor:b];}
static void box(NSRect r,NSColor *color,double radius=0){
    [color setFill]; [[NSBezierPath bezierPathWithRoundedRect:r xRadius:radius yRadius:radius] fill];
}
static void grad(NSRect r,NSColor *a,NSColor *b,double radius){
    NSGradient *g=[[NSGradient alloc] initWithStartingColor:a endingColor:b];
    [g drawInBezierPath:[NSBezierPath bezierPathWithRoundedRect:r xRadius:radius yRadius:radius] angle:90];
}
static void dot(double x,double y,double r,NSColor *color){
    [color setFill]; [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(x-r,y-r,2*r,2*r)] fill];
}
static void label(NSString *s,double x,double y,double size,NSColor *color,CGFloat weight=NSFontWeightSemibold,bool mono=false){
    static NSMutableDictionary<NSString*,NSFont*> *cache=[NSMutableDictionary dictionary];
    NSString *key=[NSString stringWithFormat:@"%.2f/%.3f/%d",size,weight,int(mono)];
    NSFont *font=cache[key];
    if(!font){
        font=mono?[NSFont monospacedSystemFontOfSize:size weight:weight]:[NSFont systemFontOfSize:size weight:weight];
        if(!font)font=[NSFont systemFontOfSize:size];
        if(font)cache[key]=font;
    }
    NSMutableDictionary *attributes=[NSMutableDictionary dictionary];
    if(font)attributes[NSFontAttributeName]=font;
    if(color)attributes[NSForegroundColorAttributeName]=color;
    [s drawAtPoint:NSMakePoint(x,y) withAttributes:attributes];
}
static NSBitmapImageRep *bitmap(int w,int h){
    return [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr pixelsWide:w pixelsHigh:h bitsPerSample:8
       samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:w*4 bitsPerPixel:32];
}
template<class F> static NSBitmapImageRep *render(int w,int h,F draw){
    NSBitmapImageRep *b=bitmap(w,h);
    [NSGraphicsContext saveGraphicsState];
    NSGraphicsContext *ctx=[NSGraphicsContext graphicsContextWithBitmapImageRep:b];
    [NSGraphicsContext setCurrentContext:[NSGraphicsContext graphicsContextWithCGContext:ctx.CGContext flipped:YES]];
    CGContextTranslateCTM(ctx.CGContext,0,h); CGContextScaleCTM(ctx.CGContext,1,-1);
    draw();
    [NSGraphicsContext restoreGraphicsState];
    return b;
}
static void blit(NSBitmapImageRep *b,NSRect r){
    NSImage *image=[[NSImage alloc] initWithSize:b.size]; [image addRepresentation:b];
    [image drawInRect:r fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
}
static NSBitmapImageRep *lcd(mp::Panel& p,int s){
    if(p.external[s]){
        auto b=bitmap(480,272); auto dst=b.bitmapData;
        for(auto c:p.frames[s]){*dst++=c>>16;*dst++=c>>8;*dst++=c;*dst++=255;}
        return b;
    }
    auto b=render(480,272,[&]{
        auto ink=rgb(0xeff4fa),muted=rgb(0x99acbf),accent=rgb(s?0x56deca:0xff9358);
        box(NSMakeRect(0,0,480,272),rgb(0x101419));
        box(NSMakeRect(0,0,480,35),rgb(0x222a33));
        if(guestMode && !s){
            label(@"NATIVEOS",17,8,14,ink,NSFontWeightBold,true);
            label(@"HOST",418,8,14,accent,NSFontWeightBold,true);
            label(@"Waiting for left display",18,64,26,ink,NSFontWeightBold);
            label([NSString stringWithFormat:@"Elapsed   %02d:%02d",guestSeconds/60,guestSeconds%60],
                  19,110,17,accent,NSFontWeightMedium,true);
            label(usbWindows[1]?@"Right display connected":@"USB bridge connected",19,148,16,ink);
            label(@"Boot can take several minutes.",19,206,15,muted);
            label(@"Use NativeOS → Stop VM to end a menu session.",19,231,15,muted);
            return;
        }
        if(guestMode && s){
            label(@"USB MONITOR",17,8,14,ink,NSFontWeightBold,true);
            label(@"HOST",418,8,14,accent,NSFontWeightBold,true);
            label(@"LAST INPUT",18,49,12,muted);
            label(p.history.empty()?@"Waiting":str(p.history.back().name),17,66,26,ink,NSFontWeightBold);
            label(p.history.empty()?@"":[NSString stringWithFormat:@"%d",p.history.back().value],377,65,25,accent,NSFontWeightBold,true);
            for(int i=0;i<8;i++){
                double x=18+56*i;
                box(NSMakeRect(x,108,44,40),rgb(0x29323c),3);
                double h=2+38.*p.knobs[i]/999;
                box(NSMakeRect(x,148-h,44,h),accent,2);
                label([NSString stringWithFormat:@"%03d",p.knobs[i]],x+8,151,14,ink,NSFontWeightMedium,true);
            }
            label(@"USB AUDIO     /     48 kHz    4 CH",18,185,13,muted,NSFontWeightSemibold,true);
            label([NSString stringWithFormat:@"%llu frames",(unsigned long long)usbFrames],303,185,13,ink,NSFontWeightSemibold,true);
            box(NSMakeRect(18,208,440,8),rgb(0x29323c),3);
            if(usbPeak)box(NSMakeRect(18,208,440.*usbPeak/2147483648.,8),accent,3);
            label([NSString stringWithFormat:@"LCD  %llu      MIDI OUT  %llu      PAD  %02d",
                  (unsigned long long)usbWindows[0],(unsigned long long)usbMidiOut,p.lastPad],18,235,14,muted,NSFontWeightMedium,true);
            return;
        }
        label(s?@"02   /   PAD MONITOR":@"01   /   CONTROL MONITOR",17,8,14,ink,NSFontWeightBold,true);
        label(s?@"12 BIT":@"LOCAL",402,8,14,accent,NSFontWeightBold,true);
        if(!s){
            label(@"LAST INPUT",18,51,13,muted);
            auto text=p.history.empty()?@"Ready":str(p.history.back().name);
            label(text,16,69,34,ink,NSFontWeightBold);
            label(p.history.empty()?@"—":[NSString stringWithFormat:@"%d",p.history.back().value],350,71,29,accent,NSFontWeightBold,true);
            for(int i=0;i<8;i++){
                double x=18+56*i;
                box(NSMakeRect(x,130,42,65),rgb(0x29323c),3);
                double h=2+63.*p.knobs[i]/999;
                box(NSMakeRect(x,195-h,42,h),p.held[79-i]?ink:accent,2);
                label([NSString stringWithFormat:@"%03d",p.knobs[i]],x+6,200,15,ink,NSFontWeightMedium,true);
            }
            label([NSString stringWithFormat:@"4D  %02d      STRIP  %04d      PAGE  %d",p.wheel,p.strip[0],p.page+1],18,240,15,muted,NSFontWeightMedium,true);
        }else{
            for(int i=0;i<16;i++){
                int n=(i^12)+1;
                double x=17+(i%4)*54,y=48+(i/4)*54;
                auto color=rgb(mp::palette[(p.leds[87+i]>>2)&31]);
                box(NSMakeRect(x,y,48,48),blend(rgb(0x191f28),color,p.velocity[n-1]?1:.42),5);
                label([NSString stringWithFormat:@"%02d",n],x+12,y+12,18,p.velocity[n-1]?rgb(0x081015):ink,NSFontWeightBold,true);
            }
            label(@"LAST PAD",254,51,13,muted);
            label(p.lastPad?[NSString stringWithFormat:@"%02d",p.lastPad]:@"—",251,68,45,ink,NSFontWeightBold,true);
            for(int i=0;i<2;i++){
                int v=i?(p.lastPad?p.pressure[p.lastPad-1]:0):p.lastVelocity;
                double y=139+60*i;
                label(i?@"PRESSURE":@"VELOCITY",254,y,13,muted);
                label([NSString stringWithFormat:@"%04d",v],407,y-2,18,ink,NSFontWeightSemibold,true);
                box(NSMakeRect(254,y+27,196,9),rgb(0x2d3741),3);
                if(v)box(NSMakeRect(254,y+27,196.*v/4095,9),accent,3);
            }
        }
    });
    auto src=b.bitmapData;
    for(auto& c:p.frames[s]){c=(uint32_t(src[0])<<16)|(src[1]<<8)|src[2];src+=4;}
    return b;
}
static NSColor *light(const mp::Panel& p,int i,double t,double base=0.35){
    int v=p.leds[i],color=(v>>2)&31;
    if(!color)return rgb(0x393a3f);
    double amount=(v&2)?1:base;
    if((v&1)&&std::fmod(t,1.)>=.5)amount=.06;
    return blend(rgb(0x292a30),rgb(mp::palette[color]),amount);
}
static void dial(const mp::Panel& p,const mp::Area& a,double t){
    bool big=a.kind==mp::Kind::Wheel;
    double x=a.x+a.w/2,y=a.y+a.h/2,r=a.w/2;
    bool touch=p.held[big?71:80-a.number];
    dot(x,y+2,r,rgb(0x65666b)); dot(x,y,r,rgb(0x101114)); dot(x,y,r-2,rgb(0x26272b));
    if(big)for(int i=0;i<4;i++){
        double angle=i*M_PI/2;
        int idx=std::array<int,4>{60,61,59,58}[i];
        dot(x+76*cos(angle),y+76*sin(angle),3,p.leds[idx]?light(p,idx,t):rgb(0x0b0b0c));
    }
    double k=big?57:32;
    dot(x,y+3,k+7,rgb(0x08090a)); dot(x,y,k+5,touch?rgb(0xe69767):rgb(0x45464b));
    dot(x,y,k+3,rgb(0x101013));
    for(int i=0;i<112;i++){
        double d=i*M_PI/56.;
        dot(x+(k+1)*cos(d),y+(k+1)*sin(d),big?1.1:.7,rgb(0x56575a));
    }
    grad(NSMakeRect(x-k,y-k,2*k,2*k),rgb(0x75757a),rgb(0x212228),k);
    dot(x,y,k-3,rgb(0x222328));
    grad(NSMakeRect(x-k+5,y-k+5,2*k-10,2*k-10),rgb(big?0x25262b:0x57595f),rgb(big?0x38393e:0x34353a),k-5);
    if(!big){
        static NSBitmapImageRep *metal=[]{
            auto b=bitmap(128,128);auto px=b.bitmapData;
            for(int j=0;j<128;j++)for(int i=0;i<128;i++){
                double dx=i-63.5,dy=j-63.5,d=std::hypot(dx,dy),angle=std::atan2(dy,dx);
                double tone=111+34*cos(2*angle-.6)+19*cos(4*angle+1.6)+15*cos(6*angle+.7)
                    +4*sin(d*2.7)+3*sin(d*1.6)+19*(d>60);
                if(d>63){std::fill_n(px,4,0);px+=4;continue;}
                *px++=tone;*px++=tone+2;*px++=tone+6;*px++=255;
            }
            return b;
        }();
        blit(metal,NSMakeRect(x-27,y-27,54,54));
    }
    if(big&&p.held[0])dot(x,y,35,rgb(0x111217));
}
static void face(mp::Panel& p,const std::vector<mp::Area>& areas,double t){
    grad(NSMakeRect(110,14,1478,1347),rgb(0x505156),rgb(0x323336),7);
    grad(NSMakeRect(113,17,1472,1341),rgb(0x515258),rgb(0x34353a),6);
    auto well=rgb(0x191a1d);
    for(auto r:{NSMakeRect(150,51,258,405),NSMakeRect(443,51,1105,403),
                NSMakeRect(407,579,258,168),NSMakeRect(150,786,515,155),
                NSMakeRect(150,978,515,165),NSMakeRect(150,1180,515,140),
                NSMakeRect(738,579,810,741)})box(r,well,4);
    box(NSMakeRect(451,105,1089,341),rgb(0x08090a),6);
    for(int s=0;s<2;s++){
        double x=s?1033:510;
        box(NSMakeRect(x-2,152,453,259),rgb(0x111215),3);
        blit(lcd(p,s),NSMakeRect(x,154,449,255));
    }
    for(auto& a:areas){
        using K=mp::Kind;
        NSRect r=NSMakeRect(a.x,a.y,a.w,a.h);
        if(a.kind==K::Wheel||a.kind==K::Dial){dial(p,a,t);continue;}
        if(a.kind==K::Strip){
            for(int i=0;i<25;i++)dot(187+i*18.35,859,2.1,light(p,62+i,t));
            box(r,rgb(0x060607),2);
            grad(NSInsetRect(r,2,2),rgb(0x202126),rgb(0x18191d),2);
            for(int v:p.strip)if(v)box(NSMakeRect(a.x+2+(a.w-8)*v/4095.,a.y+4,4,a.h-8),rgb(0x71fff2),2);
            continue;
        }
        bool pad=a.kind==K::Pad;
        bool down=pad?p.velocity[a.number-1]>0:p.held[mp::bit(a.id)];
        int idx=mp::lamp(a.id);
        auto led=light(p,idx,t,.86);
        double x=a.x+6,y=a.y+3+(down?2:0);
        box(NSInsetRect(r,-2,-2),rgb(0x08090b),5);
        if(down){r.origin.y+=2;r.size.height-=2;}
        if(a.kind==K::Key){
            grad(r,rgb(down?0x191a1e:0x343539),rgb(0x202125),4);
            box(NSMakeRect(a.x+3,a.y+(down?2:0),a.w-6,1),rgb(0x66676a,.65));
            auto c=p.leds[idx]?led:rgb(0xe3e4e6);
            if(a.id=="PLAY"&&!p.overrides[idx])c=rgb(down?0x9cffac:0x3cda72);
            if(a.id=="REC"&&!p.overrides[idx])c=rgb(down?0xff9999:0xef414b);
            if(a.id=="SHIFT"){box(NSMakeRect(x,y+3,44,16),c,2);c=rgb(0x232326);x+=3;y+=3;}
            if(a.id=="FILE")label(@"⏻",a.x+81,y+3,19,rgb(0x44dc84));
            if(a.id=="PAGE_LEFT"||a.id=="PAGE_RIGHT")y+=7;
            label(str(a.label),x,y,13.2,c,NSFontWeightBold);
            label(str(a.sub),x,y+15,12.7,rgb(0xbcbcc2),NSFontWeightRegular);
            if(down)box(NSMakeRect(a.x+4,a.y+a.h-4,a.w-8,2),led,1);
        }else{
            if(!p.leds[idx])led=rgb(0x898b92);
            if(pad&&down)led=blend(led,rgb(0xffffff),.12+.36*p.pressure[a.number-1]/4095.);
            if(down)box(NSInsetRect(r,-5,-5),[led colorWithAlphaComponent:.28],8);
            grad(r,blend(led,rgb(0xffffff),.18),blend(led,rgb(0x101115),.24),5);
            auto center=blend(led,rgb(0xffffff),pad?.52:.64);
            auto edge=blend(led,rgb(0x171820),.19);
            NSGradient *diffuser=[[NSGradient alloc] initWithColors:@[center,blend(led,center,.32),edge]];
            [diffuser drawInBezierPath:[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(r,1,1) xRadius:4 yRadius:4]
                  relativeCenterPosition:NSMakePoint(-.06,-.04)];
            if(a.kind!=K::Soft){
                label(str(a.label),x,y+1,13.5,rgb(0x17181c),NSFontWeightBold);
                if(pad)label(str(a.sub),x+(a.number>=10?20:12),y+1,13,rgb(0x1b1b20),NSFontWeightMedium);
            }
        }
    }
}
