// Optional Qt Widgets frontend. All model calls run on the GUI thread.
#include "Face.hpp"
#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QWidget>
#include <QWheelEvent>
#include <set>

class Desktop final : public QWidget {
    using Kind=mp::Kind;
    std::vector<mp::Area> areas=mp::layout();
    const mp::Area* drag=nullptr;
    std::string active;
    std::set<int> keys;
    double initialY=0;
    int previous=0;
    QImage displays[2];
    bool guest=false;
    double scale() const {return std::min(width()/mp::W,height()/mp::H);}
    QPointF point(QPointF p) const {
        return QPointF((p.x()-width()/2.)/scale()+mp::W/2+mp::X,
                       (p.y()-height()/2.)/scale()+mp::H/2+mp::Y);
    }
    const mp::Area* find(QPointF pt) const {
        for(auto& area:areas)if(area.contains(pt.x(),pt.y()))return &area;
        return nullptr;
    }
    static QColor led(int n){
        auto v=panel.leds[n];
        if(!(v>>2))return QColor(53,58,66);
        return QColor::fromRgb(mp::palette[(v>>2)&31]).darker(v&2?100:180);
    }
    static void text(QPainter& paint,QRectF box,QString s,int size,QColor color,int alignment=Qt::AlignCenter){
        auto font=paint.font();
        font.setPixelSize(size);
        font.setWeight(QFont::DemiBold);
        paint.setFont(font);paint.setPen(color);
        paint.drawText(box,alignment,s);
        paint.setPen(Qt::NoPen);
    }
    void renderFace(QPainter& paint){
        QColor shell(31,35,42),ink(226,232,240),muted(154,168,182),accent(98,225,199);
        paint.setRenderHint(QPainter::Antialiasing);
        paint.setPen(Qt::NoPen);
        paint.setBrush(shell);
        paint.drawRoundedRect(QRectF(mp::X,mp::Y,mp::W,mp::H),30,30);
        auto plate=[&](QRectF r){paint.setBrush(QColor(19,22,27));paint.drawRoundedRect(r,8,8);};
        plate({144,47,268,413});plate({438,47,1120,408});
        plate({738,576,818,749});plate({150,779,517,168});plate({150,964,517,184});
        plate({150,1176,517,155});plate({407,576,260,174});
        for(int i=0;i<2;++i){
            QRectF r(i?1033:510,154,449,255);
            paint.fillRect(r,QColor(11,15,20));
            if(!displays[i].isNull()){paint.drawImage(r,displays[i]);continue;}
            paint.fillRect(QRectF(r.x(),154,449,40),QColor(44,55,67));
            text(paint,{r.x()+18,154,400,40},i?"02   /   PAD MONITOR":"01   /   CONTROL MONITOR",
                 15,ink,Qt::AlignLeft|Qt::AlignVCenter);
            if(!i){
                auto last=panel.history.empty()?QString("Ready"):QString::fromStdString(panel.history.back().name);
                text(paint,{r.x()+18,205,410,48},guest?"Starting NativeOS…":last,27,ink,Qt::AlignLeft|Qt::AlignVCenter);
                for(int j=0;j<8;++j){
                    double x=r.x()+18+j*52,h=2+75.*panel.knobs[j]/999;
                    paint.fillRect(QRectF(x,268,38,77),QColor(41,49,60));
                    paint.fillRect(QRectF(x,345-h,38,h),accent);
                    text(paint,{x,350,38,30},QString::number(panel.knobs[j]),15,muted);
                }
            }else{
                for(int j=0;j<16;++j){
                    int pad=j^12;
                    QRectF cell(r.x()+15+j%4*50,206+j/4*50,44,44);
                    paint.setBrush(led(87+j));paint.drawRoundedRect(cell,5,5);
                    text(paint,cell,QString::number(pad+1),17,Qt::white);
                }
                text(paint,{r.x()+240,218,180,30},"LAST PAD",16,muted);
                text(paint,{r.x()+240,250,180,60},panel.lastPad?QString::number(panel.lastPad):"—",46,ink);
                text(paint,{r.x()+232,313,196,30},QString("Velocity   %1").arg(panel.lastVelocity),17,accent);
                text(paint,{r.x()+232,347,196,30},QString("Pressure   %1").arg(panel.lastPad?panel.pressure[panel.lastPad-1]:0),17,accent);
            }
        }
        for(const auto& a:areas){
            QRectF rect(a.x,a.y,a.w,a.h);
            if(a.kind==Kind::Wheel||a.kind==Kind::Dial){
                auto center=rect.center();
                paint.setBrush(QColor(10,12,16));paint.drawEllipse(rect);
                paint.setBrush(QColor(65,70,78));paint.drawEllipse(rect.adjusted(6,5,-6,-8));
                double pos=a.number?panel.knobs[a.number-1]/1000.:panel.wheel/16.;
                paint.save();paint.translate(center);paint.rotate(360*pos);
                paint.setBrush(ink);paint.drawRoundedRect(QRectF(-2,-a.h*.44,4,a.h*.16),2,2);
                paint.restore();
                if(!a.number)text(paint,rect,"4D",21,muted);
                continue;
            }
            if(a.kind==Kind::Strip){
                plate(rect);
                for(int j=0;j<25;++j){
                    paint.setBrush(led(62+j));
                    paint.drawEllipse(QPointF(a.x+12+j*(a.w-24)/24,a.y-11),4,4);
                }
                for(int v:panel.strip)if(v)paint.fillRect(QRectF(a.x+v*(a.w-6)/4095.,a.y,6,a.h),accent);
                continue;
            }
            bool pad=a.kind==Kind::Pad;
            bool down=pad?panel.velocity[a.number-1]>0:panel.held[mp::bit(a.id)];
            QColor color=led(mp::lamp(a.id));
            bool lit=color!=QColor(53,58,66);
            paint.setBrush(pad?color.darker(down?100:185):down?QColor(90,102,120):QColor(49,55,64));
            paint.drawRoundedRect(rect,pad?12:5,pad?12:5);
            if(pad){
                paint.setPen(QPen(color,4));
                paint.drawRoundedRect(rect.adjusted(2,2,-2,-2),10,10);
                paint.setPen(Qt::NoPen);
                text(paint,rect,QString::number(a.number),32,ink);
                if(down)paint.fillRect(QRectF(a.x+10,a.y+a.h-13,(a.w-20)*panel.pressure[a.number-1]/4095.,5),ink);
            }else{
                if(lit)paint.fillRect(QRectF(a.x+8,a.y+3,a.w-16,4),color);
                auto title=QString::fromStdString(a.label);
                if(a.kind==Kind::Soft)title=QString::number(a.number);
                text(paint,rect,title,title.size()>9?13:15,ink);
            }
            if(!a.sub.empty())text(paint,{a.x-8,a.y+a.h,a.w+16,18},QString::fromStdString(a.sub),12,muted);
        }
    }
    void paintEvent(QPaintEvent*) override{
        QPainter p(this);p.fillRect(this->rect(),QColor(12,14,17));
        p.translate(width()/2.,height()/2.);p.scale(scale(),scale());
        p.translate(-mp::X-mp::W/2,-mp::Y-mp::H/2);
        renderFace(p);
    }
    void moveControl(QPointF pt){
        if(!drag)return;
        auto& a=*drag;
        if(a.kind==Kind::Strip)panel.slide(std::clamp(int(4095*(pt.x()-a.x)/a.w),1,4095));
        if(a.kind==Kind::Pad&&panel.velocity[a.number-1])
            panel.pad(a.number,4,std::clamp(int(4095*(1-(pt.y()-a.y)/a.h)),0,4095));
        if(a.kind==Kind::Dial||a.kind==Kind::Wheel){
            int pos=int(std::lround((initialY-pt.y())/(a.number?1.3:7)));
            panel.turn(a.number,std::clamp(pos-previous,-10000,10000));previous=pos;
        }
    }
    void mousePressEvent(QMouseEvent *e) override{
        if(e->button()!=Qt::LeftButton)return;
        auto pt=point(e->pos());
        drag=find(pt);if(!drag)return;
        initialY=pt.y();previous=0;
        auto& a=*drag;
        if(a.kind==Kind::Pad)panel.pad(a.number,1,std::clamp(int(4095*(1-(pt.y()-a.y)/a.h)),1,4095));
        else if(a.kind==Kind::Strip)moveControl(pt);
        else{
            if(a.kind==Kind::Wheel){
                panel.button("TOUCH_4D",true);
                if(e->modifiers()&Qt::AltModifier)return;
                active=mp::wheelKey(pt.x()-279,pt.y()-667);
            }else active=a.kind==Kind::Dial?"TOUCH"+std::to_string(a.number):a.id;
            panel.button(active,true);
        }
    }
    void mouseMoveEvent(QMouseEvent *e) override{moveControl(point(e->pos()));}
    void release(){
        if(!active.empty()){panel.button(active,false);active.clear();}
        if(!drag)return;
        if(drag->kind==Kind::Wheel)panel.button("TOUCH_4D",false);
        if(drag->kind==Kind::Pad)panel.pad(drag->number,3,0);
        if(drag->kind==Kind::Strip)panel.slide(0);
        drag=nullptr;
    }
    void mouseReleaseEvent(QMouseEvent*) override{release();}
    void wheelEvent(QWheelEvent *e) override{
        auto a=find(point(e->position()));
        if(a&&(a->kind==Kind::Wheel||a->kind==Kind::Dial)&&e->angleDelta().y())
            panel.turn(a->number,e->angleDelta().y()>0?1:-1);
    }
    void keyboard(QKeyEvent *e,bool down){
        if(e->isAutoRepeat())return;
        if(e->key()==Qt::Key_Shift){panel.button("SHIFT",down);return;}
        auto pos=std::string("ZXCVASDFQWER1234").find(char(e->key()));
        if(e->key()>127||pos==std::string::npos)return;
        if(down)keys.insert(pos);else keys.erase(pos);
        panel.pad(pos+1,down?1:3,down?3200:0);
    }
    void keyPressEvent(QKeyEvent *e) override{keyboard(e,true);}
    void keyReleaseEvent(QKeyEvent *e) override{keyboard(e,false);}
    void focusOutEvent(QFocusEvent*) override{
        release();
        for(int k:keys)panel.pad(k+1,3,0);
        keys.clear();panel.button("SHIFT",false);
    }
public:
    Desktop(){
        setWindowTitle("Maschine+ emulator  /  Desktop");
        setMinimumSize(520,474);
        auto screen=QApplication::primaryScreen()->availableGeometry();
        double z=std::min((screen.width()-48)/mp::W,(screen.height()-88)/mp::H);
        resize(int(mp::W*z),int(mp::H*z));setFocusPolicy(Qt::StrongFocus);
    }
    void frame(int side,const uint8_t* src){
        if(side<0||side>1)return;
        auto& f=panel.frames[side];
        for(auto& v:f){
            unsigned w=src[0]*256+src[1];src+=2;
            v=0xff000000|((w>>11)*255/31<<16)|(((w>>5)&63)*255/63<<8)|((w&31)*255/31);
        }
        displays[side]=QImage(reinterpret_cast<uchar*>(f.data()),480,272,QImage::Format_RGB32);
    }
    void mode(bool value){guest=value;}
    bool screenshot(const char* path){
        QImage out(int(mp::W),int(mp::H),QImage::Format_RGB32);
        out.fill(QColor(12,14,17));QPainter p(&out);p.translate(-mp::X,-mp::Y);
        renderFace(p);p.end();return out.save(QString::fromUtf8(path));
    }
};

static QApplication *application;
static Desktop *desktop;
extern "C" {
void mpe_window(int guest){
    static int argc=1;
    static char name[]="Maschine+ emulator";
    static char *argv[]={name,nullptr};
    application=new QApplication(argc,argv);
    desktop=new Desktop;
    desktop->mode(guest);
    desktop->show();
}
void mpe_frame(int side,const uint8_t* data){desktop->frame(side,data);}
int mpe_tick(){desktop->update();application->processEvents();return desktop->isVisible();}
int mpe_capture(const char *file){return desktop->screenshot(file);}
void mpe_close(){delete desktop;delete application;}
}
