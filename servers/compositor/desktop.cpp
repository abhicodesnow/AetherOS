#include "desktop.hpp"
#include "surface.hpp"

namespace desk {
int mx, my, wallpaper;
bool shortcuts=true, dirty=true, recache=true;
Color accent=0x305fe1;
Metrics stats;
Surface* canvas;
Word now, traffic;
unsigned revision, snapshots, rewinds, samples;
uint8_t loads[8][64];
Date today;
namespace {
constexpr int bar=36, dock_h=72, title_h=46;
struct Window {
    Rect frame, saved;
    bool open, maximized;
    int side;
};
Window windows[Apps];
App stack[Apps];
int visible;
bool dragging, drawing, widget_refresh;
int grab_x, grab_y;
unsigned last_buttons;
enum Overlay { None, Drawer, Search, Quick, Overview };
Overlay overlay;
Text query;
int length, selection;
int hover=-1;
Word hover_time, last_motion;
int lift[Apps+1];
App recent[Apps];
int opened;
constexpr int thumb_w=184, thumb_h=108;
struct Preview {
    int w,h;
    Color pixels[thumb_w*thumb_h];
};
[[gnu::section(".pixels")]] Preview previews[Apps];

void remember(App app) {
    int i=0;
    while (i<opened && recent[i]!=app) ++i;
    if (i==opened) ++opened;
    for (;i>0;--i) recent[i]=recent[i-1];
    recent[0]=app;
}

void snapshot(App app, Rect frame) {
    auto& dst=previews[app];
    dst.w=min(thumb_w,thumb_h*frame.w/frame.h);
    dst.h=min(thumb_h,thumb_w*frame.h/frame.w);
    capture(frame,dst.pixels,dst.w,dst.h);
}

Rect overview_area() {
    int w=min(4,opened)*213+30, h=((opened+3)/4)*162+72;
    return {(width-w)/2,(height-h)/2,w,h};
}
Rect overview_tile(int i) {
    auto b=overview_area();
    int n=min(4,opened-i/4*4);
    return {b.x+(b.w-n*213)/2+i%4*213+4,b.y+54+i/4*162,205,154};
}
void cycle() {
    if (!opened) return;
    selection=overlay==Overview?(selection+1)%opened:
        (visible && opened>1 && recent[0]==stack[visible-1]?1:0);
    overlay=Overview;
}
int snap_target() {
    if (width>=1280 && mx<8) return -1;
    if (width>=1280 && mx>=width-8) return 1;
    return my<=bar?0:2;
}
struct Notification {
    String title, message;
    App app;
    Word until;
};
constinit Notification toast{};

Rect screen() { return {0,0,width,height}; }
Rect work_area() { return {6,bar+5,width-12,height-bar-dock_h-28}; }
Rect inside(Rect r) { return {r.x+1,r.y+title_h,r.w-2,r.h-title_h-1}; }
Rect shortcut(int i) {
    int spacing=min(104,(height-140)/6);
    return {14+(i/6)*104,bar+15+(i%6)*spacing,96,spacing-4};
}
constexpr App dock_items[]={Apps,Notes,Sketch,Calculator,Clock,Calendar,Terminal,Kernel,Travel,Settings};
constexpr App extras[]={Processes,IPC,Drivers};
constexpr int pins=sizeof(dock_items)/sizeof(App);
int pin_count() {
    int n=pins;
    for (auto a : extras) if (windows[a].open) ++n;
    return n;
}
App pinned(int index) {
    if (index<pins) return dock_items[index];
    for (auto a : extras) if (windows[a].open && index-- == pins) return a;
    return Apps;
}
Rect dock() {
    int w=pin_count()*59+38;
    return {(width-w)/2,height-dock_h-14,w,dock_h};
}
Rect slot(int i) {
    auto r=dock();
    return {r.x+10+i*59+(i>0?9:0)+(i>=6?9:0),r.y+4,59,r.h-8};
}
Rect message_rect() { return {width-352,bar+12,338,72}; }
Rect menu_rect() {
    int h=overlay==Search ? 332 : 440;
    return {(width-628)/2,(height-h)/2-12,628,h};
}
Rect choice(int i) {
    auto r=menu_rect();
    if (overlay==Search) return {r.x+18,r.y+74+i*40,592,39};
    return {r.x+26+(i%4)*145,r.y+83+(i/4)*111,141,103};
}
bool match(const char* name) {
    auto* pattern=query.data;
    while (*pattern && *name) {
        auto a=*pattern, b=*name++;
        if (a>='A' && a<='Z') a+=32;
        if (b>='A' && b<='Z') b+=32;
        if (a==b) ++pattern;
    }
    return !*pattern;
}
constexpr const char* commands[]={"memory","status","ps","run","snapshot","increment","rewind","help"};
constexpr int command_count=sizeof(commands)/sizeof(*commands);
int result(int index) {
    for (int i=0;i<Apps+command_count;++i) {
        const char* name=i<Apps ? catalog[i].name : commands[i-Apps];
        if (match(name) && !index--) return i;
    }
    return -1;
}
void dissolve(Rect r) {
    if (effects) begin_fade({r.x-20,r.y-14,r.w+40,r.h+42});
}
void toggle(Overlay which) {
    dissolve(which==Quick ? quick_area():screen());
    overlay=overlay==which ? None : which;
    query={};
    selection=length=0;
    dirty=true;
}
void hide(App app, bool close=false) {
    for (int i=0;i<visible;++i) {
        if (stack[i]!=app) continue;
        if (i==visible-1) dissolve(windows[app].frame);
        --visible;
        for (int j=i;j<visible;++j) stack[j]=stack[j+1];
        break;
    }
    if (close) {
        windows[app]={};
        for (int i=0;i<opened;i++) if (recent[i]==app) {
            --opened;
            for (int j=i;j<opened;j++) recent[j]=recent[j+1];
            break;
        }
        previews[app].w=0;
    }
    dragging=drawing=false;
    dirty=true;
}
void home() {
    dissolve(screen());
    overlay=None;
    dragging=drawing=false;
    visible=0;
    dirty=true;
}
Rect snap_frame(int side) {
    auto area=work_area();
    if (!side) return area;
    int w=(area.w-6)/2;
    return {side>0?area.right()-w:area.x,area.y,w,area.h};
}
void arrange(Window& w, int side=0) {
    if (side && width<1280) return;
    if (!dragging) dissolve(work_area());
    if ((w.maximized && !side) || (side && w.side==side)) {
        w.frame=w.saved;
        w.maximized=false;
        w.side=0;
        return;
    }
    if (!w.maximized && !w.side) w.saved=w.frame;
    w.frame=snap_frame(side);
    w.side=side;
    w.maximized=!side;
}
void choose(int index) {
    auto i=result(index);
    overlay=None;
    if (i>=0 && i<Apps) launch(App(i));
    else if (i>=Apps || length) {
        launch(Terminal);
        if (i>=Apps) submit(commands[i-Apps]);
        else submit(text::Buffer<128>{}.add("intent ").add(query.data).data);
    }
    dirty=true;
}
void app_icon(int app,int x,int y,int size) {
    icon(app,x,y,size);
    if (app==Calendar) {
        auto day=String{}.num(today.day);
        center(x+size/2,y+size*84/100,day.data,size>=50?large:tiny,0x192640);
    }
}
void overview() {
    auto area=overview_area();
    flat(screen(),0x061025,115);
    shadow(area,22);
    box(area,22,paper,250,edge,240);
    label(area.x+24,area.y+35,"Windows",header,ink);
    right(area.right()-24,area.y+34,String{}.num(opened).add(" open").data,small,dim);
    for (int i=0;i<opened;i++) {
        auto r=overview_tile(i);
        auto app=recent[i];
        auto& view=previews[app];
        bool active=i==selection;
        box(r,14,active?accent:hover==500+i?well:tile,255,edge,active?0:220);
        int cx=r.x+r.w/2;
        if (view.w) bitmap({cx-view.w/2,r.y+63-view.h/2,view.w,view.h},
                            view.pixels,view.w,view.h);
        else app_icon(app,cx-26,r.y+36,52);
        auto title=catalog[app].name;
        int left=cx-(measure(title,small)+27)/2;
        app_icon(app,left,r.y+122,22);
        label(left+27,r.y+139,title,small,active?snow:ink);
    }
}
void draw_shortcut(int i) {
    auto r=shortcut(i);
    int s=min(58,r.h-26), x=r.x+r.w/2,y=r.y+(r.h-s-23)/2;
    box({x-s/2+2,y+4,s-4,s-3},13,0x06112b,66);
    app_icon(i,x-s/2,y,s);
    auto name=catalog[i].name;
    for (int offset=-1;offset<=1;offset++)
        center(x+offset,y+s+19,name,small,0x13233c);
    center(x,y+s+18,name,small,snow);
}
void render_base() {
    backdrop(wallpaper);
    if (shortcuts) {
        for (int x=0;x<260;x+=2)
            flat({x,bar,2,height-bar},0x0a193c,clamp(96-x*96/260,0,96));
        for (int i=0;i<Apps;++i) draw_shortcut(i);
    }
    cache_panels();
    recache=false;
}
void menubar() {
    glass({0,0,width,bar},0,night?dark:0xf7fbff,211);
    flat({0,bar-1,width,1},snow,115);
    app_icon(Brand,15,6,24);
    label(47,24,"AetherOS",body,ink);
    flat({137,10,1,16},ink,42);
    if (hover==100 || overlay==Drawer) box({148,4,112,28},7,accent,26);
    label(158,23,"Applications",small,ink);
    line(246,16,250,20,ink); line(250,20,254,16,ink);
    if (hover==101) box({265,4,88,28},7,accent,26);
    label(277,23,"Desktop",small,ink);
    if (visible) {
        flat({358,11,1,14},ink,42);
        label(378,23,catalog[stack[visible-1]].name,small,highlight());
    }
    int x=width-260;
    if (opened) {
        if (hover==102 || overlay==Overview) box({x-56,4,36,28},7,ink,28);
        box({x-48,10,15,11},2,ink,0,ink,255);
        box({x-43,15,15,11},2,tile,255,ink,255);
    }
    if (hover==103 || overlay==Search) box({x-16,4,36,28},7,ink,28);
    if (hover==104 || overlay==Quick) box({x+24,4,36,28},7,ink,28);
    dot(x,16,7,ink); dot(x,16,5,night?dark:0xe5effb);
    for(int k=0;k<2;++k) line(x+5,21+k,x+10,26+k,ink);
    for (int i=0;i<2;++i) {
        flat({x+32,13+9*i,18,2},ink);
        dot(x+37+8*i,14+9*i,3,ink);
        dot(x+37+8*i,14+9*i,1,tile);
    }
    flat({x+68,10,1,16},ink,42);
    String date;
    date.add(weekdays[today.weekday]).add(", ").add(months[today.month-1][0])
        .add(months[today.month-1][1]).add(months[today.month-1][2]).add(' ').num(today.day);
    label(x+86,23,date.data,small,ink);
    right(width-20,24,time_string(stats.epoch,false).data,body,ink);
}
void update_dock() {
    int step=clamp(now-last_motion,1,9);
    last_motion=now;
    int count=pin_count();
    bool pointed=hover>=0 && hover<count && !overlay && !dragging && !drawing;
    for (int i=0;i<count;++i) {
        int d=max(i-hover,hover-i);
        int target=!pointed?0:d==0?12:d==1?4:0;
        if (target==lift[i]) continue;
        int delta=target-lift[i];
        lift[i]+=effects ? clamp(delta,-step*2,step*2) : delta;
        dirty=true;
    }
    if (pointed && hover_time && now-hover_time>=38) {
        hover_time=0;
        dirty=true;
    }
}
void draw_dock() {
    auto r=dock();
    shadow(r,23);
    glass(r,23,night?dark:0xf1f6ff,night?187:156);
    for (int i=0;i<pin_count();++i) {
        auto app=pinned(i);
        auto b=slot(i);
        int x=b.x+29;
        if (i==1 || i==6) flat({b.x-5,b.y+10,1,44},ink,64);
        bool active=visible && app==stack[visible-1];
        if (active) box({b.x+2,b.y,55,61},15,snow,86);
        bool over=hover==i && !overlay && !dragging && !drawing;
        int size=50+lift[i], y=r.y+8-lift[i]*5/4;
        box({x-size/2+2,y+4,size-4,size-3},13,0x172035,55);
        app_icon(app,x-size/2,y,size);
        if (app!=Apps && windows[app].open) dot(x,r.y+64,2,active?accent:ink);
        if (over) {
            const char* tip=app==Apps?"All applications":catalog[app].name;
            int w=measure(tip,small)+24;
            if (!hover_time && app!=Apps && windows[app].open && previews[app].w) {
                auto& p=previews[app];
                int left=clamp(x-104,8,width-216);
                Rect preview={left,r.y-172,208,148};
                shadow(preview,14);
                box(preview,14,dark,249,snow,92);
                bitmap({left+104-p.w/2,preview.y+63-p.h/2,p.w,p.h},p.pixels,p.w,p.h);
                center(left+104,r.y-35,tip,small,snow);
            } else {
                box({x-w/2,r.y-49,w,29},9,dark,242);
                center(x,r.y-29,tip,small,snow);
            }
        }
    }
}
void window(App app, bool focus, bool click=false) {
    auto r=windows[app].frame;
    if (!click) {
        shadow(r,15);
        box(r,15,app==Terminal?dark:paper,255,night?edge:snow,190);
        box({r.x+1,r.y+1,r.w-2,title_h-1},14,focus?tile:paper);
        flat({r.x+1,r.y+25,r.w-2,21},focus?tile:paper);
        flat({r.x+1,r.y+45,r.w-2,1},edge);
        app_icon(app,r.x+15,r.y+10,26);
        label(r.x+50,r.y+29,catalog[app].name,body,focus?ink:dim);
        for (int i=0;i<3;++i) {
            int x=r.right()-25-34*i, y=r.y+23;
            bool over=focus && hover==110+i;
            box({x-14,y-14,28,28},8,i==0?coral:accent,over?255:0);
            Color c=over?snow:dim;
            if (i==0) {
                line(x-5,y-5,x+5,y+5,c); line(x-5,y+5,x+5,y-5,c);
            } else if (i==1) {
                box({x-5,y-5,11,11},2,c,0,c,255);
                if (windows[app].maximized) flat({x-3,y-2,7,1},c);
            } else flat({x-5,y+3,11,2},c);
        }
    }
    if (app<Terminal) utility(app,inside(r),click);
    else system_app(app,inside(r),click);
    if (!click && (focus || !previews[app].w)) snapshot(app,r);
}
void drawer() {
    Rect r=menu_rect();
    flat(screen(),0x071332,72);
    shadow(r,22);
    box(r,22,paper,251,edge,245);
    box({r.x+22,r.y+19,r.w-44,44},12,tile,255,edge,255);
    dot(r.x+45,r.y+39,8,dim); dot(r.x+45,r.y+39,6,tile);
    line(r.x+51,r.y+45,r.x+56,r.y+50,dim);
    label(r.x+69,r.y+47,length?query.data:"Find apps, shell commands or ask a question",body,length?ink:dim,500);
    if (length) flat({r.x+69+min(502,measure(query.data,body)),r.y+30,2,22},accent);
    int n=overlay==Drawer?Apps:6;
    for (int i=0;i<n;++i) {
        int id=result(i);
        auto b=choice(i);
        if (id<0) {
            if (!i) {
                app_icon(Brand,b.x+10,b.y+5,30);
                label(b.x+54,b.y+25,"Press Enter to preview this request in Terminal",body,highlight());
            }
            break;
        }
        bool over=hover==200+i || selection==i;
        if (over) box(b,13,highlight(),40);
        auto name=id<Apps?catalog[id].name:commands[id-Apps];
        if (overlay==Drawer) {
            app_icon(id,b.x+b.w/2-30,b.y+7,60);
            center(b.x+b.w/2,b.y+89,name,body,ink);
        } else {
            app_icon(id<Apps?id:Terminal,b.x+12,b.y+6,28);
            label(b.x+54,b.y+25,name,body,ink);
            right(b.right()-15,b.y+24,id<Apps?"Application":"Shell command",small,dim);
        }
    }
}
void draw() {
    if (recache) render_base();
    restore_panel(screen());
    if (hover>=10+Apps && hover<10+2*Apps && shortcuts) {
        int i=hover-10-Apps;
        box(shortcut(i),13,snow,40,snow,70);
        draw_shortcut(i);
    }
    if (widgets) paint_widgets(hover>=600 && hover<600+Apps?App(hover-600):Apps);
    for(int i=0;i<visible;++i) {
        if (dragging && i==visible-1 && snap_target()!=2) {
            auto snap=snap_frame(snap_target());
            box(snap,15,accent,58,snow,222);
            box({snap.x+2,snap.y+2,snap.w-4,snap.h-4},13,accent,0,highlight(),215);
        }
        tracking=i==visible-1 && !overlay;
        if (tracking) control_count=0;
        window(stack[i],i==visible-1);
    }
    tracking=false;
    menubar();
    draw_dock();
    if (overlay==Quick) paint_quick(hover-700);
    else if (overlay==Overview) overview();
    else if (overlay) drawer();
    if (toast.until>now && !overlay) {
        auto r=message_rect();
        shadow(r,15);
        box(r,15,tile);
        app_icon(toast.app,r.x+14,r.y+15,42);
        label(r.x+70,r.y+30,toast.title.data,body,ink,252);
        label(r.x+70,r.y+52,toast.message.data,small,dim,252);
    }
    damage(screen());
    dirty=false;
}

int target() {
    if (overlay==Quick) return 700+quick_target();
    if (overlay==Overview) {
        for (int i=0;i<opened;i++) if (overview_tile(i).hit(mx,my)) return 500+i;
        return -1;
    }
    if (overlay) {
        for (int i=0; i<(overlay==Drawer?Apps:6); ++i)
            if (choice(i).hit(mx,my)) return 200+i;
        return -1;
    }
    if (my<bar) {
        if (mx<357) return mx<264?100:101;
        if (mx>=width-188) return 105;
        if (mx>=width-236) return 104;
        if (mx>=width-274) return 103;
        if (opened && mx>=width-316) return 102;
        return -1;
    }
    for (int i=0;i<pin_count();++i) if (slot(i).hit(mx,my)) return i;
    for (int i=visible-1;i>=0;--i) {
        auto r=windows[stack[i]].frame;
        if (!r.hit(mx,my)) continue;
        for (int j=0;j<3;++j)
            if (Rect{r.right()-39-j*34,r.y+9,28,28}.hit(mx,my)) return 110+j;
        if (i==visible-1)
            for (int k=0;k<control_count;++k)
                if (controls[k].hit(mx,my)) return 400+k;
        return 300+i;
    }
    auto widget=widget_target();
    if (widget!=Apps) return 600+widget;
    if (shortcuts)
        for (int i=0;i<Apps;++i) if (shortcut(i).hit(mx,my)) return 10+Apps+i;
    return -1;
}
void pointer(Input e) {
    bool down=e.buttons&1, press=down && !(last_buttons&1);
    bool context=(e.buttons&2) && !(last_buttons&2);
    last_buttons=e.buttons;
    mx=clamp(mx+e.dx,0,width-1);
    my=clamp(my+e.dy,0,height-1);
    cursor(mx,my);
    if (!down) {
        if (dragging && visible) {
            auto& win=windows[stack[visible-1]];
            if (snap_target()!=2) arrange(win,snap_target());
            dirty=true;
        }
        dragging=drawing=false;
    }
    if (dragging && visible) {
        auto& win=windows[stack[visible-1]];
        if (win.side) {
            grab_x=grab_x*win.saved.w/win.frame.w;
            arrange(win,win.side);
        }
        auto& r=win.frame;
        r.x=clamp(mx-grab_x,0,width-r.w);
        r.y=clamp(my-grab_y,bar,height-dock_h-24-r.h);
        dirty=true;
        return;
    }
    if (drawing && visible) {
        sketch_move(inside(windows[Sketch].frame),false);
        return;
    }
    int over=target();
    if (over!=hover) { dirty=true; hover=over; hover_time=now; }
    if (context && !overlay && over==-1 && my>=bar) { toggle(Quick); return; }
    if (!press) return;
    dirty=true;
    if (overlay==Quick) {
        if (!quick_area().hit(mx,my)) overlay=None;
        else quick_action(over-700);
        return;
    }
    if (overlay==Overview) {
        if (over>=500 && over<500+opened) launch(recent[over-500]);
        else overlay=None;
        return;
    }
    if (toast.until>now && message_rect().hit(mx,my)) { toast.until=0; return; }
    if (over>=600 && over<600+Apps) { launch(App(over-600)); return; }
    if (overlay) {
        if (over>=200 && over<212) {
            int i=over-200;
            if (result(i)>=0 || !i) choose(i);
        } else if (!menu_rect().hit(mx,my)) overlay=None;
        return;
    }
    if (my<bar) {
        if (mx<264) toggle(Drawer);
        else if (mx<357) home();
        else if (over==102) { toggle(Overview); }
        else if (over==103) toggle(Search);
        else if (over==104) toggle(Quick);
        else if (mx>=width-188) launch(Calendar);
        return;
    }
    if (over>=0 && over<pin_count()) {
        App app=pinned(over);
        if (app==Apps) toggle(Drawer);
        else if (visible && stack[visible-1]==app) hide(app);
        else launch(app);
        return;
    }
    for (int i=visible-1;i>=0;--i) {
        App app=stack[i];
        auto& win=windows[app];
        auto r=win.frame;
        if (!r.hit(mx,my)) continue;
        if (over==110) { hide(app,true); return; }
        if (over==112) { hide(app); return; }
        if (i!=visible-1) launch(app);
        if (over==111) arrange(win);
        else if (my<r.y+title_h) {
            dragging=!win.maximized;
            grab_x=mx-r.x;
            grab_y=my-r.y;
        } else {
            window(app,true,true);
            if (app==Sketch) drawing=sketch_move(inside(r),true);
        }
        return;
    }
    if (over>=10+Apps && over<10+2*Apps) launch(App(over-10-Apps));
}
void handle(Input e) {
    unsigned key=e.key;
    if (!key) { pointer(e); return; }
    dirty=true;
    if (key&serial_mask) {
        if (!visible || stack[visible-1]!=Terminal) launch(Terminal);
        terminal_input(key&127);
    } else if (key==cycle_key) cycle();
    else if (key==cycle_end) {
        if (overlay==Overview) launch(recent[selection]);
    } else if (key==overview_key) { if (opened) toggle(Overview); }
    else if (key==launcher_key) toggle(Search);
    else if (key==hud_key) {
        if (visible && stack[visible-1]==Kernel) hide(Kernel);
        else launch(Kernel);
    } else if (key==27) {
        if (overlay) toggle(overlay);
        else if (visible) hide(stack[visible-1]);
    } else if (overlay==Overview) {
        if (key=='\n') launch(recent[selection]);
        else {
            int delta=key==up_key?-4:key==down_key?4:key==left_key?-1:1;
            selection=(selection+delta+opened*4)%opened;
        }
    } else if (overlay==Quick) {
        if (key=='\n') launch(Settings);
    } else if (overlay) {
        int n=overlay==Drawer ? 12 : 6;
        if (key=='\n') { choose(selection); return; }
        if (key==up_key || key==down_key || key==left_key || key==right_key || key=='\t') {
            int delta=key==up_key||key==down_key ? (overlay==Drawer?4:1) : 1;
            if (key==up_key || key==left_key) delta=-delta;
            int next=(selection+n+delta)%n;
            selection=result(next)<0?0:next;
        } else {
            if ((key==8 || key==127) && length) query.data[--length]=0;
            else if (key>=32 && key<127 && length<58) query.data[length++]=key;
            selection=0;
            overlay=length?Search:Drawer;
        }
    } else if (key==snap_left || key==snap_right) {
        if (visible) arrange(windows[stack[visible-1]],key==snap_left?-1:1);
    } else if (key=='\t') {
        bool back=visible && stack[visible-1]==Travel;
        launch(back?Terminal:Travel);
        sys::print(back?"[workspace] terminal\n":"[workspace] runtime\n");
    } else {
        if (!visible) launch(Terminal);
        auto app=stack[visible-1];
        if (app==Terminal) terminal_input(key);
        else if (app<Terminal) utility_key(app,key);
    }
}

void sample() {
    Metrics next{};
    if (!sys::metrics(next)) return;
    for (unsigned i=0;i<next.cores;++i) {
        auto ticks=next.ticks[i]-stats.ticks[i];
        auto busy=next.busy[i]-stats.busy[i];
        loads[i][samples%64]=ticks?min(100,busy*100/ticks):0;
    }
    ++samples;
    if (next.restarts!=stats.restarts) {
        auto role=Role(next.restart_role);
        notify(role==Role::disk?"Disk driver recovered":role==Role::input?"Keyboard & mouse recovered":
               role==Role::serial?"Serial driver recovered":"Runtime restarted",
               String{}.add("Fault at 0x").hex(next.fault_address).add("   /   ").num(next.restart_us).add(" us").data,Drivers);
    }
    if (next.messages!=stats.messages) traffic=now;
    dirty|=stats.epoch/60!=next.epoch/60;
    if (widgets && next.epoch!=stats.epoch) {
        // Only touch the clock and meters when the desktop is clear.
        if (visible || overlay || toast.until || dirty || fading()) dirty=true;
        else widget_refresh=true;
    }
    stats=next;
    auto date=date_from_epoch(stats.epoch);
    recache|=today.day!=date.day;
    today=date;
    revision=__atomic_load_n(&sys::bus().revision,__ATOMIC_ACQUIRE);
    snapshots=clamp(__atomic_load_n(&sys::bus().checkpoint_id,__ATOMIC_ACQUIRE),0,4);
    rewinds=__atomic_load_n(&sys::bus().rewinds,__ATOMIC_ACQUIRE);
    for (int i=0;i<visible;++i)
        if (stack[i]>=Kernel || stack[i]==Clock || stack[i]==Calendar) dirty=true;
}
Word clock_cycles() {
    uint32_t a, b;
    asm volatile("lfence; rdtsc; lfence" : "=a"(a), "=d"(b) : : "memory");
    return (Word(b)<<32) | a;
}
void profile_frames() {
    cancel_fade();
    // Compare the same moving-cursor workload with and without damage tracking.
    for (int pass = 0; pass < 2; ++pass) {
        Word timings[120];
        for (int i = 0; i < 120; ++i) {
            auto start = clock_cycles();
            cursor(width/2 + i, height-46);
            if (pass == 0) draw();
            present();
            Word elapsed = (clock_cycles() - start) * 1000000 / stats.tsc_per_ms;
            int j = i;
            while (j && timings[j-1] > elapsed) {
                timings[j] = timings[j-1];
                --j;
            }
            timings[j] = elapsed;
        }
        String report;
        report.add("[frames] mode=").add(pass ? "dirty" : "full")
              .add(" p50_ns=").num(timings[59]).add(" p95_ns=").num(timings[113])
              .add(" p99_ns=").num(timings[118]).add('\n');
        sys::print(report.data);
    }
    // Include waiting for every display tick in a separate paced sample.
    sys::call(Call::wait_frame,display);
    auto begin = clock_cycles();
    for (int i = 0; i < 120; ++i) {
        cursor(width/2 + 119 - i, height-46);
        present();
        sys::call(Call::wait_frame,display);
    }
    auto duration = (clock_cycles() - begin) * 1000 / stats.tsc_per_ms;
    sys::print(String{}.add("[paced] frames=120 elapsed_us=").num(duration).add('\n').data);
    cursor(mx,my);
    dirty = true;
}
}

void launch(App app) {
    if (app>=Apps) return;
    hide(app);
    auto& w=windows[app];
    if (!w.open) {
        auto area=work_area();
        int ww=min(catalog[app].w,area.w), hh=min(catalog[app].h,area.h);
        int shift=visible ? (visible%2?1:-1)*(52+visible*20) : 0;
        w.frame={clamp((width-ww)/2+shift,6,width-ww-6),
                 clamp(area.y+(area.h-hh)/2+shift/3,area.y,area.bottom()-hh),ww,hh};
        w.open=true;
    }
    dissolve(overlay?screen():w.frame);
    remember(app);
    stack[visible++]=app;
    overlay=None;
    sys::print(String{}.add("[open] ").add(catalog[app].name).add('\n').data);
}

void notify(const char* title, const char* body, App app) {
    toast={String{}.add(title),String{}.add(body),app,now+300};
    dirty=true;
}

void desktop() {
    canvas=sys::map_surface(false);
    if (!canvas || !sys::connect() || !init()) {
        sys::print("[desktop] framebuffer unavailable\n");
        sys::exit();
    }
    mx=width/2; my=height-116;
    cursor(mx,my);
    sample();
    flat(screen(),0x131d37);
    app_icon(Brand,width/2-40,height/2-78,80);
    center(width/2,height/2+48,"AetherOS",hero,snow);
    damage(screen());
    present();
    sync_appearance();
    if (effects) begin_fade(screen());
    draw();
    present();
    while (fading()) {
        sys::call(Call::wait_frame,display);
        present();
    }
    sys::print("[desktop] ready\n");
    Word last=0;
    for (;;) {
        now=sys::now();
        if (now-last>=25) { sample(); last=now; }
        sync_appearance();
        service_notes();
        read_output();
        Input event;
        bool motion=false;
        while (sys::bus().events.pop(event)) {
            handle(event);
            motion|=!event.key;
        }
        if (__atomic_exchange_n(&sys::bus().benchmark,0,__ATOMIC_ACQ_REL)) profile_frames();
        if (toast.until && now>=toast.until) { toast.until=0; dirty=true; }
        update_dock();
        if (!effects || dragging || drawing) cancel_fade();
        if (dirty) { draw(); motion=true; }
        else if (widget_refresh) {
            auto r=widget_area();
            Rect area{r.x-18,r.y-11,r.w+36,r.h+36};
            restore_panel(area);
            paint_widgets(hover>=600 && hover<600+Apps?App(hover-600):Apps);
            damage(area);
            motion=true;
        }
        widget_refresh=false;
        if (motion || fading()) present();
        sys::call(Call::wait_frame,display);
    }
}
}

void desktop_server() { desk::desktop(); }
