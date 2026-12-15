#include "surface.hpp"
#include "gfx.hpp"
#include "session.hpp"
#include "text.hpp"

namespace {
using namespace gfx;
using namespace abi;
using text::String;
Metrics stats;
Rect terminal, hud, timeline;
Surface* canvas;
bool app_view, floating, dragging;
int drag_x, drag_y, float_x, float_y;
Rect tab(int i) { return {width/2-125+i*126,21,122,34}; }
Line lines[32];
unsigned written, chars;
Text command{}, history{};
bool show_hud = true, palette, blink, full = true, changed;
bool moved, redraw_hud, redraw_time, redraw_clock, cursor_blink;
int selected;
Word banner_until;
int banner_offset = -90;
float banner_position = -90.f, banner_speed;
unsigned flow_frames;
constexpr const char* commands[] = {"status","ps","memory","run","snapshot","increment","rewind","help"};
bool match(const char* pattern, const char* name) {
    while (*name && *pattern) if (*name++ == *pattern) ++pattern;
    return !*pattern;
}
const char* suggestion(int choice) {
    for (auto* name : commands)
        if (match(command.data, name) && choice-- == 0) return name;
    return nullptr;
}
int mouse_x, mouse_y;
unsigned last_buttons;
uint8_t loads[8][64];
unsigned samples;
uint64_t last_message;
unsigned revision, snapshot, rewinds;
constexpr unsigned pad = 24;

void workspace(bool app) {
    if (app_view != app) transition(terminal, app ? 1 : -1);
    app_view = app;
    palette = false;
    command = {};
    chars = 0;
    full = true;
    sys::print(app ? "[workspace] runtime\n" : "[workspace] terminal\n");
}

void layout() {
    int margin = width >= 1200 ? 60 : 30;
    int top = height >= 740 ? 130 : 96;
    int split = show_hud && !floating ? min(390, width / 3) + 16 : 0;
    int area = height - top - 72;
    terminal = {margin,top,width - margin*2 - split,area-168};
    timeline = {margin,terminal.bottom()+16,terminal.w,152};
    hud = floating ? Rect{float_x,float_y,min(390,width/3),area} :
                     Rect{terminal.right()+16,top,split-16,area};
}

String time_string(Word ticks) {
    auto seconds = ticks / 100;
    return String{}.num(seconds/3600,2).add(':').num(seconds/60%60,2).add(':').num(seconds%60,2);
}

void chrome() {
    int x = terminal.x, y = 43;
    pulse(x, y-4, 36);
    label(x+47, y+3, "AetherOS", header, white);
    flat({x+166,y-19,1,28}, white, 44);
    if (width > 1100) label(x+185, y+1, app_view ? "Workspace 02" : "Workspace 01", body, muted);
    for (int i = 0; i < 2; ++i) {
        auto slot = tab(i);
        bool active = i == int(app_view);
        box(slot,10,active ? cyan : white,active ? 24 : 8,active ? cyan : white,active ? 83 : 40);
        auto name = i ? "02  Runtime" : "01  Shell";
        label(slot.x+(slot.w-measure(name,small))/2,slot.y+22,name,small,active ? cyan : muted);
    }
    int end = width - x;
    dot(end - 218,y-5,8,green,22);
    dot(end - 218,y-5,3,green);
    label(end - 204, y, "System online", small, white);
    flat({end-95,y-17,1,24}, white, 47);
    right(end, y, time_string(stats.uptime).data, mono, white);
    flat({x,y+26,width-2*x,1}, white, 40);

    int foot = height - 30;
    auto key = [&](int px, const char* name, const char* action) {
        int w = measure(name, mono_s)+17;
        box({px,foot-16,w,23},6,0x1a2438,225,white,38);
        label(px+8,foot,name,mono_s,white);
        label(px+w+9,foot,action,small,muted);
    };
    key(x, "F12", show_hud ? "Hide HUD" : "Show HUD");
    key(x+146, "Super + Space", "Commands");
    key(x+392, "Tab", "Workspace");
    right(end,foot,"x86_64   /   UEFI   /   RING 3",mono_s,subtle);
}

void draw_terminal() {
    auto r = terminal;
    if (app_view) {
        label(r.x+24,r.y+38,"Runtime surface",title,white);
        right(r.right()-24,r.y+38,"SHARED MEMORY",mono_s,violet);
        flat({r.x+1,r.y+58,r.w-2,1},white,27);
        int h = min((r.w-48)/2,r.h-120);
        Rect view{r.x+(r.w-h*2)/2,r.y+70,h*2,h};
        image(*canvas,view);
        label(r.x+24,r.bottom()-20,"Julia orbit",body,white);
        right(r.right()-24,r.bottom()-20,String{}.add("State ").num(revision).data,mono,cyan);
        return;
    }

    int x = r.x+pad, y = r.y;
    box({x,y+18,32,32},9,cyan,22,cyan,44);
    label(x+7,y+40,">_",mono,cyan);
    label(x+45,y+40,"AetherShell",title,white);
    int end = r.right()-pad;
    right(end,y+39,"CAPABILITY SESSION",mono_s,muted);
    flat({r.x+1,y+67,r.w-2,1},white,27);
    y += 102;
    int rows = (r.bottom() - 72 - y)/24 + 1;
    unsigned n = min(rows, written);
    for (unsigned i = 0; i < n; ++i) {
        auto& message = lines[(written-n+i)%32];
        label(x,y,message.data,mono, message.color,r.w-2*pad);
        y += 24;
    }
    y = r.bottom()-64;
    box({x-5,y,r.w-2*int(pad)+10,44},10,0x050b15,191,cyan,68);
    label(x+9,y+28,">",mono_l,cyan);
    int cap = (r.w-2*int(pad)-60)/9;
    auto* tail = command.data + max(0,int(chars)-cap);
    label(x+30,y+28,tail,mono,white);
    if (blink) flat({x+31+measure(tail,mono),y+13,2,19},cyan);
    if (!chars) label(x+40,y+28,"Enter a command",mono,subtle);
}

void button(Rect r, const char* name, bool active, Color color) {
    bool hover = r.hit(mouse_x,mouse_y);
    box(r,8,color,active ? (hover ? 70 : 25) : 8,color,active ? 93 : 23);
    label(r.x + (r.w-measure(name,small))/2,r.y+21,name,small,active ? color : subtle);
}
Rect action_box(int i) {
    return {timeline.right()-int(pad)-((3-i)*102-8), timeline.y+20,94,32};
}

void draw_timeline() {
    auto r = timeline;

    int x = r.x+pad, y = r.y;
    label(x,y+40,"Time travel",title,white);
    button(action_box(0), "Snapshot",true,violet);
    button(action_box(1), "Increment",true,cyan);
    button(action_box(2), "Rewind",snapshot,violet);
    int end = r.right()-pad;
    flat({x,y+85,end-x,2},0x344363);
    int position = x + (end-x)*snapshot/5;
    for (int i = 1; i < 40; ++i) {
        auto dx = x + (end-x)*i/40;
        flat({dx,y+78,1,i%5 ? 4 : 8},muted,94);
    }
    flat({x,y+85,position-x,2},violet);
    for (unsigned i = 0; i < snapshot; ++i) {
        int px = x + (end-x)*(i+1)/5;
        dot(px,y+86,11,violet,48);
        dot(px,y+86,5,violet);
        auto when = __atomic_load_n(sys::bus().snapshot_time+i, __ATOMIC_ACQUIRE);
        label(px-24,y+112,time_string(when).data+3,mono_s,violet);
    }
    dot(x,y+86,4,muted);
    dot(end,y+86,10,cyan,30);
    dot(end,y+86,4,cyan);
    label(x,y+132,String{}.add("Counter  ").num(revision).data,body,white);
    right(end,y+132,snapshot ? "Saved" : rewinds ? "State restored" :
          "No checkpoints",small,snapshot ? violet : muted);
}

void draw_hud() {
    if (!show_hud) return;
    auto r = hud;

    int x = r.x+pad, y = r.y, end = r.right()-pad, w = end-x;
    pulse(x,y+34,25);
    label(x+36,y+40,"Kernel telemetry",title,white);
    dot(end-42,y+34,3,green);
    right(end,y+39,"LIVE",tiny,green);
    flat({r.x+1,y+67,r.w-2,1},white,27);
    int delta = (r.h-76)/3;
    y += 103;
    label(x,y,"CPU usage",body,white);
    right(end,y,String{}.num(stats.cores).add(" cores").data,mono_s,muted);
    int cores = min(4, stats.cores);
    int gap = min(44, (delta-35)/max(cores,1));
    for (int i=0; i<cores; ++i) {
        int base = y+17+(i+1)*gap-11;
        Color color = i % 2 ? violet : cyan;
        label(x,base,String{}.add("C").num(i).data,mono_s,muted);
        right(end,base,String{}.num(loads[i][(samples+63)%64]).add('%').data,mono_s,color);
        int last_x = x+33, last_y = base;
        for (int j=0; j<64; ++j) {
            int gx = x+33+j*(w-85)/63;
            int gy = base - loads[i][(samples+j)%64] * (gap-6) / 100;
            if (j) {
                line(last_x,last_y+1,gx,gy+1,color,72);
                line(last_x,last_y,gx,gy,color);
            }
            last_x = gx;
            last_y = gy;
        }
    }
    y += delta;
    flat({x,y-28,w,1},white,31);
    label(x,y,"Physical memory",body,white);
    unsigned used = (stats.total-stats.free)/256;
    right(end,y,String{}.num(used).add(" MiB").data,mono_s,cyan);
    int grid = min(15,(delta-53)/4);
    for (int i=0; i<128; ++i) {
        int col = i%32;
        auto data = stats.occupancy[i];
        int px = x+col*w/32;
        int color = data & 128 ? violet : data ? cyan : 0x344560;
        int opacity = data ? min(255,85+(data & 127)*3) : 140;
        flat({px,y+16+(i/32)*grid,x+(col+1)*w/32-px-2,grid-3},color,opacity);
    }
    if (delta >= 147) {
        int info = y+16+grid*4+16;
        label(x,info,String{}.num(stats.free/256).add(" MiB free").data,small,muted);
        right(end,info,String{}.num(stats.faults).add(" COW faults").data,mono_s,violet);
    }
    y += delta;
    flat({x,y-28,w,1},white,31);
    label(x,y,"IPC flow",body,white);
    right(end,y,String{}.num(stats.messages).add(" msgs").data,mono_s,muted);
    int base = y+min(52,delta-63);
    int span = (w-50)/2;
    flat({x+25,base,w-50,1},violet,114);
    if (flow_frames) {
        int offset = span * (30 - int(flow_frames)) / 30;
        dot(x+25+offset,base,6,cyan,40);
        dot(x+25+offset,base,3,cyan);
        dot(x+25+span+offset,base,6,violet,40);
        dot(x+25+span+offset,base,3,violet);
    }
    constexpr const char* names[] = {"WASM","VFS","Disk"};
    for (int i = 0; i < 3; ++i) {
        int px = x+25+span*i;
        Color c = i ? cyan : violet;
        dot(px,base,13,0x0d192e);
        dot(px,base,12,c,55);
        dot(px,base,5,c);
        label(px-measure(names[i],mono_s)/2,base+33,names[i],mono_s,muted);
    }
    last_message = stats.messages;
}

void draw_palette() {
    int x = width/2-230, y = height/2-154;
    flat({0,0,width,height},0x020612,142);
    panel({x,y,460,308},true);
    label(x+24,y+36,"Command palette",title,white);
    label(x+24,y+72,command.data,mono_l,cyan,405);
    flat({x+22,y+88,416,1},white,47);
    for (int i = 0; i < 5; ++i) {
        auto* name = suggestion(i);
        if (!name) {
            if (!i) label(x+24,y+120,"Enter to send as an intent",body,violet);
            break;
        }
        if (i == selected) box({x+14,y+99+i*32,432,31},7,cyan,31);
        label(x+26,y+120+i*32,name,body,i == selected ? cyan : white);
    }
    label(x+24,y+285,"Up / Down to choose     Enter to run     Esc to dismiss",small,muted);
}

void notification() {
    int x = width/2 - 195;
    int y = 72;
    x += (banner_offset-4)/2;
    box({x,y,390,56},13,0x241626,253,red,174);
    dot(x+21,y+26,5,red);
    auto role = Role(stats.restart_role);
    label(x+38,y+22,role == Role::disk ? "Disk driver recovered" :
                    role == Role::serial ? "Serial driver recovered" :
                    role == Role::input ? "Input driver recovered" : "Runtime restarted",body,white);
    label(x+38,y+42,String{}.add(stats.fault_vector == 14 ? "Page fault at 0x" : "Fault at 0x")
          .hex(stats.fault_address).add("   /   restart ").num(stats.restart_us).add(" us").data,
          mono_s,muted,336);
}
void draw(bool repaint = false) {
    if (full) {
        restore({0,0,width,height});
        panel(terminal,true);
        panel(timeline,false);
        if (show_hud && !floating) panel(hud,false);
        cache_panels();
    }
    if (full || palette || repaint || floating) {
        if (!full) restore_panel({0,0,width,height});
        chrome();
        draw_terminal();
        draw_timeline();
        if (floating && show_hud) panel(hud,false);
        draw_hud();
        if (palette) draw_palette();
        if (banner_offset > -56) notification();
        damage({0,0,width,height});
    } else {
        if (changed) {
            restore_panel(terminal);
            draw_terminal();
            damage(terminal);
        } else if (cursor_blink) {
            int cap = (terminal.w-2*int(pad)-60)/9;
            auto* tail = command.data + max(0,int(chars)-cap);
            Rect bar{terminal.x+int(pad)+31+measure(tail,mono),terminal.bottom()-51,2,19};
            if (blink) flat(bar,cyan);
            else {
                restore_panel(bar);
                flat(bar,0x050b15,191);
            }
            damage(bar);
        }
        if (redraw_time) {
            restore_panel(timeline);
            draw_timeline();
            damage(timeline);
        }
        if (show_hud && redraw_hud) {
            restore_panel(hud);
            draw_hud();
            damage(hud);
        }
        if (redraw_clock) {
            Rect clock{width-terminal.x-87,22,87,32};
            restore(clock);
            right(width-terminal.x,43,time_string(stats.uptime).data,mono,white);
            damage(clock);
            Rect banner{width/2-246,70,492,58};
            restore(banner);

            if (banner_offset > -56) notification();
            damage(banner);
        }
    }
    if (moved) cursor(mouse_x, mouse_y);
    moved = changed = full = redraw_clock = redraw_hud = redraw_time = cursor_blink = false;
}

void submit(const char* line) {
    if (text::equal(line,"clear")) written = 0;
    else {
        Text item{};
        for (int i = 0; line[i] && i < 127; ++i) item.data[i] = line[i];
        sys::bus().commands.push(item);
    }
    changed = true;
}
void handle(Input event) {
    unsigned key = event.key;
    if (!key) {
        moved = true;
        bool hovered = timeline.hit(mouse_x,mouse_y);
        mouse_x = clamp(mouse_x + event.dx,0,width-1);
        mouse_y = clamp(mouse_y + event.dy,0,height-1);
        if (hovered || timeline.hit(mouse_x,mouse_y)) redraw_time = true;
        bool pressed = (event.buttons & 1) && !(last_buttons & 1);
        if (!palette && show_hud && pressed && hud.hit(mouse_x,mouse_y) && mouse_y < hud.y+64) {
            drag_x = mouse_x-hud.x;
            drag_y = mouse_y-hud.y;
            dragging = true;
        }
        if (dragging) {
            float_x = clamp(mouse_x-drag_x,8,width-hud.w-8);
            float_y = clamp(mouse_y-drag_y,75,height-hud.h-8);
            dragging = event.buttons & 1;
            floating = dragging || float_x < width-hud.w-100;
            layout();
            full = true;
        } else if (pressed && !palette && (!show_hud || !hud.hit(mouse_x,mouse_y))) {
            if (tab(0).hit(mouse_x,mouse_y)) workspace(false);
            if (tab(1).hit(mouse_x,mouse_y)) workspace(true);
            for (unsigned i = 0; i < snapshot; ++i) {
                int px = timeline.x + pad + (timeline.w - 2*pad)*(i+1)/5;
                if (Rect{px-20,timeline.y+67,40,48}.hit(mouse_x,mouse_y))
                    submit(String{}.add("rewind ").num(i+1).data);
            }
            if (action_box(0).hit(mouse_x,mouse_y)) submit("snapshot");
            if (action_box(1).hit(mouse_x,mouse_y)) submit("increment");
            if (action_box(2).hit(mouse_x,mouse_y) && snapshot) submit("rewind");
        }
        last_buttons = event.buttons;
        return;
    }
    changed = true;
    if (key == '\t') { workspace(!app_view); return; }
    if (app_view && !palette && key < 256 && key != 27) workspace(false);
    if (key == hud_key) { floating = false; show_hud = !show_hud; full = true; layout(); }
    else if (key == launcher_key || key == 27) {
        palette = key == launcher_key && !palette;
        selected = 0;
        full = true;
        command = {};
        chars = 0;
    } else if (key == '\n') {
        if (palette) {
            auto* name = suggestion(selected);
            if (name) submit(name);
            else if (chars) submit(String{}.add("intent ").add(command.data).data);
        } else submit(command.data);
        history = command;
        command = {};
        chars = 0;
        if (palette) { palette = false; full = true; }
    } else if (palette && key == up_key) selected = max(0,selected-1);
    else if (palette && key == down_key) {
        if (selected < 4 && suggestion(selected+1)) ++selected;
    } else if (key == up_key) {
        command = history;
        chars = text::length(command.data);
    } else if (key == 8 || key == 127) {
        if (chars) command.data[--chars] = 0;
    } else if (key >= 32 && key < 127 && chars < 120) {
        command.data[chars++] = key;
        selected = 0;
    }
}

void refresh() {
    Metrics next{};
    if (!sys::metrics(next)) return;
    for (unsigned i = 0; i < next.cores; ++i) {
        auto ticks = next.ticks[i] - stats.ticks[i];
        auto active = next.busy[i] - stats.busy[i];
        loads[i][samples%64] = ticks ? min(100, active*100/ticks) : 0;
    }
    ++samples;
    redraw_clock = next.uptime/100 != stats.uptime/100;
    redraw_hud = true;
    auto previous = revision, depth = snapshot, restores = rewinds;
    if (next.restarts != stats.restarts && next.restarts) banner_until = sys::now()+300;
    if (next.messages != last_message && last_message) flow_frames = 30;
    stats = next;
    revision = __atomic_load_n(&sys::bus().revision, __ATOMIC_ACQUIRE);
    snapshot = clamp(__atomic_load_n(&sys::bus().checkpoint_id, __ATOMIC_ACQUIRE), 0, 4);
    rewinds = __atomic_load_n(&sys::bus().rewinds, __ATOMIC_ACQUIRE);
    if (app_view && revision != previous) changed = true;
    redraw_time |= previous != revision || depth != snapshot || restores != rewinds;
}
}

