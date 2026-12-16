#pragma once
#include "gfx.hpp"
#include "session.hpp"
#include "text.hpp"

namespace desk {
using namespace gfx;
using namespace abi;
using text::String;
constexpr Color snow=0xffffff, dark=0x141b2d;
inline bool night=false, widgets=true, effects=true;
inline bool twelve_hour, show_seconds, hide_previews;
inline constexpr const char* wallpapers[]={"Summit","Orbit","Dusk","Dunes","Aurora","Silk"};
static_assert(sizeof(wallpapers)/sizeof(*wallpapers)==wallpaper_count);
inline Color ink=0x192640, dim=0x596883, paper=0xf6f8fc, tile=snow,
             edge=0xdce3ee, coral=0xd84659, jade=0x04796b, well=0xe8edf6;
inline void set_theme(bool dark_mode) {
    night=dark_mode;
    ink=night?0xf1f5ff:0x192640;
    dim=night?0xb3bfd8:0x596883;
    paper=night?0x161e30:0xf6f8fc;
    tile=night?0x212d43:snow;
    edge=night?0x34435f:0xdce3ee;
    well=night?0x30405c:0xe8edf6;
    coral=night?0xff8296:0xd84659;
    jade=night?0x6ae2bf:0x04796b;
}

enum App { Notes, Calculator, Sketch, Clock, Calendar, Settings,
           Terminal, Kernel, Processes, IPC, Travel, Drivers, Files, Browser, Apps, Brand };
struct Entry { const char* name; int w, h; };
inline constexpr Entry catalog[] = {
    {"Notes",570,462}, {"Calculator",336,466}, {"Sketch",680,484},
    {"Clock",428,332}, {"Calendar",420,434}, {"Settings",612,480},
    {"Terminal",710,432}, {"Kernel",600,462}, {"Processes",568,436},
    {"IPC Flow",532,370}, {"Time Travel",646,478}, {"Drivers",550,410},
    {"Files",820,550}, {"Browser",900,600}
};
static_assert(sizeof(catalog)/sizeof(Entry) == Apps);

extern int mx, my, wallpaper;
extern bool shortcuts, dirty, recache;
extern Color accent;
constexpr Color choices[]={0x305fe1,0x8143ca,0xc43769,0xb94b12,0x007960,0x25334c};
void sync_appearance();
extern Metrics stats;
extern Surface* canvas;
extern Word now;
extern unsigned revision, snapshots, rewinds;
extern uint8_t loads[8][64];
extern unsigned samples;
extern Word traffic;
struct Date { int year, month, day, weekday; };
extern Date today;
extern const char* months[12];
extern const char* weekdays[7];
Date date_from_epoch(Word seconds);
String time_string(Word seconds, bool show_seconds = true);
inline void center(int x, int y, const char* s, Font f, Color c) {
    label(x-measure(s,f)/2,y,s,f,c);
}
inline void card(Rect r) { box(r,12,tile,255,edge,255); }
// Register clickable controls only while painting the focused window.
inline Rect controls[48];
inline int control_count;
inline bool tracking;
inline bool hovered(Rect r) {
    if (tracking && control_count<48) controls[control_count++]=r;
    return tracking && r.hit(mx,my);
}
inline bool button(Rect r, const char* name, bool click, Color fill=0, Color color=ink) {
    bool over = hovered(r);
    box(r,9,fill ? fill : well);
    if (over && !fill) box(r,9,ink,20);
    if (over && fill) box(r,9,0,24);
    center(r.x+r.w/2,r.y+r.h/2+5,name,small,fill ? snow : color);
    return click && r.hit(mx,my);
}

inline Color highlight() {
    if (!night) return accent;
    // Bring the selected accent into the readable range on dark surfaces.
    return ((accent>>1)&0x7f7f7f)+0x808080;
}
Rect widget_area();
Rect timeline_area();
Rect checkpoint_button();
void paint_cards(int hover);
App widget_target();
void paint_widgets(App over);
String local_time(bool seconds);
Rect quick_area();
int quick_target();
void paint_quick(int over);
void quick_action(int item);
void submit(const char* command);
void launch(App app);
void notify(const char* title, const char* body, App app);
void utility(App app, Rect r, bool click);
void utility_key(App app, unsigned key);
bool sketch_move(Rect r, bool start);
void service_notes();
void system_app(App app, Rect r, bool click);
void terminal_input(unsigned key);
void read_output();
void poll_workspace(App focused);
void invalidate(App app);
bool paint_console_rows(App app,Rect r);
bool remote_console(App app);
bool workspace_key(App app,unsigned key);
void workspace_app(App app, Rect r, bool click);
bool shell_tabs(Rect r, bool click);
void native_shell();
void select_bash();
void refresh_workspace(App app);
bool workspace_attached();
}
