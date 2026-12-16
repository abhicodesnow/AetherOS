#include "desktop.hpp"

namespace desk {
namespace {
Line lines[64];
unsigned written, chars;
Text command{}, history{};
constexpr const char* services[]={"Client","Server","Worker","Isolation test","NX","Read only",
    "VirtIO Block","File system","WebAssembly","VirtIO Serial","Keyboard & mouse","AetherShell","Compositor"};
constexpr const char* states[]={"Empty","Ready","Running","Sending","Receiving","Stopped","Sleeping"};
bool exists(Role role) {
    for (unsigned i=0;i<stats.tasks;++i)
        if (stats.process[i].role==unsigned(role) && stats.process[i].state!=5) return true;
    return false;
}
void terminal(Rect r) {
    auto x=r.x+22,end=r.right()-22;
    if (!workspace_attached()) label(x,r.y+32,"AetherShell",title,snow);
    right(end,r.y+32,"Type help for commands",small,muted);
    flat({x,r.y+49,end-x,1},snow,32);
    int n=min((r.h-118)/22,written);
    for (int i=0;i<n;++i) {
        auto& l=lines[(written-n+i)%64];
        label(x,r.y+78+i*22,l.data,mono,l.color,r.w-44);
    }
    int y=r.bottom()-37;
    box({x-5,y-25,end-x+10,43},10,0x0c1326,255,0x384562,255);
    label(x+8,y+2,">",mono_l,green);
    auto tail=command.data+max(0,int(chars)-(r.w-110)/9);
    label(x+29,y+2,tail,mono,snow);
    flat({x+30+measure(tail,mono),y-12,2,18},green);
}
void monitor(Rect r,bool click) {
    int x=r.x+18,y=r.y+18,w=r.w-36;
    bool expanded=r.h>=514;
    int graph_h=r.h-(expanded?350:245);
    card({x,y,w,graph_h});
    label(x+18,y+31,"Processor",title,ink);
    right(x+w-18,y+31,String{}.num(stats.cores).add(" cores").data,body,dim);
    int columns=stats.cores>4?2:1;
    int step=(graph_h-56)/min(stats.cores,4);
    for (unsigned i=0;i<stats.cores;++i) {
        int left=x+17+i/4*(w-30)/columns,end=left+(w-30)/columns-8;
        int base=y+42+step*(i%4+1)-2;
        Color color=i%2?(night?0xcf9af7:0x9a48c7):highlight();
        label(left,base,String{}.add("C").num(i).data,mono_s,dim);
        right(end,base,String{}.num(loads[i][(samples+63)%64]).add('%').data,mono_s,color);
        int px=left+34,py=base;
        for (int j=0;j<64;++j) {
            int gx=left+34+j*(end-left-85)/63;
            int gy=base-loads[i][(samples+j)%64]*(step-7)/100;
            if (j) { line(px,py+1,gx,gy+1,color,110); line(px,py,gx,gy,color); }
            px=gx;py=gy;
        }
    }
    y+=graph_h+12;
    card({x,y,w,130});
    label(x+18,y+30,"Physical memory",title,ink);
    right(x+w-18,y+30,String{}.num(stats.free/256).add(" MiB free of ").num(stats.total/256).data,small,dim);
    for (int i=0;i<128;++i) {
        auto state=stats.occupancy[i];
        int col=i%32;
        int left=x+18+col*(w-34)/32;
        box({left,y+45+13*(i/32),x+18+(col+1)*(w-34)/32-left-3,10},2,
            state&128?0x9458dc:state?accent:well);
    }
    dot(x+23,y+110,4,accent); label(x+33,y+115,"Occupied",small,dim);
    dot(x+128,y+110,4,0x9458dc); label(x+138,y+115,"Shared",small,dim);
    right(x+w-18,y+115,String{}.num(stats.faults).add(" COW faults").data,small,dim);
    if (expanded) {
        y+=142;
        const char* metrics[]={"Services","IPC messages","Restarts"};
        Word counts[]={stats.tasks,stats.messages,stats.restarts};
        int step=(w+10)/3;
        for (int i=0;i<3;++i) {
            int left=x+i*step;
            card({left,y,step-10,92});
            label(left+18,y+29,metrics[i],small,dim);
            label(left+18,y+68,String{}.num(counts[i]).data,large,i==1?highlight():ink);
        }
    }
    int bottom=r.bottom()-42;
    label(x,bottom+5,String{}.add("Uptime   ").add(time_string(stats.uptime/100).data).data,small,dim);
    if (button({x+w-229,bottom-18,108,36},"Processes",click)) launch(Processes);
    if (button({x+w-111,bottom-18,111,36},"IPC Flow",click,accent)) launch(IPC);
}
void processes(Rect r,bool click) {
    static int core=-1;
    int x=r.x+23,y=r.y+39;
    label(x,y,String{}.num(stats.tasks).add(" system services").data,header,ink);
    if (button({r.right()-145,r.y+15,122,35},core<0?"All cores":String{}.add("Core ").num(core).data,click))
        core=core+1==int(stats.cores)?-1:core+1;
    y+=45;
    auto headings=[&](int baseline,const char* id,const char* name,const char* cpu,const char* state,Font font,Color color){
        label(x,baseline,id,font,color);
        label(x+64,baseline,name,font,color);
        label(x+r.w/2+15,baseline,cpu,font,color);
        label(r.right()-138,baseline,state,font,color);
    };
    headings(y,"PID","SERVICE","CORE","STATE",tiny,dim);
    for (unsigned i=0;i<stats.tasks;++i) {
        auto& p=stats.process[i];
        if (core>=0 && unsigned(core)!=p.core) continue;
        y+=39;
        flat({x,y-25,r.w-46,1},edge);
        headings(y,String{}.num(i+1,2).data,services[p.role],String{}.num(p.core).data,states[p.state],body,ink);
        dot(r.right()-151,y-5,4,p.state==5?coral:p.state==2?jade:0x8e9db9);
    }
}
void ipc(Rect r,bool click) {
    int x=r.x+24,y=r.y+36,w=r.w-48;
    label(x,y,"Message traffic",header,ink);
    right(x+w,y,String{}.num(stats.messages).add(" messages").data,body,highlight());
    card({x,y+23,w,143});
    int step=(w-136)/2;
    for (int j=0;j<2;++j) {
        int start=x+68+j*step;
        flat({start,y+83,step,3},edge);
        if (now-traffic<100) dot(start+int(now-traffic)*step/100,y+84,6,accent);
    }
    const char* names[]={"Runtime","File system",exists(Role::disk)?"Disk":"RAM"};
    for (int i=0;i<3;++i) {
        int cx=x+68+i*step;
        icon(i==0?Travel:i==1?Processes:Drivers,cx-27,y+56,54);
        center(cx,y+136,names[i],body,ink);
    }
    label(x,y+200,"Synchronous endpoints",body,ink);
    label(x,y+226,"Counts successful disk and file system transfers.",small,dim);
    if (button({x,y+244,150,36},"Reload demo",click,accent)) submit("run");
}
void travel(Rect r,bool click) {
    int x=r.x+22,w=r.w-44,y=r.y+34;
    label(x,y,"WebAssembly demo",header,ink);
    right(x+w,y,String{}.add("Counter   ").num(revision).data,body,highlight());
    int h=min((r.h-203),w/2);
    box({x,y+16,w,h+10},12,0x080e20);
    image(*canvas,{r.x+r.w/2-h,y+21,2*h,h});
    y+=h+53;
    label(x,y+7,"Checkpoints",body,ink);
    if (!snapshots) label(x+124,y+7,"No saved states yet",small,dim);
    const char* hint=snapshots ? "Select a checkpoint to restore it and discard newer history."
                               : "Try Snapshot, then Increment and Rewind. Only the demo rolls back.";
    for (unsigned i=0;i<snapshots;++i) {
        Word stamp=__atomic_load_n(sys::bus().snapshot_time+i,__ATOMIC_ACQUIRE);
        Rect b{x+118+int(i)*112,y-14,104,33};
        auto time=time_string(stamp/100);
        auto name=String{}.num(i+1).add("   ").add(time.data+(stamp<360000?3:0));
        if (button(b,name.data,click)) submit(String{}.add("rewind ").num(i+1).data);
        if (tracking && b.hit(mx,my)) hint="Restore this checkpoint. It and all newer checkpoints will be removed.";
    }
    int step=w/4;
    constexpr const char* names[]={"Snapshot","Increment","Rewind","Test crash"};
    constexpr const char* cmds[]={"snapshot","increment","rewind","crash"};
    const char* tips[]={
        snapshots==4?"Save the current state and replace the oldest checkpoint."
                    :"Save the demo's current state, including its counter.",
        "Increase the counter to change the image.",
        "Restore the latest checkpoint and remove it from the history.",
        "Crash the demo and recover it from the latest checkpoint."
    };
    for (int i=0;i<4;++i) {
        Rect b{x+i*step,r.bottom()-66,step-8,41};
        if (i>=2 && !snapshots) {
            box(b,9,well,130);
            center(b.x+b.w/2,b.y+b.h/2+5,names[i],small,dim);
            continue;
        }
        if (button(b,names[i],click,i==0?accent:0,i==3?coral:ink)) submit(cmds[i]);
        if (tracking && b.hit(mx,my)) hint=tips[i];
    }
    label(x,r.bottom()-81,hint,small,dim,w);
}
void drivers(Rect r,bool click) {
    static int confirm=-1;
    constexpr Role roles[]={Role::disk,Role::serial,Role::input,Role::wasm};
    constexpr const char* cmds[]={"fault disk","fault serial","fault input","fault wasm"};
    int x=r.x+23,w=r.w-46,y=r.y+39;
    label(x,y,"Service recovery",header,ink);
    right(x+w,y,String{}.num(stats.restarts).add(" restarts").data,body,dim);
    label(x,y+29,"Test an isolated fault and watch the supervisor recover.",small,dim);
    for (int i=0;i<4;++i) {
        int top=y+51+i*55;
        bool online=exists(roles[i]);
        flat({x,top,w,1},edge);
        dot(x+7,top+27,5,online?jade:dim);
        label(x+25,top+33,services[unsigned(roles[i])],body,ink);
        label(x+w/2-22,top+33,online?"Online":"Unavailable",small,online?jade:dim);
        if (online && button({x+w-120,top+10,120,34},confirm==i?"Confirm fault":"Test fault",click,confirm==i?coral:0)) {
            if (confirm==i) { submit(cmds[i]); confirm=-1; }
            else confirm=i;
        }
    }
    if (confirm>=0) {
        if (button({x,r.bottom()-46,118,32},"Cancel",click)) confirm=-1;
    } else label(x,r.bottom()-22,stats.restarts?
        String{}.add("Last reload   ").num(stats.restart_us).add(" us").data:"No restarts this session",small,dim);
}
}
void submit(const char* line) {
    if (text::equal(line,"clear")) written=0;
    else {
        Text item{};
        for (int i=0;line[i] && i<127;++i) item.data[i]=line[i];
        if (!sys::bus().commands.push(item)) notify("Terminal","Command queue is full",Terminal);
    }
    dirty=true;
}
void terminal_input(unsigned key) {
    if (key=='\n') {
        submit(command.data);
        history=command;
        command={};
        chars=0;
    } else if (key==up_key) {
        command=history;
        chars=text::length(command.data);
    } else if (key==8 || key==127) {
        if (chars) command.data[--chars]=0;
    } else if (key>=32 && key<127 && chars<120) command.data[chars++]=key;
}
void read_output() {
    Line line;
    while (sys::bus().output.pop(line)) {
        line.data[sizeof(line.data)-1]=0;
        lines[written++%64]=line;
        invalidate(Terminal);
    }
}
void system_app(App app,Rect r,bool click) {
    switch(app) {
        case Terminal: if (!shell_tabs(r,click)) terminal(r); break;
        case Files: case Browser: workspace_app(app,r,click); break;
        case Kernel: monitor(r,click); break;
        case Processes: processes(r,click); break;
        case IPC: ipc(r,click); break;
        case Travel: travel(r,click); break;
        case Drivers: drivers(r,click); break;
        default: break;
    }
}
}