namespace {
Word clock_cycles() {
    uint32_t a, b;
    asm volatile("lfence; rdtsc; lfence" : "=a"(a), "=d"(b) : : "memory");
    return (Word(b)<<32) | a;
}
void profile_frames() {
    // Compare the same moving-cursor workload with and without damage tracking.
    for (int pass = 0; pass < 2; ++pass) {
        Word timings[120];
        for (int i = 0; i < 120; ++i) {
            auto start = clock_cycles();
            cursor(width/2 + i, height-46);
            if (pass == 0) draw(true);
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
    cursor(mouse_x,mouse_y);
    full = true;
}
}

void desktop_server() {
    canvas = sys::map_surface(false);
    if (!canvas || !sys::connect() || !init()) {
        sys::print("[desktop] framebuffer unavailable\n");
        sys::exit();
    }
    layout();
    mouse_x = width/2;
    mouse_y = height-50;
    refresh();
    flat({0,0,width,height},0x07090f);
    pulse(width/2-48,height/2-70,96);
    right(width/2+measure("AetherOS",hero)/2,height/2+14,"AetherOS",hero,white);
    auto boot = String{}.num(stats.cores).add(" CPUs online   /   ").num(stats.total/256)
                        .add(" MiB managed   /   Ring 3");
    label((width-measure(boot.data,mono))/2,height/2+62,boot.data,mono,muted);
    damage({0,0,width,height});
    present();
    transition({0,0,width,height},0);
    backdrop();
    refresh();
    draw();
    present();
    sys::print("[desktop] ready\n");
    Word last = 0;
    for (;;) {
        Input event;
        while (sys::bus().events.pop(event)) handle(event);
        Line item;
        while (sys::bus().output.pop(item)) {
            item.data[sizeof(item.data)-1] = 0;
            lines[written++%32] = item;
            changed = true;
        }
        auto now = sys::now();
        if (__atomic_exchange_n(&sys::bus().benchmark, 0, __ATOMIC_ACQ_REL)) profile_frames();
        float target = now < banner_until ? 4.f : -90.f;
        if (target != banner_position) {
            // Exact critical-damping update at the 60 Hz presentation cadence.
            float distance = banner_position-target;
            float impulse = banner_speed + 18.f*distance;
            banner_position = target + (distance + impulse/60.f)*0.74081822f;
            banner_speed = (banner_speed - 18.f*impulse/60.f)*0.74081822f;
            if (__builtin_fabsf(banner_position-target) < .1f) {
                banner_speed = 0;
                banner_position = target;
            }
            banner_offset = int(banner_position);
            redraw_clock = true;
        }
        if (flow_frames) { --flow_frames; redraw_hud = true; }
        if (!app_view && blink != bool((now/50)%2)) { blink = !blink; cursor_blink = true; }
        if (full || changed || moved || cursor_blink || redraw_hud || redraw_clock || now-last >= 25) {
            if (now-last >= 25) { refresh(); last = now; }
            draw();
            present();
        }
        sys::call(Call::wait_frame,display);
    }
}
