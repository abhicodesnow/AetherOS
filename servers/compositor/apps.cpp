#include "desktop.hpp"

namespace desk {
const char* months[12]={"January","February","March","April","May","June",
                        "July","August","September","October","November","December"};
const char* weekdays[7]={"Sun","Mon","Tue","Wed","Thu","Fri","Sat"};

static int month_length(int year,int month) {
    constexpr int days[]={31,28,31,30,31,30,31,31,30,31,30,31};
    return days[month-1]+(month==2 && year%4==0 && (year%100!=0 || year%400==0));
}

Date date_from_epoch(Word seconds) {
    int days=int((seconds/86400)%146097);
    int year=1970,month=1;
    while (days>=337+month_length(year,2)) days-=337+month_length(year++,2);
    while (days>=month_length(year,month)) days-=month_length(year,month++);
    return {year,month,days+1,int((seconds/86400+4)%7)};
}
String time_string(Word seconds,bool show_seconds) {
    String text;
    text.num(seconds/3600%24,2).add(':').num(seconds/60%60,2);
    if (show_seconds) text.add(':').num(seconds%60,2);
    return text;
}
String local_time(bool seconds) {
    if (!twelve_hour) return time_string(stats.epoch,seconds);
    Word hour=stats.epoch/3600%24;
    auto result=time_string(((hour+11)%12+1)*3600+stats.epoch%3600,seconds);
    return result.add(hour<12?" AM":" PM");
}
namespace {
struct Note {
    char data[2048];
    unsigned size, caret;
    Word save_at;
    bool requested, ready, modified, ram, error;
} note;
void write_note(unsigned key) {
    if (!note.ready) return;
    auto& p=note.caret;
    if (key==left_key && p) { --p; return; }
    if (key==right_key && p<note.size) { ++p; return; }
    if ((key==8 || key==127) && p) {
        __builtin_memmove(note.data+p-1,note.data+p,note.size-p+1);
        --p; --note.size;
    } else if ((key=='\n'||(key>=32 && key<127)) && note.size<sizeof(note.data)-1) {
        __builtin_memmove(note.data+p+1,note.data+p,note.size-p+1);
        note.data[p++]=key;
        ++note.size;
    } else return;
    note.modified=true;
    note.save_at=now+120;
}
void notes(Rect r,bool click) {
    const char* state=note.error?"Save failed":!note.ready?"Loading...":note.ram?"Temporary note":
        note.modified?"Editing":__atomic_load_n(&sys::bus().note.op,__ATOMIC_ACQUIRE)==save_note?"Saving...":"Saved";
    label(r.x+23,r.y+38,"Notebook",header,ink);
    right(r.right()-116,r.y+37,state,small,note.error?coral:dim);
    if (!note.ram && button({r.right()-100,r.y+14,78,34},"Save",click,accent) && note.ready) {
        note.modified=true;
        note.save_at=now;
    }
    Rect sheet{r.x+18,r.y+64,r.w-36,r.h-106};
    box(sheet,10,night?0x20293a:0xfffdf5,255,night?edge:0xe5dfcb,255);
    int columns=(sheet.w-40)/9, rows=(sheet.h-29)/24;
    if (!note.size) label(sheet.x+22,sheet.y+32,"Start writing...",body,night?dim:0x847e70);
    // Record line boundaries first so keyboard navigation can follow the caret.
    unsigned starts[2050]{}, total=1, current=0;
    for (unsigned i=0;i<note.size;++i) {
        if (note.data[i]=='\n' || int(i-starts[total-1]+1)>=columns)
            starts[total++]=i+1;
        if (i+1<=note.caret) current=total-1;
    }
    starts[total]=note.size;
    int first=max(0,int(current)-rows+1);
    for (int j=0;j<rows && j+first<int(total);++j) {
        int idx=first+j, y=sheet.y+32+j*24, x=sheet.x+20;
        auto s=starts[idx],end=starts[idx+1];
        if (end>s && note.data[end-1]=='\n') --end;
        text::Buffer<180> row;
        for (auto i=s;i<end;++i) row.add(note.data[i]);
        label(x,y,row.data,mono,ink);
        flat({x,y+7,sheet.w-40,1},night?edge:0xece9df);
        if (unsigned(idx)==current) flat({x+int(note.caret-s)*9,y-14,2,18},accent);
        if (click && Rect{x,y-17,sheet.w-40,24}.hit(mx,my)) note.caret=s+min(end-s,(mx-x+4)/9);
    }
    label(r.x+24,r.bottom()-16,note.ram?"In memory only":"/disk/NOTES.TXT",mono_s,dim);
    right(r.right()-24,r.bottom()-16,String{}.num(note.size).add(" / 2047").data,small,dim);
}

struct Calculation {
    double left, number, divisor;
    char op;
    bool error, fresh, answer;
    void key(char k) {
        if (k=='C'||k=='c'||k==127) { *this={}; return; }
        if (error) return;
        if ((k>='0' && k<='9') || k=='.') {
            if (answer) *this={};
            if (fresh) { number=divisor=0; fresh=false; }
            if (k=='.') { if (!divisor) divisor=1; }
            else if (!divisor) {
                if (__builtin_fabs(number)<100000000) number=number*10+(number<0?-(k-'0'):k-'0');
            } else if (divisor<1000000) { divisor*=10; number+=(number<0?-(k-'0'):k-'0')/divisor; }
            return;
        }
        if (k==8) {
            if (!op && answer) { *this={}; return; }
            if (divisor<=1) {
                if (divisor==1) divisor=0;
                else number=int64_t(number/10);
            } else {
                divisor/=10;
                number=int64_t(number*divisor+(number<0?-.000001:.000001))/divisor;
            }
            return;
        }
        if (k=='%') { number/=100; divisor=0; return; }
        if (k=='~') { number=-number; return; }
        if (k!='+' && k!='-' && k!='*' && k!='/' && k!='=' && k!='\n') return;
        bool equals=k=='='||k=='\n';
        if (!fresh && op) {
            if (op=='+') number=left+number;
            if (op=='-') number=left-number;
            if (op=='*') number=left*number;
            if (op=='/') {
                if (number==0) { error=true; return; }
                number=left/number;
            }
        }
        if (__builtin_fabs(number)>999999999) { error=true; return; }
        left=number;
        fresh=true; answer=equals;
        op=equals?0:k;
        divisor=0;
    }
    String value() {
        String s;
        if (error) return s.add("Error");
        if (number<0) s.add('-');
        auto v=uint64_t(__builtin_fabs(number)*1000000+.5);
        s.num(v/1000000);
        int fraction=v%1000000;
        if (fraction || divisor) s.add('.');
        for (int d=100000;d && (fraction || divisor*d>=1000000);d/=10) {
            s.add(char('0'+fraction/d));
            fraction%=d;
        }
        return s;
    }
} calc;
void calculator(Rect r,bool click) {
    int w=min(r.w-32,420),x=r.x+(r.w-w)/2;
    auto value=calc.value();
    right(x+w-4,r.y+72,value.data,value.used>9?large:display_l,calc.error?coral:ink);
    if (calc.op) label(x+4,r.y+29,String{}.add(calc.op).data,title,accent);
    constexpr char keys[]="C~%/789*456-123+0.\b=";
    int gap=(r.h-108)/5;
    for (int i=0;i<20;++i) {
        char k=keys[i];
        Rect b{x+i%4*(w/4),r.y+92+i/4*gap,w/4-5,gap-6};
        bool op=i%4==3;
        box(b,12,op?accent:i<4?well:tile,255,edge,op?0:255);
        if (hovered(b)) box(b,12,ink,18);
        center(b.x+b.w/2,b.y+b.h/2+7,k=='~'?"+/-":k==8?"DEL":k=='*'?"x":
               String{}.add(k).data,k==8?small:header,op?snow:i==0?coral:ink);
        if (click && b.hit(mx,my)) calc.key(k);
    }
}

constexpr int cw=600,ch=332;
constexpr Color colors[]={0x202947,0x4d64ed,0x9a51d6,0xf65578,0xff953b,0xffca3a,0x19aa85,0x269fe5,snow};
struct Painting {
    Color pixels[cw*ch], previous[cw*ch];
    int color, size, last_x, last_y;
    bool created, undo, stroke;
    void store() {
        __builtin_memcpy(previous,pixels,sizeof(pixels));
        undo=true;
    }
    void brush(int x,int y) {
        int radius=2+size*4;
        for (int j=max(0,y-radius);j<=min(ch-1,y+radius);++j)
            for (int i=max(0,x-radius);i<=min(cw-1,x+radius);++i)
                if ((i-x)*(i-x)+(j-y)*(j-y)<=radius*radius) pixels[j*cw+i]=colors[color];
    }
};
[[gnu::section(".pixels")]] Painting painting;
Rect drawing_area(Rect r) {
    int w=min(r.w-36,(r.h-90)*cw/ch),h=w*ch/cw;
    return {r.x+(r.w-w)/2,r.y+62+(r.h-74-h)/2,w,h};
}
void sketch(Rect r,bool click) {
    auto& p=painting;
    if (!p.created) { __builtin_memset(p.pixels,255,sizeof(p.pixels)); p.created=true; }
    for (int i=0;i<9;++i) {
        int x=r.x+32+i*34,y=r.y+32;
        if (p.color==i) dot(x,y,15,ink);
        dot(x,y,13,edge); dot(x,y,11,colors[i]);
        if (click && Rect{x-15,y-15,30,30}.hit(mx,my)) p.color=i;
    }
    if (button({r.x+331,r.y+15,96,34},p.size==0?"Fine":p.size==1?"Medium":"Bold",click))
        p.size=(p.size+1)%3;
    if (button({r.right()-191,r.y+15,78,34},"Undo",click) && p.undo) {
        __builtin_memcpy(p.pixels,p.previous,sizeof(p.pixels));
        p.undo=false;
    }
    if (button({r.right()-99,r.y+15,78,34},"Clear",click)) {
        p.store();
        __builtin_memset(p.pixels,255,sizeof(p.pixels));
    }
    auto b=drawing_area(r);
    box({b.x-2,b.y-2,b.w+4,b.h+4},2,edge);
    bitmap(b,p.pixels,cw,ch);
}

int delta_month, chosen;
void calendar(Rect r,bool click) {
    int year=today.year,month=today.month;
    int first=(today.weekday+35-(today.day-1))%7;
    for (int i=0;i<delta_month;i++) {
        first=(first+month_length(year,month))%7;
        if (++month==13) { month=1; ++year; }
    }
    for (int i=0;i>delta_month;i--) {
        if (!--month) { month=12; --year; }
        first=(first+35-month_length(year,month))%7;
    }
    int x=r.x+20,y=r.y+42;
    label(x,y,String{}.add(months[month-1]).add(' ').num(year).data,header,ink);
    if (button({r.right()-164,y-24,34,32},"<",click)) {delta_month=max(-120,delta_month-1);chosen=0;}
    if (button({r.right()-124,y-24,64,32},"Today",click,accent)) {delta_month=0; chosen=0;}
    if (button({r.right()-54,y-24,34,32},">",click)) {delta_month=min(120,delta_month+1);chosen=0;}
    int w=(r.w-38)/7,h=(r.h-108)/6;
    for (int i=0;i<7;++i) center(x+i*w+w/2,y+49,weekdays[i],small,dim);
    for (int i=0;i<month_length(year,month);++i) {
        int day=first+i;
        int px=x+day%7*w+w/2,py=y+66+day/7*h+h/2;
        bool active=!delta_month && i+1==today.day;
        if (active||chosen==i+1) dot(px,py,18,active?accent:well);
        center(px,py+6,String{}.num(i+1).data,body,active?snow:ink);
        if (click && Rect{px-18,py-18,36,36}.hit(mx,my)) chosen=i+1;
    }
}
bool stopwatch,running;
Word start_time, elapsed;
void clock_app(Rect r,bool click) {
    int x=r.x+r.w/2,y=r.y+(r.h-280)/2;
    if (button({x-120,y+22,116,34},"Local time",click,!stopwatch?accent:0)) stopwatch=false;
    if (button({x+4,y+22,116,34},"Stopwatch",click,stopwatch?accent:0)) stopwatch=true;
    auto duration=elapsed+(running?now-start_time:0);
    auto clock=stopwatch?time_string(duration/100):local_time(true);
    center(x,y+156,clock.data,!stopwatch && twelve_hour?display_l:display_xl,ink);
    if (stopwatch) {
        if (button({x-112,y+203,104,39},running?"Pause":"Start",click,accent)) {
            if (running) elapsed+=now-start_time;
            else start_time=now;
            running=!running;
        }
        if (button({x+8,y+203,104,39},"Reset",click)) { elapsed=0; running=false; }
    } else {
        center(x,y+208,String{}.add(weekdays[today.weekday]).add(", ").add(months[today.month-1])
            .add(' ').num(today.day).add(", ").num(today.year).data,title,dim);
    }
}
void settings(Rect r,bool click) {
    static int tab;
    int x=r.x+22,y=r.y+16,w=r.w-44;
    const char* sections[]={"Appearance","Desktop","Preferences"};
    box({x,y,w,40},12,well);
    for (int i=0;i<3;++i) {
        Rect b{x+4+i*(w-8)/3,y+4,(w-8)/3,32};
        if (button(b,sections[i],click,i==tab?accent:0)) { tab=i; return; }
    }
    if (!tab) {
        int gap=14, step=(w+gap)/3, h=min(92,(r.h-224)/2);
        for (int i=0;i<int(wallpaper_count);++i) {
            Rect b{x+i%3*step,y+62+(i/3)*(h+39),step-gap,h};
            Rect hit{b.x,b.y,b.w,h+24};
            bool over=hovered(hit), selected=i==wallpaper;
            box({b.x-4,b.y-4,b.w+8,h+8},7,selected?accent:over?dim:edge);
            preview(b,i);
            center(b.x+b.w/2,b.bottom()+23,wallpapers[i],small,selected?highlight():ink);
            if (selected) {
                int cx=b.right()-16,cy=b.y+16;
                dot(cx,cy,11,snow);
                dot(cx,cy,10,accent);
                for (int k=0;k<2;k++) {
                    line(cx-5,cy+k,cx-2,cy+3+k,snow);
                    line(cx-2,cy+3+k,cx+5,cy-4+k,snow);
                }
            }
            if (click && hit.hit(mx,my) && !selected) { wallpaper=i; recache=true; }
        }
        int cy=r.bottom()-47;
        flat({x,cy-35,w,1},edge);
        label(x,cy+6,"Accent color",title,ink);
        for (int i=0;i<6;++i) {
            int px=x+w-254+i*46;
            bool over=hovered({px-20,cy-20,40,40});
            if (choices[i]==accent || over) dot(px,cy,19,choices[i]==accent?ink:dim);
            dot(px,cy,16,paper); dot(px,cy,14,choices[i]);
            if (click && Rect{px-20,cy-20,40,40}.hit(mx,my)) accent=choices[i];
        }
        return;
    }
    int step=min(72,(r.h-138)/4);
    int top=y+58;
    card({x,top,w,4*step});
    auto toggle=[&](int i,const char* name,const char* hint,bool& value,bool invert=false) {
        int cy=top+i*step+step/2;
        Rect row{x+5,cy-step/2+3,w-10,step-6};
        bool over=hovered(row);
        if (i) flat({x+18,cy-step/2,w-36,1},edge);
        if (over) box(row,9,well);
        label(x+19,cy-3,name,body,ink);
        label(x+19,cy+18,hint,small,dim);
        bool on=value!=invert;
        box({x+w-66,cy-12,46,24},12,on?accent:dim);
        dot(x+w-(on?32:54),cy,9,snow);
        if (click && row.hit(mx,my)) value=!value;
        return click && row.hit(mx,my);
    };
    if (tab==1) {
        if (toggle(0,"Dark mode","Use darker windows and menus.",night)) set_theme(night);
        if (toggle(1,"Desktop shortcuts","Show application icons on the desktop.",shortcuts)) recache=true;
        toggle(2,"Widgets","Show the clock, resource meters and checkpoints.",widgets);
        toggle(3,"Dock previews","Preview open windows when hovering over the dock.",hide_previews,true);
    } else {
        toggle(0,"Reduce motion","Skip window fades and dock animations.",effects,true);
        toggle(1,"Large pointer","Double the pointer size for better visibility.",large_pointer);
        toggle(2,"12-hour clock","Show local time with AM and PM.",twelve_hour);
        toggle(3,"Show seconds","Include seconds in the menu bar clock.",show_seconds);
    }
    int bottom=r.bottom()-47;
    label(x,bottom+21,tab==1?"Desktop layout":"Time format",small,dim);
    if (tab==2) {
        auto sample=String{}.add(twelve_hour?"09:41":"21:41");
        if (show_seconds) sample.add(":00");
        if (twelve_hour) sample.add(" PM");
        label(x+115,bottom+21,sample.data,mono,highlight());
    }
    if (button({x+w-164,bottom,164,32},"Restore defaults",click)) {
        if (tab==1) {
            set_theme(false);
            recache=shortcuts=widgets=true;
            hide_previews=false;
        } else {
            effects=true;
            large_pointer=twelve_hour=show_seconds=false;
        }
    }
}
}

void service_notes() {
    auto& bus=sys::bus();
    auto& m=bus.note;
    auto state=__atomic_load_n(&m.op,__ATOMIC_ACQUIRE);
    if (!note.requested && __atomic_load_n(&bus.running,__ATOMIC_ACQUIRE)) {
        note.requested=true;
        __atomic_store_n(&m.op,load_note,__ATOMIC_RELEASE);
    } else if (state==loaded || state==temporary || state==saved || state==failed) {
        if (state==loaded || state==temporary) {
            __builtin_memcpy(note.data,m.bytes,sizeof(note.data));
            note.data[sizeof(note.data)-1]=0;
            note.size=note.caret=text::length(note.data);
            note.ready=true;
            note.ram=state==temporary;
        }
        note.error=state==failed;
        if (state==saved) sys::print("[notes] saved\n");
        __atomic_store_n(&m.op,idle,__ATOMIC_RELEASE);
        invalidate(Notes);
    } else if (state==idle && note.modified && !note.ram && now>=note.save_at) {
        __builtin_memcpy(m.bytes,note.data,sizeof(note.data));
        note.modified=false;
        __atomic_store_n(&m.op,save_note,__ATOMIC_RELEASE);
        invalidate(Notes);
    }
}
bool sketch_move(Rect r,bool start) {
    auto& p=painting;
    auto b=drawing_area(r);
    if (start || !b.hit(mx,my)) p.stroke=false;
    if (!b.hit(mx,my)) return false;
    int x=(mx-b.x)*cw/b.w,y=(my-b.y)*ch/b.h;
    if (!p.stroke) { p.store(); p.stroke=true; p.last_x=x; p.last_y=y; }
    int dx=x-p.last_x,dy=y-p.last_y;
    int n=max(1,max(max(dx,-dx),max(dy,-dy)));
    for (int i=0;i<=n;++i) p.brush(p.last_x+i*dx/n,p.last_y+i*dy/n);
    if (!dirty && !start) {
        // Cover both brush footprints and the segment between them, including
        // fractional pixels at the edge of a scaled canvas.
        int pad=3+p.size*4;
        int left=b.x+max(0,min(p.last_x,x)-pad)*b.w/cw;
        int top=b.y+max(0,min(p.last_y,y)-pad)*b.h/ch;
        int right=b.x+(min(cw,max(p.last_x,x)+pad)*b.w+cw-1)/cw;
        int bottom=b.y+(min(ch,max(p.last_y,y)+pad)*b.h+ch-1)/ch;
        Rect patch{left,top,right-left,bottom-top};
        bitmap_region(b,p.pixels,cw,ch,patch);
        damage(patch);
    } else dirty=true;
    p.last_x=x; p.last_y=y;
    return true;
}
void utility_key(App app,unsigned key) {
    if (app==Notes) write_note(key);
    if (app==Calculator && key<128) calc.key(key);
    if (app==Calendar) {
        if (key==left_key) delta_month=max(-120,delta_month-1);
        if (key==right_key) delta_month=min(120,delta_month+1);
        chosen=0;
    }
}
void utility(App app,Rect r,bool click) {
    if (app==Notes) notes(r,click);
    if (app==Calculator) calculator(r,click);
    if (app==Sketch) sketch(r,click);
    if (app==Calendar) calendar(r,click);
    if (app==Clock) clock_app(r,click);
    if (app==Settings) settings(r,click);
}
}
