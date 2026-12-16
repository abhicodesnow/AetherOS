#pragma once
#include "abi.hpp"
#include "ring.hpp"

namespace abi {
constexpr Handle session = 9, display = 10, telemetry = 11, input = 12, supervisor = 13;
constexpr Word display_va = 0x40000000, session_va = 0x13000000;
struct Screen { uint32_t width, height, pitch; };
struct Metrics {
    Word epoch, uptime, total, free, shared, faults, messages, restarts;
    Word tsc_per_ms, restart_us, fault_address, fault_vector, restart_role;
    Word ticks[8], busy[8];
    unsigned cores, tasks;
    struct Process { uint32_t role, state, core; } process[24];
    uint8_t occupancy[128];
};
struct Input { int16_t dx, dy; uint16_t key; uint8_t buttons; };
constexpr unsigned hud_key = 256, launcher_key = 257, up_key = 258, down_key = 259;
struct Text { char data[128]; uint32_t id; };
struct Line { char data[88]; uint32_t color; };
enum class Action : uint32_t { run, snapshot, rewind, crash, increment, first, second, third, fourth };
constexpr unsigned desk_key = 270, send_desk_key = 273;
constexpr unsigned overview_key = 264, cycle_key = 265, cycle_end = 266;
constexpr unsigned left_key = 260, right_key = 261, snap_left = 262, snap_right = 263, serial_mask = 0x8000;
enum NoteOp : uint32_t { idle, load_note, save_note, loaded, saved, temporary, failed };
struct NoteMailbox {
    uint32_t op;
    char bytes[2048];
};
// Fixed-size disk record. A versioned signature protects unrelated files.
constexpr unsigned wallpaper_count=6;
struct Appearance {
    uint32_t signature;
    uint8_t wallpaper, accent, flags, reserved;
    bool valid() const {
        return signature==0x31495541 && wallpaper<wallpaper_count && accent<6 && !reserved;
    }
};
static_assert(sizeof(Appearance)==8);
enum class ConfigState : uint32_t { startup, ready, pending, complete, unavailable, error };
constexpr unsigned home_key=276, end_key=277, delete_key=278, page_up=279, page_down=280;
constexpr unsigned wheel_up=281, wheel_down=282, control=512;
constexpr unsigned ctrl_key(char letter) { return control+letter-'a'+1; }
struct WorkspacePacket { uint32_t size; char data[16384]; };
struct WorkspaceCommand { char text[512]; };
struct Session {
    uint32_t config_state;
    ConfigState read_config_state() const {
        return ConfigState(__atomic_load_n(&config_state,__ATOMIC_ACQUIRE));
    }
    void publish_config(ConfigState state) {
        __atomic_store_n(&config_state,uint32_t(state),__ATOMIC_RELEASE);
    }
    Appearance appearance;
    NoteMailbox note;
    Ring<Input, 128> events;
    Ring<Text, 4> queries;
    Ring<Text, 4> plans;
    Ring<Text, 8> commands;
    Ring<Line, 32> output;
    Ring<Action, 8> actions;
    Ring<Line, 8> results;
    uint32_t revision, checkpoint_id, rewinds, running, saves;
    uint64_t snapshot_time[4];
    uint32_t benchmark;
    Ring<WorkspaceCommand, 64> requests;
    Ring<WorkspacePacket, 8> incoming;
};
constexpr unsigned session_pages = (sizeof(Session)+4095)/4096;
}
