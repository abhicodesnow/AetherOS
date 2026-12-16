#include "session.hpp"

namespace {
using namespace abi;
int read_port(unsigned port) { return sys::call(Call::ps2, input, port); }
bool send(unsigned port, unsigned value) {
    for (unsigned i = 0; i < 4096; ++i) {
        if (!(read_port(0x64) & 2)) return !sys::call(Call::ps2, input, port, 1, value);
    }
    return false;
}
int response() {
    for (unsigned i = 0; i < 4096; ++i) {
        if (read_port(0x64) & 1) return read_port(0x60);
    }
    return -1;
}
bool mouse_command(unsigned byte) {
    return send(0x64,0xd4) && send(0x60,byte) && response()==0xfa;
}
unsigned mouse_bytes=3;
void setup() {
    for (unsigned i = 0; i < 32 && (read_port(0x64) & 1); ++i) read_port(0x60);
    if (!send(0x64, 0xa8) || !send(0x64, 0x20)) return;
    int cfg = response();
    if (cfg < 0 || !send(0x64, 0x60) || !send(0x60, (cfg & ~0x33) | 0x43)) return;
    if (send(0x60, 0xf4)) response();
    // Negotiate IntelliMouse packets. Ordinary devices keep three-byte motion.
    mouse_command(0xf5);
    constexpr unsigned rates[]={200,100,80};
    for (auto rate : rates)
        if (!mouse_command(0xf3) || !mouse_command(rate)) break;
    if (mouse_command(0xf2)) {
        int id=response();
        if (id==3 || id==4) mouse_bytes=4;
    }
    mouse_command(0xf4);
}
unsigned translate(unsigned raw) {
    static bool extended, shift, super, alt, cycling, ctrl;
    constexpr char plain[] = "\0\0331234567890-=\b\tqwertyuiop[]\n\0asdfghjkl;'\x60\0\\zxcvbnm,./\0*\0 ";
    constexpr char upper[] = "\0\033!@#$%^&*()_+\b\tQWERTYUIOP{}\n\0ASDFGHJKL:\"~\0|ZXCVBNM<>?\0*\0 ";
    if (raw == 0xe0) { extended = true; return 0; }
    bool down = !(raw & 128);
    auto key = raw & 127;
    if (key == 29) { ctrl=down; extended=false; return 0; }
    if (extended) {
        extended = false;
        if (key == 91 || key == 92) super = down;
        if (down && key == 71) return home_key;
        if (down && key == 79) return end_key;
        if (down && key == 83) return delete_key;
        if (down && key == 73) return page_up;
        if (down && key == 81) return page_down;
        if (down && key == 72) return up_key;
        if (down && key == 75) return super ? snap_left : left_key;
        if (down && key == 77) return super ? snap_right : right_key;
        if (down && key == 80) return down_key;
        return 0;
    }
    if (key == 56) {
        alt=down;
        if (!down && cycling) { cycling=false; return cycle_end; }
        return 0;
    }
    if (down && key == 15 && alt) { cycling=true; return cycle_key; }
    if (down && key == 15 && super) return overview_key;
    if (key == 42 || key == 54) shift = down;
    if (!down) return 0;
    if (super && key>=2 && key<=4) return (shift?send_desk_key:desk_key)+key-2;
    if (key == 88) return hud_key;
    if (key == 57 && super) return launcher_key;
    if (key >= sizeof(plain) - 1) return 0;
    if (ctrl && plain[key]>='a' && plain[key]<='z') return ctrl_key(plain[key]);
    return shift ? upper[key] : plain[key];
}
}

void input_server() {
    if (!sys::connect()) sys::exit();
    setup();
    sys::print(mouse_bytes==4?"[input] scroll wheel enabled\n":"[input] standard mouse\n");
    unsigned packet[4]{}, part = 0;
    for (;;) {
        for (unsigned i = 0; i < 64; ++i) {
            auto status = read_port(0x64);
            if (!(status & 1)) break;
            unsigned value = read_port(0x60);
            if (status & 32) {
                if (!part && !(value & 8)) continue;
                packet[part++] = value;
                if (part != mouse_bytes) continue;
                part = 0;
                if (packet[0] & 0xc0) continue;
                int dx = int(packet[1]) - ((packet[0] & 16) ? 256 : 0);
                int dy = int(packet[2]) - ((packet[0] & 32) ? 256 : 0);
                sys::bus().events.push({int16_t(dx), int16_t(-dy), 0, uint8_t(packet[0] & 7)});
                if (mouse_bytes==4 && (packet[3]&15)) {
                    auto scroll=(packet[3]&8)?wheel_up:wheel_down;
                    sys::bus().events.push({0,0,uint16_t(scroll),0});
                }
            } else if (auto key = translate(value)) {
                sys::bus().events.push({0, 0, uint16_t(key), 0});
            }
        }
        for (unsigned i = 0; i < 64; ++i) {
            auto key = sys::call(Call::input, input);
            if (key < 0) break;
            sys::bus().events.push({0, 0, uint16_t(serial_mask | (key == '\r' ? '\n' : key)), 0});
        }
        auto irq = sys::call(Call::irq_ack, input);
        static bool reported;
        if (irq > 0 && !reported) {
            sys::print("[input] PS/2 IRQ acknowledged\n");
            reported = true;
        }
        sys::sleep();
    }
}
