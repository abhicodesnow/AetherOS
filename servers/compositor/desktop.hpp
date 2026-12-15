#pragma once
#include "gfx.hpp"
#include "session.hpp"
#include "text.hpp"

namespace desk {
using namespace gfx;
using namespace abi;
using text::String;
constexpr Color ink = 0x192640, dim = 0x596883, paper = 0xf6f8fc, snow = 0xffffff,
                edge = 0xdce3ee, dark = 0x161c31, coral = 0xd84659, jade = 0x04796b;

enum App { Notes, Calculator, Sketch, Clock, Calendar, Settings,
           Terminal, Kernel, Processes, IPC, Travel, Drivers, Apps, Brand };
struct Entry { const char* name; int w, h; };
inline constexpr Entry catalog[] = {
    {"Notes",570,462}, {"Calculator",336,466}, {"Sketch",680,484},
    {"Clock",428,332}, {"Calendar",420,434}, {"Settings",526,440},
    {"Terminal",710,432}, {"Kernel",600,462}, {"Processes",568,436},
    {"IPC Flow",532,370}, {"Time Travel",646,478}, {"Drivers",550,410}
};
static_assert(sizeof(catalog)/sizeof(Entry) == Apps);

extern int mx, my, wallpaper;
extern bool shortcuts, dirty, recache;
extern Color accent;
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
inline void card(Rect r) { box(r,12,snow,255,edge,255); }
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
    box(r,9,fill ? fill : (over ? 0xdce5f6 : 0xe8edf6));
    if (over && fill) box(r,9,0,24);
    center(r.x+r.w/2,r.y+r.h/2+5,name,small,fill ? snow : color);
    return click && r.hit(mx,my);
}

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
}
