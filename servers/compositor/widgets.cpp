#include "desktop.hpp"

namespace desk {
namespace {
constexpr Color mist=0xe0eafa, apricot=0xffbc82, mint=0x6ff5d1;
constexpr int clock_h=164, gap=12;
constexpr const char* days[]={"Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday"};

// Bhaskara’s sine approximation, scaled by 1024. No guest math library needed.
int sine(int degree) {
    degree=(degree+360)%360;
    int sign=degree>=180?-1:1;
    degree%=180;
    int v=degree*(180-degree);
    return sign*4096*v/(40500-v);
}
void hand(int x,int y,int angle,int length,int width,Color color) {
    int dx=sine(angle),dy=-sine(angle+90);
    for (int i=0;i<=length;++i)
        dot(x+i*dx/1024,y+i*dy/1024,width,color);
}
void dial(int x,int y) {
    dot(x,y,35,snow,40);
    dot(x,y,34,0x132034,174);
    for (int i=0;i<360;i+=30)
        dot(x+29*sine(i)/1024,y-29*sine(i+90)/1024,1,snow,i%90?155:255);
    hand(x,y,(stats.epoch/120)%360,15,2,snow);
    hand(x,y,(stats.epoch/10)%360,23,1,snow);
    int angle=stats.epoch%60*6;
    line(x,y,x+26*sine(angle)/1024,y-26*sine(angle+90)/1024,apricot);
    dot(x,y,3,apricot);
}
void ring(int x,int y,int percent,Color color) {
    dot(x,y,20,snow,36);
    dot(x,y,15,0x142237,230);
    for (int i=0;i<=percent*360/100;i+=3)
        dot(x+18*sine(i)/1024,y-18*sine(i+90)/1024,2,color);
}
void backdrop_card(Rect r,bool over) {
    shadow(r,22);
    glass(r,22,0x0b1a33,night?212:174);
    if (over) box(r,22,snow,15,snow,156);
}
Rect quick_item(int i) {
    auto b=quick_area();
    if (i<3) return {b.x+18+i*100,b.y+57,92,58};
    return {b.x+13,b.y+148+41*(i-3),b.w-26,38};
}
}
Rect widget_area() { return {width-277,62,252,clock_h+gap+82}; }

App widget_target() {
    Rect r=widget_area();
    if (!widgets || !r.hit(mx,my)) return Apps;
    if (my<r.y+clock_h) return my<r.y+90?Clock:Calendar;
    return my>=r.y+clock_h+gap?Kernel:Apps;
}
void paint_widgets(App over) {
    auto r=widget_area();
    int x=r.x,y=r.y;
    backdrop_card({x,y,r.w,clock_h},over==Clock || over==Calendar);
    label(x+19,y+47,time_string(stats.epoch,false).data,hero,snow);
    label(x+20,y+71,days[today.weekday],body,mist);
    dial(r.right()-53,y+47);
    flat({x+17,y+92,r.w-34,1},snow,52);
    for (int i=0;i<7;i++) {
        int diff=i-((today.weekday+6)%7);
        auto d=date_from_epoch((stats.epoch/86400+146097+diff)*86400);
        int cx=x+30+i*32;
        if (!diff) box({cx-14,y+102,28,50},13,apricot);
        auto text=String{}.add(weekdays[d.weekday][0]);
        center(cx,y+119,text.data,tiny,diff?mist:dark);
        center(cx,y+141,String{}.num(d.day).data,small,diff?snow:dark);
    }
    y+=clock_h+gap;
    backdrop_card({x,y,r.w,82},over==Kernel);
    int cpu=0;
    for (unsigned i=0;i<stats.cores;i++)
        for (int j=1;j<=4;j++) cpu+=loads[i][(samples-j)%64];
    cpu/=max(1,stats.cores*min(4,samples));
    int ram=stats.total?int((stats.total-stats.free)*100/stats.total):0;
    for (int i=0;i<2;i++) {
        int start=x+i*123, percent=i?ram:cpu;
        ring(start+40,y+41,percent,i?apricot:mint);
        label(start+70,y+35,i?"RAM":"CPU",tiny,mist);
        label(start+70,y+57,String{}.num(percent).add('%').data,title,snow);
    }
    flat({x+126,y+21,1,40},snow,55);
}
void wallpaper_preview(Rect b,int style) {
    if (style==1) {
        flat(b,0x152347);
        for (int d=1;d<=8;d++) line(b.x,b.y+b.h-10-d,b.right()-1,b.y+12-d,0x7d9efb,70);
        dot(b.x+b.w/2,b.y+b.h/2,b.h/4,0x879cff);
        dot(b.x+b.w/2,b.y+b.h/2+3,b.h/4-1,0x282e72);
    } else {
        preview(b);
        if (style==2) flat(b,0x182756,144);
    }
}
Rect quick_area() { return {width-346,48,328,364}; }
int quick_target() {
    for (int i=0;i<8;i++) if (quick_item(i).hit(mx,my)) return i;
    return -1;
}
void paint_quick(int over) {
    auto r=quick_area();
    shadow(r,21);
    box(r,21,paper,252,edge,245);
    label(r.x+18,r.y+34,"Appearance",header,ink);
    constexpr const char* titles[]={"Summit","Orbit","Dusk","Dark mode","Desktop widgets",
                                    "Desktop shortcuts","Motion","Open Settings"};
    bool enabled[]={night,widgets,shortcuts,effects};
    for (int i=0;i<8;++i) {
        Rect b=quick_item(i);
        if (i<3) {
            box({b.x-3,b.y-3,b.w+6,b.h+6},6,i==wallpaper?accent:over==i?dim:edge);
            wallpaper_preview(b,i);
            center(b.x+b.w/2,b.bottom()+20,titles[i],tiny,i==wallpaper?highlight():dim);
        } else {
            if (i==over) box(b,10,well);
            label(b.x+8,b.y+25,titles[i],body,i==7?highlight():ink);
            if (i==7) {
                line(b.right()-18,b.y+14,b.right()-13,b.y+19,highlight());
                line(b.right()-18,b.y+24,b.right()-13,b.y+19,highlight());
            } else {
                bool on=enabled[i-3];
                box({b.right()-49,b.y+8,41,22},10,on?accent:dim);
                dot(b.right()-(on?19:38),b.y+19,8,snow);
            }
        }
    }
}
void sync_appearance() {
    static bool initialized;
    static Appearance last;
    auto& bus=sys::bus();
    auto state=bus.read_config_state();
    if (state==ConfigState::startup || state==ConfigState::unavailable || state==ConfigState::pending) return;
    if (!initialized) {
        initialized=true;
        auto record=bus.appearance;
        if (record.valid()) {
            wallpaper=record.wallpaper;
            accent=choices[record.accent];
            set_theme(record.flags&1);
            shortcuts=record.flags&2;
            widgets=record.flags&4;
            effects=record.flags&8;
            recache=dirty=true;
        }
    }
    if (state==ConfigState::complete || state==ConfigState::error) {
        if (state==ConfigState::error) notify("Appearance","Could not save preferences",Settings);
        else sys::print("[desktop] appearance saved\n");
        bus.publish_config(ConfigState::ready);
    }
    uint8_t index=0;
    while (index<5 && accent!=choices[index]) ++index;
    auto flags=uint8_t(night | shortcuts<<1 | widgets<<2 | effects<<3);
    Appearance current{0x31495541,uint8_t(wallpaper),index,flags,0};
    if (last.valid() && (current.wallpaper!=last.wallpaper ||
        current.accent!=last.accent || current.flags!=last.flags)) {
        bus.appearance=current;
        bus.publish_config(ConfigState::pending);
    }
    last=current;
}

void quick_action(int item) {
    if (item<0) return;
    if (item<3) { wallpaper=item; recache=true; }
    if (item==3) set_theme(!night);
    if (item==4) widgets=!widgets;
    if (item==5) { shortcuts=!shortcuts; recache=true; }
    if (item==6) effects=!effects;
    if (item==7) launch(Settings);
}
}
