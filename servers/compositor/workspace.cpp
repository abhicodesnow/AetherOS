#include "desktop.hpp"
#include <aether/workspace.hpp>

namespace desk {
namespace {
using Request=text::Buffer<512>;
constexpr int web_w=864, web_h=460;
constexpr unsigned max_frame=web_w*web_h*4+8192;
[[gnu::section(".pixels")]] workspace::Decoder<max_frame> decoder;
[[gnu::section(".pixels")]] WorkspacePacket packet;
[[gnu::section(".pixels")]] Color page[2][web_w*web_h];
bool attached, online, bash, shell_chosen, editing;
constinit String status{};
Word next_ping;
unsigned attempts;

bool send(const char* str) {
    WorkspaceCommand item{};
    for (int j=0; j<511 && str[j]; ++j) item.text[j]=str[j];
    return sys::bus().requests.push(item);
}
struct Console {
    struct Cell { uint8_t ch, style; } cells[48][160];
    int cols,rows,cx,cy,sent_w,sent_h;
    bool hidden;
    Word changed;
    void update(const uint8_t* data,unsigned n) {
        if (n<5 || data[0]>160 || !data[0] || !data[1] || data[1]>48) return;
        unsigned stride=data[0]*2+1;
        if ((n-5)%stride) return;
        if (cy<48) changed|=Word(1)<<cy;
        cols=data[0]; rows=data[1]; cx=data[2]; cy=data[3]; hidden=data[4];
        if (cy<48) changed|=Word(1)<<cy;
        for (unsigned i=5;i<n;i+=stride) if (data[i]<rows) {
            changed|=Word(1)<<data[i];
            __builtin_memcpy(cells[data[i]],data+i+1,stride-1);
        }
    }
    void draw(Rect r,bool editor,bool incremental=false) {
        int w=min(160,(r.w-28)/9),h=min(48,(r.h-10)/19);
        if ((w!=sent_w || h!=sent_h) && send(String{}.add(editor?"N ":"T ").num(w).add(' ').num(h).data)) {
            sent_w=w; sent_h=h;
        }
        if (!incremental) flat(r,dark);
        constexpr Color palette[]={0xeaf1fc,0x1d2840,0xff7188,0x70eab9,0xf9cd7e,0x82b4ff,0xcba4ff,0x64ded5,snow};
        for (int j=0;j<min(rows,h);++j) {
            Rect row{r.x,r.y+4+j*19,r.w,19};
            if (incremental) {
                if (!(changed & (Word(1)<<j))) continue;
                flat(row,dark);
                damage(row);
            }
            for (int i=0;i<min(cols,w);++i) {
                int x=r.x+14+i*9,y=r.y+4+j*19;
                auto cell=cells[j][i];
                int fg=cell.style&15,bg=cell.style>>4;
                if (bg>0 && bg<9) flat({x,y,9,19},palette[bg]);
                if (cell.ch>32 && cell.ch<127) {
                    const char text[]={char(cell.ch),0};
                    label(x,y+15,text,mono,palette[fg<9?fg:0]);
                }
                if (!hidden && cx==i && cy==j) flat({x,y+17,9,2},green);
            }
            // Keep the clean pixels behind dock tips and previews in sync.
            if (incremental) remember_layer(row);
        }
        changed=0;
    }
};
[[gnu::section(".pixels")]] Console terminal, editor;

struct FileView {
    struct Entry { char kind; String size, mode, name; } entries[24];
    Request path, input;
    String clip, error;
    unsigned token,total,offset,free;
    int count,index,rows;
    bool hidden;
    const char* action;
};
constinit FileView files{};
struct Web {
    Request url,input;
    String message;
    bool typing,started,loaded,failed,selected;
    int front;
    Word refresh, active_until;
    void interact() {
        // A continuous stream of key or wheel events must never postpone a
        // pending capture. Take a follow-up frame after Chromium settles.
        if (refresh>now+5) refresh=now+5;
        active_until=now+36;
    }
};
constinit Web web{};

char* field(char*& text,char sep) {
    char* start=text;
    while (*text && *text!=sep) ++text;
    if (*text) *text++=0;
    return start;
}
unsigned number(const char* str) {
    unsigned n=0;
    while (*str>='0' && *str<='9') n=n*10+(*str++-'0');
    return n;
}
void listing(char* data) {
    char* header=field(data,'\n');
    files.token=number(field(header,'\t'));
    files.offset=number(field(header,'\t'));
    files.total=number(field(header,'\t'));
    files.free=number(field(header,'\t'));
    files.path=Request{}.add(field(header,'\t'));
    files.clip=String{}.add(field(header,'\t'));
    files.hidden=*header=='1';
    files.count=0;
    while (*data && files.count<24) {
        char* row=field(data,'\n');
        auto& item=files.entries[files.count++];
        item.kind=*field(row,'\t');
        item.size=String{}.add(field(row,'\t'));
        item.mode=String{}.add(field(row,'\t'));
        item.name=String{}.add(row);
    }
    files.action=nullptr;
    files.index=0;
    files.error={};
}
void receive(char tag,uint8_t* data,unsigned length) {
    auto* str=reinterpret_cast<char*>(data);
    switch (tag) {
        case 'D':
            online=false;
            status=String{}.add(length?str:"Workspace stopped. Restart the desktop.");
            break;
        case 'S':
            if (!attached && !shell_chosen) bash=true;
            attached=true;
            status=String{}.add(str);
            break;
        case 'R':
            if (!attached && !shell_chosen) bash=true;
            if (!online) sys::print("[workspace] ready\n");
            if (!online && web.started) send(Request{}.add("web go ").add(web.url.data).data);
            attached=online=true;
            break;
        case 'T':
            if (!terminal.cols) sys::print("[terminal] PTY connected\n");
            terminal.update(data,length);
            if (bash) invalidate(Terminal);
            return;
        case 'N':
            if (!editing) { dirty=true; sys::print("[files] editor opened\n"); }
            editing=true;
            editor.update(data,length);
            invalidate(Files);
            return;
        case 'Q':
            if (*str=='N') { editing=false; editor={}; sys::print("[files] editor closed\n"); }
            else terminal={};
            break;
        case 'X': files.error=String{}.add(str); break;
        case 'F': listing(str); sys::print("[files] folder refreshed\n"); break;
        case 'L': case 'E':
            web.message=String{}.add(str);
            web.failed=tag=='E';
            break;
        case 'U':
            web.loaded=false;
            web.message=String{}.add("Rendering page");
            web.url=Request{}.add(str);
            break;
        case 'A': web.url=Request{}.add(str); break;
        case 'B':
            if (!workspace::unpack(data,length,reinterpret_cast<uint8_t*>(page[1-web.front]),sizeof(page[0]))) return;
            if (!web.loaded) sys::print("[browser] first frame\n");
            web.front=1-web.front;
            web.loaded=true;
            invalidate(Browser);
            return;
        default: return;
    }
    dirty=true;
}
void waiting(Rect r,bool dark_bg=false) {
    center(r.x+r.w/2,r.y+r.h/2-10,attached?"Starting workspace":"Workspace offline",title,dark_bg?snow:ink);
    center(r.x+r.w/2,r.y+r.h/2+20,attached?status.data:"Launch with make desktop to enable Linux apps.",
           small,dark_bg?muted:dim);
}
void request(const char* action,const char* arg="",int row=-1) {
    files.error={};
    Request q;
    q.add("file ").add(action).add(' ').num(files.token).add(' ').num(row<0?files.index:row).add(' ').add(arg);
    if (!send(q.data)) files.error.add("Workspace is busy. Try again.");
}
void file_action(const char* name) {
    if (text::equal(name,"rename") || text::equal(name,"mkdir") || text::equal(name,"touch") ||
        text::equal(name,"delete") || text::equal(name,"goto")) {
        files.action=name;
        files.input={};
        if (text::equal(name,"rename") && files.count) files.input.add(files.entries[files.index].name.data);
        if (text::equal(name,"goto")) files.input.add(files.path.data);
    } else request(name);
}
void confirm_file() {
    request(files.action,files.input.data);
    files.action=nullptr;
}
void file_manager(Rect r,bool click) {
    if (editing) { editor.draw({r.x+3,r.y+3,r.w-6,r.h-8},true); return; }
    int x=r.x+14,y=r.y+12,w=r.w-28;
    int rows=clamp((r.h-176)/32,1,24);
    if (rows!=files.rows) { files.rows=rows; request("list","",rows); }
    bool interact=click && !files.action;
    if (button({x,y,57,32},"Home",interact)) request("goto","~");
    if (button({x+64,y,46,32},"Up",interact)) request("goto","..");
    Rect path{x+118,y,w-201,32};
    box(path,8,tile,255,edge,255);
    label(path.x+10,y+22,files.path.data,mono_s,ink,path.w-18);
    if (interact && path.hit(mx,my)) file_action("goto");
    if (button({x+w-76,y,76,32},"Refresh",interact)) request("list","",rows);
    y+=44;
    constexpr const char* actions[]={"mkdir","touch","open","rename","copy","cut","paste","delete"};
    constexpr const char* labels[]={"Folder +","File +","Open","Rename","Copy","Cut","Paste","Delete"};
    int step=(w+4)/8;
    for (int i=0;i<8;++i) {
        if (i>1 && i!=6 && !files.count) {
            center(x+i*step+(step-4)/2,y+20,labels[i],small,dim);
            continue;
        }
        if (button({x+i*step,y,step-4,31},labels[i],interact,i==0?accent:0,i==7?coral:ink))
            file_action(actions[i]);
    }
    y+=43;
    label(x+12,y+14,"Name",small,dim);
    label(x+w-259,y+14,"Permissions",small,dim);
    right(x+w-18,y+14,"Bytes",small,dim);
    y+=22;
    card({x,y,w,rows*32+4});
    if (!files.count) center(x+w/2,y+rows*16,"This folder is empty",body,dim);
    for (int i=0;i<min(rows,files.count);++i) {
        auto& entry=files.entries[i];
        Rect row{x+3,y+2+i*32,w-6,32};
        bool over=hovered(row);
        if (files.index==i || over) box(row,7,highlight(),files.index==i?39:16);
        bool directory=entry.kind=='d';
        if (directory) {
            box({x+14,row.y+8,10,7},2,0xed9c38);
            box({x+14,row.y+11,20,13},3,0xf8b74f);
        } else {
            box({x+16,row.y+7,15,19},3,highlight(),195);
            for (int k=0;k<2;++k) flat({x+19,row.y+13+4*k,9,1},snow);
        }
        label(x+44,row.y+22,entry.name.data,body,ink,w-312);
        label(x+w-259,row.y+21,entry.mode.data,mono_s,dim);
        right(x+w-18,row.y+21,directory?"Folder":entry.size.data,mono_s,dim);
        if (interact && row.hit(mx,my)) {
            if (files.index==i) request("open");
            else files.index=i;
        }
    }
    y=r.bottom()-50;
    if (button({x,y,42,30},"<",interact)) request("page","-1");
    if (button({x+47,y,42,30},">",interact)) request("page","1");
    if (button({x+96,y,110,30},files.hidden?"Hide dotfiles":"Show hidden",interact)) request("hidden");
    auto info=String{}.num(files.offset+!!files.count).add(" - ").num(files.offset+files.count)
              .add(" of ").num(files.total).add("     ").num(files.free).add(" MiB free");
    if (files.clip.used) info.add("    Clipboard   ").add(files.clip.data);
    label(x+220,y+20,files.error.used?files.error.data:info.data,small,files.error.used?coral:dim,w-220);
    if (!files.action) return;
    flat(r,0x071126,100);
    Rect modal{r.x+(r.w-478)/2,r.y+r.h/2-87,478,174};
    card(modal);
    x=modal.x+20; y=modal.y+33;
    bool remove=text::equal(files.action,"delete");
    auto title_text=remove?"Delete permanently?":text::equal(files.action,"goto")?"Go to folder":
        text::equal(files.action,"mkdir")?"New folder":text::equal(files.action,"touch")?"New file":"Rename";
    label(x,y,title_text,title,ink);
    box({x,y+17,438,40},8,well);
    auto value=remove?files.entries[files.index].name.data:files.input.data+max(0,int(files.input.used)-44);
    label(x+10,y+43,value,mono,ink,416);
    if (!remove) flat({x+10+measure(value,mono),y+27,2,20},highlight());
    if (button({x+232,y+78,95,36},"Cancel",click)) files.action=nullptr;
    else if (button({x+335,y+78,103,36},remove?"Delete":"Apply",click,remove?coral:accent)) confirm_file();
}

void browse(const char* value) {
    if (!*value) return;
    web.url=Request{}.add(value);
    web.typing=web.failed=web.loaded=false;
    web.started=true;
    web.message=String{}.add("Opening page");
    if (online) send(Request{}.add("web go ").add(web.url.data).data);
    web.refresh=now+20;
}
void address() {
    web.typing=true;
    web.selected=true;
    web.input=web.url;
}
void browser(Rect r,bool click) {
    int x=r.x+14,y=r.y+10,w=r.w-28;
    if (button({x,y,38,35},"<",click) && web.started && online) send("web back");
    if (button({x+44,y,38,35},">",click) && web.started && online) send("web forward");
    if (button({x+88,y,70,35},"Reload",click) && web.started) send("web reload");
    Rect bar{x+166,y,w-228,35};
    box(bar,10,tile,255,web.typing?highlight():edge,255);
    const auto& input=web.typing?web.input:web.url;
    auto* text=input.data+(web.typing?max(0,int(input.used)-(bar.w-32)/8):0);
    if (web.typing && web.selected) box({bar.x+7,y+5,min(measure(text,mono_s)+8,bar.w-14),25},5,highlight(),50);
    label(bar.x+12,y+23,*text?text:"Search or enter a web address",mono_s,*text?ink:dim,bar.w-22);
    if (web.typing) flat({bar.x+12+min(measure(text,mono_s),bar.w-23),y+9,2,18},highlight());
    if (click && bar.hit(mx,my)) address();
    if (button({x+w-55,y,55,35},"Go",click,accent)) browse(input.data);
    Rect body_area{x,y+46,w,r.h-109};
    if (web.started && !online) waiting(body_area);
    else if (!web.started) {
        card(body_area);
        int middle=x+w/2,top=body_area.y+body_area.h/2-88;
        icon(Browser,middle-30,top,60);
        center(middle,top+98,"Explore the web",large,ink);
        center(middle,top+126,"Start typing an address or search for something.",body,dim);
        const char* labels[]={"Wikipedia","MDN","Example.org"};
        const char* urls[]={"https://en.wikipedia.org","https://developer.mozilla.org","https://example.org"};
        for (int i=0;i<3;++i)
            if (button({middle-212+i*144,top+151,136,37},labels[i],click)) browse(urls[i]);
    } else if (!web.loaded) {
        card(body_area);
        center(x+w/2,body_area.y+body_area.h/2,web.message.data,body,web.failed?coral:dim);
    } else {
        bitmap(body_area,page[web.front],web_w,web_h);
        if (click && body_area.hit(mx,my)) {
            web.typing=false;
            send(String{}.add("web click ").num((mx-x)*web_w/w).add(' ')
                 .num((my-body_area.y)*web_h/body_area.h).data);
            web.interact();
        }
    }
    int bottom=r.bottom()-41;
    label(x,bottom+20,"Chromium",small,highlight());
    label(x+94,bottom+20,web.started?web.message.data:"Ctrl+L for the address bar",small,web.failed?coral:dim,w-348);
    if (button({x+w-232,bottom,112,29},"Downloads",click)) {
        launch(Files);
        request("goto","~/Downloads");
    }
    if (button({x+w-114,bottom,49,29},"Up",click) && web.started) { send("web scroll -355"); web.interact(); }
    if (button({x+w-59,bottom,59,29},"Down",click) && web.started) { send("web scroll 355"); web.interact(); }
}
void type(Request& field,unsigned key) {
    if (key==8 && field.used) field.data[--field.used]=0;
    else if (key==ctrl_key('u') || key==ctrl_key('a')) field={};
    else if (key>=32 && key<127 && field.used<455) field.add(char(key));
}
}
void poll_workspace(App focused) {
    if (!online && now>=next_ping && (attempts<4 || attached)) {
        send("ping");
        ++attempts;
        next_ping=now+120;
    }
    auto& input=sys::bus().incoming;
    while (input.pop(packet))
        if (packet.size<=sizeof(packet.data)) decoder.feed(packet.data,packet.size,receive);
    if (online && focused==Browser && web.started && now>=web.refresh) {
        send("web view");
        web.refresh=now+(now<web.active_until?15:85);
    }
}
bool remote_console(App app) {
    return online && ((app==Terminal && bash) || (app==Files && editing));
}
bool paint_console_rows(App app,Rect r) {
    if (!remote_console(app)) return false;
    if (app==Terminal) terminal.draw({r.x+2,r.y+49,r.w-4,r.h-57},false,true);
    else editor.draw({r.x+3,r.y+3,r.w-6,r.h-8},true,true);
    return true;
}
bool workspace_attached() { return attached; }
void select_bash() { bash=shell_chosen=true; }
void native_shell() { bash=false; shell_chosen=true; }
void refresh_workspace(App app) {
    if (app==Files && !editing && !files.action) files.rows=0;
    if (app==Browser) web.refresh=0;
}
bool shell_tabs(Rect r,bool click) {
    if (!attached) return false;
    int y=r.y+9;
    if (button({r.x+14,y,84,32},"Bash",click,bash?accent:0,ink)) select_bash();
    if (button({r.x+105,y,127,32},"AetherShell",click,bash?0:accent,ink)) native_shell();
    if (!bash) return false;
    right(r.right()-18,y+21,"Alpine   /   apt install <package>",small,muted);
    if (online) terminal.draw({r.x+2,r.y+49,r.w-4,r.h-57},false);
    else waiting(r,true);
    return true;
}
void workspace_app(App app,Rect r,bool click) {
    if (!online && !(app==Browser && attached)) { waiting(r); return; }
    if (app==Files) file_manager(r,click);
    else browser(r,click);
}
bool workspace_key(App app,unsigned key) {
    if (key==wheel_up || key==wheel_down) {
        if (app==Browser && online && web.started) {
            send(key==wheel_up?"web scroll -140":"web scroll 140");
            web.interact();
            return true;
        }
        if (app!=Files && !(app==Terminal && bash)) return false;
        key=key==wheel_up?page_up:page_down;
    }
    if (app==Terminal && bash) {
        if (online) send(String{}.add("key ").num(key).data);
        return true;
    }
    if (!online && !(app==Browser && attached)) return false;
    if (app==Files) {
        if (editing) send(String{}.add("edit ").num(key).data);
        else if (files.action) {
            if (key==27) files.action=nullptr;
            else if (key=='\n') confirm_file();
            else type(files.input,key);
        } else if (key==up_key) files.index=max(0,files.index-1);
        else if (key==down_key && files.count) files.index=min(files.count-1,files.index+1);
        else if (key=='\n' && files.count) request("open");
        else if (key==8) request("goto","..");
        else if (key==delete_key && files.count) file_action("delete");
        else if (key==page_up || key==page_down) request("page",key==page_up?"-1":"1");
        else if (key==ctrl_key('l')) file_action("goto");
        else if (key==ctrl_key('n')) file_action("mkdir");
        else if (key==ctrl_key('c')) request("copy");
        else if (key==ctrl_key('x')) request("cut");
        else if (key==ctrl_key('v')) request("paste");
        else return false;
        return true;
    }
    if (app!=Browser) return false;
    if (key==ctrl_key('l')) address();
    else if (web.typing || (!web.started && key>=32 && key<127)) {
        if (key==27) web.typing=false;
        else if (key=='\n') browse(web.input.data);
        else {
            web.typing=true;
            if (web.selected) { web.input={}; web.selected=false; }
            type(web.input,key);
        }
    } else if (key==ctrl_key('r') && web.started) send("web reload");
    else if (web.started && online) {
        send(String{}.add("web key ").num(key>control?key-control:key).data);
        web.interact();
    } else return false;
    return true;
}
}
