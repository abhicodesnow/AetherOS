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
    int side, owner;
};
Window windows[Apps];
App stack[Apps];
int visible;
constexpr int desks=3;
struct Workspace { App order[Apps]; int count; };
Workspace workspaces[desks];
int current;
constexpr Color sea=0x78ead9, peach=0xffbc82;

bool dragging, drawing, widget_refresh, dock_refresh, bar_refresh;
unsigned updates, shortcut_changes;
int grab_x, grab_y;
unsigned last_buttons;
enum Overlay { None, Drawer, Search, Quick, Overview };
Overlay overlay;
Text query;
int length, selection;
int hover=-1;
Word hover_time, last_motion;
int lift[Apps+1];
unsigned changed_slots;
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

int overview_step() { return min(162,(height-80)/((opened+3)/4)); }
Rect overview_area() {
    int w=min(4,opened)*213+30, h=((opened+3)/4)*overview_step()+72;
    return {(width-w)/2,(height-h)/2,w,h};
}
Rect overview_tile(int i) {
    auto b=overview_area();
    int n=min(4,opened-i/4*4);
    return {b.x+(b.w-n*213)/2+i%4*213+4,b.y+54+i/4*overview_step(),205,overview_step()-8};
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
constexpr App dock_items[]={Apps,Notes,Sketch,Calculator,Clock,Calendar,Files,Browser,Terminal,Kernel,Travel,Settings};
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
    return {r.x+10+i*59+(i>0?9:0)+(i>=8?9:0),r.y+4,59,r.h-8};
}
Rect message_rect() { return {width-352,bar+12,338,72}; }
Rect menu_rect() {
    int h=overlay==Search ? 332 : 440;
    return {(width-628)/2,(height-h)/2-12,628,h};
}
Rect choice(int i) {
    auto r=menu_rect();
    if (overlay==Search) return {r.x+18,r.y+74+i*40,592,39};
    return {r.x+26+(i%4)*145,r.y+74+(i/4)*88,141,86};
}
// Rank complete names first, followed by prefixes and subsequences.
// Otherwise "ps" picks Processes ahead of the shell command.
int match_rank(const char* name) {
    bool prefix=true;
    auto* pattern=query.data;
    while (*pattern && *name) {
        auto a=*pattern, b=*name++;
        if (a>='A' && a<='Z') a+=32;
        if (b>='A' && b<='Z') b+=32;
        if (a==b) ++pattern;
        else prefix=false;
    }
    if (*pattern) return -1;
    if (!prefix) return 2;
    return *name?1:0;
}
constexpr const char* commands[]={"memory","status","ps","run","snapshot","increment","rewind","help"};
constexpr int command_count=sizeof(commands)/sizeof(*commands);
int result(int index) {
    if (!length) return index<Apps ? index : -1;
    for (int rank=0;rank<=2;++rank) {
        for (int i=0;i<Apps+command_count;++i) {
            const char* name=i<Apps ? catalog[i].name : commands[i-Apps];
            int score=match_rank(name);
            if (i==Terminal && workspace_attached() && match_rank("bash")==0) score=0;
            if (score==rank && !index--) return i;
        }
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
void change_desk(int next) {
    if (next<0 || next>=desks || current==next) return;
    auto& old=workspaces[current];
    old.count=visible;
    for (int i=0;i<visible;++i) old.order[i]=stack[i];
    current=next;
    auto& dest=workspaces[current];
    visible=dest.count;
    for (int i=0;i<visible;++i) stack[i]=dest.order[i];
    overlay=None;
    dragging=drawing=false;
    hover=-1;
    cancel_fade();
    dirty=true;
    sys::print(String{}.add("[desk] ").num(current+1).add('\n').data);
}
void send_window(int next) {
    if (next==current || !visible) return;
    auto app=stack[visible-1];
    hide(app);
    windows[app].owner=next;
    change_desk(next);
    launch(app);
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
    if (i>=0 && i<Apps) {
        if (i==Terminal && match_rank("bash")==0) select_bash();
        launch(App(i));
    }
    else if (i>=Apps || length) {
        native_shell();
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
        if (view.w) bitmap({cx-view.w/2,r.y+(r.h-28-view.h)/2,view.w,view.h},
                            view.pixels,view.w,view.h);
        else app_icon(app,cx-26,r.y+36,52);
        auto title=catalog[app].name;
        app_icon(app,r.x+12,r.bottom()-32,22);
        label(r.x+40,r.bottom()-15,title,small,active?snow:ink);
        int owner=windows[app].owner;
        Color badge=active?snow:owner==current?highlight():dim;
        box({r.right()-42,r.bottom()-31,30,21},6,badge,30);
        center(r.right()-27,r.bottom()-16,String{}.num(owner+1,2).data,mono_s,badge);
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
void emphasize(int i) {
    box(shortcut(i),13,snow,40,snow,70);
    draw_shortcut(i);
}
// An icon under a window or its shadow needs the complete stacking order.
bool unobstructed(int i) {
    auto r=shortcut(i);
    for (int n=0;n<visible;n++) {
        auto w=windows[stack[n]].frame;
        if (r.x<w.right()+18 && r.right()>w.x-18 &&
            r.y<w.bottom()+25 && r.bottom()>w.y-11) return false;
    }
    return true;
}
void repaint_shortcuts() {
    for (int i=0;i<Apps;i++) if (shortcut_changes&(1u<<i)) {
        auto r=shortcut(i);
        restore_panel(r);
        if (hover==10+Apps+i) emphasize(i);
        remember_layer(r);
        damage(r);
    }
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
Rect desk_button(int i) { return {width/2-90+60*i,4,56,28}; }
void menubar() {
    // The summit and the three numbered desks share a single horizon.
    Color base=night?0x090f20:0x102339;
    flat({0,0,width,bar},base);
    flat({0,bar-1,width,1},sea,58);
    for (int i=0;i<bar-1;++i)
        flat({0,i,147-i/2,1},night?0x152437:0x18384a);
    app_icon(Brand,14,1,33);
    label(54,24,"AetherOS",body,snow);
    if (hover==100 || overlay==Drawer) box({152,4,98,28},7,sea,36);
    for (int i=0;i<4;i++) box({164+i%2*8,11+i/2*8,6,6},1,sea);
    label(187,23,"Apps",small,snow);
    line(227,16,231,20,sea); line(231,20,235,16,sea);
    if (hover==101) box({264,4,92,28},7,sea,36);
    box({270,12,15,11},2,sea,0,sea,255);
    flat({274,25,7,1},sea);
    label(293,23,"Desktop",small,snow);
    if (visible && width>=1160) {
        flat({368,11,1,14},snow,52);
        label(385,23,catalog[stack[visible-1]].name,small,peach,107);
    }
    for (int i=0;i<desks;i++) {
        auto b=desk_button(i);
        bool active=i==current;
        auto c=active?base:hover==120+i?snow:0xa3bbce;
        box(b,7,active?sea:snow,active?255:hover==120+i?48:15);
        int windows_here=active?visible:workspaces[i].count;
        // A live miniature layout distinguishes occupied and empty desks.
        box({b.x+8,12,17,12},2,c,0,c,225);
        if (windows_here) flat({b.x+10,14,windows_here>1?6:13,8},c);
        if (windows_here>1) flat({b.x+17,14,6,8},c,176);
        label(b.x+31,23,String{}.num(i+1,2).data,mono_s,c);
    }
    int x=width-260;
    if (opened) {
        if (hover==102 || overlay==Overview) box({x-56,4,36,28},7,sea,36);
        box({x-48,10,15,11},2,snow,0,snow,255);
        box({x-43,15,15,11},2,base,255,snow,255);
    }
    if (hover==103 || overlay==Search) box({x-16,4,36,28},7,sea,36);
    if (hover==104 || overlay==Quick) box({x+24,4,36,28},7,sea,36);
    dot(x,16,7,snow); dot(x,16,5,base);
    for(int k=0;k<2;++k) line(x+5,21+k,x+10,26+k,snow);
    for (int i=0;i<2;++i) {
        flat({x+32,13+9*i,18,2},snow);
        dot(x+37+8*i,14+9*i,3,snow);
        dot(x+37+8*i,14+9*i,1,base);
    }
    flat({x+68,10,1,16},snow,54);
    String date;
    date.add(weekdays[today.weekday]).add(", ").add(months[today.month-1][0])
        .add(months[today.month-1][1]).add(months[today.month-1][2]).add(' ').num(today.day);
    auto clock=local_time(show_seconds);
    int room=width-30-measure(clock.data,body)-(x+86);
    if (measure(date.data,small)>room)
        date=String{}.add(months[today.month-1][0]).add(months[today.month-1][1])
                     .add(months[today.month-1][2]).add(' ').num(today.day);
    label(x+86,23,date.data,small,snow,room);
    right(width-20,24,clock.data,body,sea);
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
        changed_slots|=1u<<i;
        int delta=target-lift[i];
        lift[i]+=effects ? clamp(delta,-step*2,step*2) : delta;
        dock_refresh=true;
    }
    if (pointed && hover_time && now-hover_time>=38) {
        hover_time=0;
        dock_refresh=true;
    }
}
Rect dock_strip(bool preview) {
    auto r=dock();
    int margin=preview?190:73;
    return {r.x-103,r.y-margin,r.w+206,margin+height-r.y};
}
bool preview_visible;
void dock_shelves() {
    auto r=dock();
    // Window shadows stop above the dock. Only the wallpaper, theme or
    // number of running applications can change the shelf background.
    static int style=-1, span;
    static bool dark_mode;
    static_assert(Apps*59+59+38<=960);
    [[gnu::section(".pixels")]] static Color shelf_pixels[960*(dock_h+4)];
    Rect area{r.x,r.y,r.w,r.h+4};
    if (style==wallpaper && span==r.w && dark_mode==night) {
        bitmap(area,shelf_pixels,area.w,area.h);
        return;
    }
    style=wallpaper;
    span=r.w;
    dark_mode=night;
    // Three separate shelves keep launch, everyday apps and system tools legible.
    for (int group=0;group<3;++group) {
        int start=group==0?0:group==1?1:8;
        int end=group==0?0:group==1?7:pin_count()-1;
        auto left=slot(start), right=slot(end);
        Rect shelf{left.x-1,r.y,right.right()-left.x+2,r.h};
        box({shelf.x,shelf.y+4,shelf.w,shelf.h},16,0x051021,80);
        box(shelf,16,group==0?0x16394c:night?0x0c1428:0x122339,232,
            group==0?sea:0xd6f7ff,group==0?206:100);
        if (group) {
            int mid=shelf.x+shelf.w/2;
            flat({mid-19,r.y,38,2},group==1?peach:sea);
        }
    }
    read_pixels(area,shelf_pixels);
}
int tip_slot=-1;
void draw_dock(unsigned slots=~0u) {
    auto r=dock();
    preview_visible=false;
    tip_slot=-1;
    changed_slots=0;
    for (int i=0;i<pin_count();++i) {
        if (!(slots&(1u<<i))) continue;
        auto app=pinned(i);
        auto b=slot(i);
        int x=b.x+29;
        bool active=visible && app==stack[visible-1];
        if (active) box({b.x+2,b.y,55,61},12,sea,36);
        bool over=hover==i && !overlay && !dragging && !drawing;
        int size=50+lift[i], y=r.y+8-lift[i]*5/4;
        if (app==Apps) { size-=8; y+=5; }
        app_icon(app,x-size/2,y,size);
        if (app!=Apps && windows[app].open) {
            if (active) box({x-10,r.y+62,20,3},1,sea);
            else dot(x,r.y+64,2,windows[app].owner==current?snow:peach);
        }
        if (over) {
            tip_slot=i;
            const char* tip=app==Apps?"All applications":catalog[app].name;
            int w=measure(tip,small)+24;
            if (!hide_previews && !hover_time && app!=Apps && windows[app].open && previews[app].w) {
                preview_visible=true;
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
        shadow(r,15,bar,dock().y-2);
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
            app_icon(id,b.x+b.w/2-30,b.y+3,60);
            center(b.x+b.w/2,b.y+80,name,body,ink);
        } else {
            app_icon(id<Apps?id:Terminal,b.x+12,b.y+6,28);
            label(b.x+54,b.y+25,name,body,ink);
            right(b.right()-15,b.y+24,id<Apps?"Application":"Shell command",small,dim);
        }
    }
}
struct DragCache {
    Rect bounds;
    int snap;
    App app;
    bool valid;
};
DragCache drag_cache;
bool dock_cached;
void repaint_dock() {
    // The cached strip includes the translucent shelves. Restore only the
    // moving icons and the previous label, unless a thumbnail covered them.
    auto r=dock();
    if (preview_visible) {
        auto strip=dock_strip(true);
        repaint_layer(strip);
        damage(strip);
        draw_dock();
    } else {
        if (tip_slot>=0) {
            Rect old{slot(tip_slot).x+29-103,r.y-50,206,31};
            repaint_layer(old);
            damage(old);
        }
        if (hover>=0 && hover<pin_count()) changed_slots|=1u<<hover;
        for (int i=0;i<pin_count();++i) if (changed_slots&(1u<<i)) {
            auto b=slot(i);
            Rect icon_area{b.x-3,r.y-8,65,76};
            repaint_layer(icon_area);
            damage(icon_area);
        }
        draw_dock(changed_slots);
        if (preview_visible) damage(dock_strip(true));
        else if (tip_slot>=0) damage({slot(tip_slot).x+29-103,r.y-50,206,31});
    }
    dock_refresh=false;
}
bool repaint_drag() {
    if (!drag_cache.valid || !visible || stack[visible-1]!=drag_cache.app ||
        snap_target()!=drag_cache.snap) return false;
    Rect old=drag_cache.bounds, r=windows[drag_cache.app].frame;
    if (old.w!=r.w || old.h!=r.h) return false;
    int left=min(old.x,r.x)-18, top=max(bar,min(old.y,r.y)-11);
    int right=max(old.right(),r.right())+18;
    int bottom=min(dock().y-2,max(old.bottom(),r.bottom())+25);
    Rect patch{left,top,right-left,bottom-top};
    // The cached window overwrites the interior. Only the exposed strips,
    // shadow and rounded corners need the desktop underneath restored.
    repaint_layer({left,top,patch.w,r.y+15-top});
    repaint_layer({left,r.bottom()-15,patch.w,bottom-r.bottom()+15});
    repaint_layer({left,r.y+15,r.x-left,r.h-30});
    repaint_layer({r.right(),r.y+15,right-r.right(),r.h-30});
    shadow(r,15,bar,dock().y-2);
    move_window(r);
    damage(patch);
    drag_cache.bounds=r;
    return true;
}
void draw() {
    bool moving=dragging && visible && !overlay && !toast.until && !recache && !fading();
    if (moving && repaint_drag()) { dirty=false; return; }
    drag_cache.valid=dock_cached=false;
    if (recache) render_base();
    restore_panel(screen());
    if (hover>=10+Apps && hover<10+2*Apps && shortcuts) emphasize(hover-10-Apps);
    if (widgets) paint_cards(hover);
    for(int i=0;i<visible;++i) {
        if (dragging && i==visible-1 && snap_target()!=2) {
            auto snap=snap_frame(snap_target());
            box(snap,15,accent,58,snow,222);
            box({snap.x+2,snap.y+2,snap.w-4,snap.h-4},13,accent,0,highlight(),215);
        }
        if (moving && i==visible-1) {
            menubar();
            dock_shelves();
            draw_dock();
            remember_layer(screen());
        }
        tracking=i==visible-1 && !overlay;
        if (tracking) control_count=0;
        window(stack[i],i==visible-1);
    }
    tracking=false;
    if (moving) {
        auto app=stack[visible-1];
        auto r=windows[app].frame;
        remember_window(r);
        drag_cache={r,snap_target(),app,true};
    } else {
        menubar();
        dock_shelves();
        if (!overlay) {
            remember_layer(dock_strip(true));
            dock_cached=true;
        }
        draw_dock();
    }
    dock_refresh=false;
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
        for (int i=0;i<desks;i++) if (desk_button(i).hit(mx,my)) return 120+i;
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
    if (widgets && timeline_area().hit(mx,my))
        return checkpoint_button().hit(mx,my)?620:600+Travel;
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
        if (drawing) dirty=true;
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
        if (toast.until || overlay) dirty=true;
        sketch_move(inside(windows[Sketch].frame),false);
        return;
    }
    int over=target();
    if (over!=hover) {
        auto neutral=[](int h) { return h==-1 || (h>=300 && h<300+Apps); };
        auto on_dock=[](int h) { return h>=0 && h<pin_count(); };
        auto icon=[](int h) { return h>=10+Apps && h<10+2*Apps; };
        auto control=[](int h) { return h>=400 && h<500; };
        auto menu=[](int h) { return (h>=100 && h<110) || (h>=120 && h<123); };
        if (!overlay && (neutral(hover) || on_dock(hover)) && (neutral(over) || on_dock(over))) {
            if (on_dock(hover) || on_dock(over)) dock_refresh=true;
        } else if (!overlay && !toast.until && tip_slot<0 && shortcuts &&
                   (neutral(hover) || icon(hover)) && (neutral(over) || icon(over))) {
            int targets[]={hover,over};
            for (int h : targets) if (icon(h)) {
                int index=h-10-Apps;
                if (unobstructed(index)) shortcut_changes|=1u<<index;
                else dirty=true;
            }
        } else if (!overlay && visible && (neutral(hover) || control(hover)) &&
                   (neutral(over) || control(over)) && !remote_console(stack[visible-1])) {
            invalidate(stack[visible-1]);
        } else if (!overlay && (neutral(hover) || menu(hover)) && (neutral(over) || menu(over))) {
            bar_refresh=true;
        } else dirty=true;
        hover=over;
        hover_time=now;
    }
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
    if (over==620) { submit("snapshot"); return; }
    if (over>=600 && over<600+Apps) { launch(App(over-600)); return; }
    if (overlay) {
        if (over>=200 && over<200+Apps) {
            int i=over-200;
            if (result(i)>=0 || !i) choose(i);
        } else if (!menu_rect().hit(mx,my)) overlay=None;
        return;
    }
    if (my<bar) {
        if (mx<264) toggle(Drawer);
        else if (mx<357) home();
        else if (over>=120 && over<120+desks) change_desk(over-120);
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
            drag_cache.valid=false;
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
    if (key==wheel_up || key==wheel_down) {
        if (!overlay && visible && windows[stack[visible-1]].frame.hit(mx,my)) {
            App app=stack[visible-1];
            if (workspace_key(app,key) && app==Files && !remote_console(app)) invalidate(app);
        }
        return;
    }
    if (overlay) dirty=true;
    if (key&serial_mask) {
        native_shell();
        if (!visible || stack[visible-1]!=Terminal) launch(Terminal);
        terminal_input(key&127);
        invalidate(Terminal);
    } else if (key>=desk_key && key<desk_key+desks) change_desk(key-desk_key);
    else if (key>=send_desk_key && key<send_desk_key+desks) send_window(key-send_desk_key);
    else if (key==cycle_key) { cycle(); dirty=true; }
    else if (key==cycle_end) {
        if (overlay==Overview) launch(recent[selection]);
    } else if (key==overview_key) { if (opened) toggle(Overview); }
    else if (key==launcher_key) toggle(Search);
    else if (key==hud_key) {
        if (visible && stack[visible-1]==Kernel) hide(Kernel);
        else launch(Kernel);
    } else if (!overlay && visible && key!=snap_left && key!=snap_right &&
               workspace_key(stack[visible-1],key)) {
        // Forwarded PTY keys change pixels only when the guest replies.
        if (!remote_console(stack[visible-1])) invalidate(stack[visible-1]);
        return;
    } else if (key==27) {
        if (overlay) toggle(overlay);
        else if (visible) hide(stack[visible-1]);
    } else if (overlay==Overview) {
        if (key=='\n') launch(recent[selection]);
        else if (key==left_key || key==right_key || key=='\t')
            selection=(selection+opened+(key==left_key?-1:1))%opened;
        else if (key==up_key || key==down_key) {
            int rows=(opened+3)/4;
            int row=(selection/4+rows+(key==up_key?-1:1))%rows;
            selection=min(row*4+selection%4,opened-1);
        }
    } else if (overlay==Quick) {
        if (key=='\n') launch(Settings);
    } else if (overlay) {
        int n=overlay==Drawer ? Apps : 6;
        if (key=='\n') { choose(selection); return; }
        if (key==up_key || key==down_key || key==left_key || key==right_key || key=='\t') {
            int delta=key==up_key||key==down_key ? (overlay==Drawer?4:1) : 1;
            if (key==up_key || key==left_key) delta=-delta;
            while (n>1 && result(n-1)<0) --n;
            selection=(selection+n+delta)%n;
        } else {
            if ((key==8 || key==127) && length) query.data[--length]=0;
            else if (key>=32 && key<127 && length<58) query.data[length++]=key;
            selection=0;
            overlay=length?Search:Drawer;
        }
    } else if (key==snap_left || key==snap_right) {
        if (visible) { arrange(windows[stack[visible-1]],key==snap_left?-1:1); dirty=true; }
    } else if (key=='\t') {
        bool back=visible && stack[visible-1]==Travel;
        if (back) native_shell();
        launch(back?Terminal:Travel);
        sys::print(back?"[workspace] terminal\n":"[workspace] runtime\n");
    } else {
        if (!visible) launch(Terminal);
        auto app=stack[visible-1];
        if (app==Terminal && !workspace_key(app,key)) terminal_input(key);
        else if (app<Terminal) utility_key(app,key);
        if (app==Notes || app==Calculator || app==Calendar || app==Terminal) {
            invalidate(app);
        }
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
    if (stats.epoch/60!=next.epoch/60 || (show_seconds && stats.epoch!=next.epoch)) {
        if (overlay) dirty=true;
        else bar_refresh=true;
    }
    if (widgets && next.epoch!=stats.epoch && !dragging && !drawing) {
        auto r=widget_area();
        bool covered=overlay || toast.until || fading();
        for (int i=0;i<visible;++i) {
            auto w=windows[stack[i]].frame;
            if (w.right()+36>r.x && w.y<r.bottom()+36) covered=true;
        }
        if (covered) dirty=true;
        else widget_refresh=true;
    }
    stats=next;
    auto date=date_from_epoch(stats.epoch);
    if (today.day!=date.day) recache=dirty=true;
    today=date;
    static unsigned last_save;
    auto saves=__atomic_load_n(&sys::bus().saves,__ATOMIC_ACQUIRE);
    auto old_revision=revision, old_snapshots=snapshots, old_rewinds=rewinds;
    revision=__atomic_load_n(&sys::bus().revision,__ATOMIC_ACQUIRE);
    snapshots=clamp(__atomic_load_n(&sys::bus().checkpoint_id,__ATOMIC_ACQUIRE),0,4);
    rewinds=__atomic_load_n(&sys::bus().rewinds,__ATOMIC_ACQUIRE);
    bool changed=old_revision!=revision || old_snapshots!=snapshots ||
                 old_rewinds!=rewinds || last_save!=saves;
    last_save=saves;
    if (widgets && changed) dirty=true;
    for (int i=0;i<visible;++i) {
        App app=stack[i];
        if (!dragging && !drawing && (app==Kernel || app==Processes || app==IPC ||
            app==Clock || (app==Travel && changed) || app==Drivers)) invalidate(app);
    }
}
// A partial update is safe only when nothing obscures the focused window.
// An update to a covered window needs the normal stack composition.
bool repaint_content() {
    unsigned pending=updates;
    updates=0;
    if (!pending || dirty || dragging) return false;
    for (int i=0;i<visible;++i) {
        auto app=stack[i];
        if (!(pending&(1u<<app))) continue;
        if (i!=visible-1 || overlay || toast.until || tip_slot>=0 || !dock_cached || drawing) {
            dirty=true;
            return false;
        }
        auto frame=windows[app].frame;
        auto r=inside(frame);
        if (!paint_console_rows(app,r)) {
            // Preserve the rounded bottom corners of the window.
            auto bg=app==Terminal?dark:paper;
            flat({r.x,r.y,r.w,r.h-15},bg);
            flat({r.x+15,r.bottom()-15,r.w-30,15},bg);
            tracking=true;
            control_count=0;
            if (app<Terminal) utility(app,r,false);
            else system_app(app,r,false);
            tracking=false;
            remember_layer(r);
            damage(r);
        }
        snapshot(app,frame);
        return true;
    }
    return false;
}
Word clock_cycles() {
    uint32_t a, b;
    asm volatile("lfence; rdtsc; lfence" : "=a"(a), "=d"(b) : : "memory");
    return (Word(b)<<32) | a;
}
void profile_motion() {
    // Inject only into an unobstructed Terminal title bar. Restore the user's
    // window, pointer and notification even when the original frame was tiled.
    if (!visible || overlay || dragging || drawing || last_buttons || stack[visible-1]!=Terminal) return;
    auto original=windows[Terminal];
    int ox=mx,oy=my;
    auto until=toast.until;
    toast.until=0;
    auto area=work_area();
    windows[Terminal]={{(width-710)/2,area.y+(area.h-432)/2,710,432},{},true,false,0,current};
    // Measure input dispatch, composition and presentation without the frame wait.
    for (int pass=0;pass<2;++pass) {
        Word ns[120];
        auto r=windows[Terminal].frame;
        int x=pass==0?r.x+220:width/2-200, y=pass==0?r.y+20:height-50;
        pointer({int16_t(x-mx),int16_t(y-my),0,0});
        if (!pass) pointer({0,0,0,1});
        draw(); present();
        for (int i=0;i<120;++i) {
            int sign=(i/30)%2?-1:1;
            auto start=clock_cycles();
            pointer({int16_t(sign*(pass?13:5)),int16_t(pass?0:sign*2),0,uint8_t(pass?0:1)});
            now=sys::now();
            update_dock();
            if (dirty) draw();
            else if (dock_refresh) repaint_dock();
            present();
            Word elapsed=(clock_cycles()-start)*1000000/stats.tsc_per_ms;
            int j=i;
            while (j && ns[j-1]>elapsed) { ns[j]=ns[j-1]; --j; }
            ns[j]=elapsed;
        }
        pointer({0,0,0,0});
        sys::print(String{}.add("[motion] ").add(pass?"dock":"drag").add(" p50_ns=").num(ns[59])
            .add(" p95_ns=").num(ns[113]).add(" p99_ns=").num(ns[118]).add('\n').data);
    }
    windows[Terminal]=original;
    toast.until=until;
    for (auto& amount:lift) amount=0;
    pointer({int16_t(ox-mx),int16_t(oy-my),0,0});
    update_dock();
}
void profile_frames() {
    cancel_fade();
    profile_motion();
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

void invalidate(App app) { updates|=1u<<app; }

void launch(App app) {
    if (app>=Apps) return;
    auto& w=windows[app];
    if (w.open && w.owner!=current) change_desk(w.owner);
    hide(app);
    if (!w.open) {
        auto area=work_area();
        int ww=min(catalog[app].w,area.w), hh=min(catalog[app].h,area.h);
        int shift=visible ? (visible%2?1:-1)*(52+visible*20) : 0;
        if (app==Terminal && workspace_attached()) {
            ww=min(832,area.w);
            hh=min(538,area.h);
        }
        w.frame={clamp((width-ww)/2+shift,6,width-ww-6),
                 clamp(area.y+(area.h-hh)/2+shift/3,area.y,area.bottom()-hh),ww,hh};
        w.owner=current;
        w.open=true;
    }
    dissolve(overlay?screen():w.frame);
    refresh_workspace(app);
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
        poll_workspace(visible?stack[visible-1]:Apps);
        Input event;
        bool motion=false;
        while (sys::bus().events.pop(event)) {
            // Finish the previous transition before processing a new action.
            // A release with no motion should leave a fresh fade intact.
            if (fading() && (event.key || event.dx || event.dy)) {
                cancel_fade();
                damage(screen());
                motion=true;
            }
            handle(event);
            motion|=!event.key;
        }
        if (__atomic_exchange_n(&sys::bus().benchmark,0,__ATOMIC_ACQ_REL)) profile_frames();
        if (toast.until && now>=toast.until) { toast.until=0; dirty=true; }
        update_dock();
        if (fading() && (!effects || dragging || drawing)) {
            cancel_fade();
            damage(screen());
            motion=true;
        }
        if (dock_refresh && (!dock_cached || overlay || dragging)) dirty=true;
        motion|=repaint_content();
        if (bar_refresh && !dirty) {
            menubar();
            damage({0,0,width,bar});
            motion=true;
        }
        bar_refresh=false;
        if (shortcut_changes && !dirty) repaint_shortcuts();
        shortcut_changes=0;
        if (dirty) { draw(); motion=true; }
        else {
            if (dock_refresh) { repaint_dock(); motion=true; }
            if (widget_refresh) {
                auto r=widget_area();
                Rect area{r.x-18,r.y-11,r.w+36,r.h+36};
                restore_panel(area);
                paint_widgets(hover>=600 && hover<600+Apps?App(hover-600):Apps);
                damage(area);
                motion=true;
            }
        }
        widget_refresh=false;
        if (motion || fading()) present();
        sys::call(Call::wait_frame,display);
    }
}
}

void desktop_server() { desk::desktop(); }
