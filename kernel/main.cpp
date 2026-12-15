#include "sched/scheduler.hpp"
#include "arch/x86_64/smp.hpp"
#include <limine.h>
#include "mm/space.hpp"
#include "arch/x86_64/cpu.hpp"

namespace {
#define REQUEST [[gnu::used, gnu::section(".requests")]] volatile
[[gnu::used, gnu::section(".requests_start")]] volatile LIMINE_REQUESTS_START_MARKER
REQUEST LIMINE_BASE_REVISION(2)
REQUEST limine_boot_time_request clock_request{LIMINE_BOOT_TIME_REQUEST, 0, nullptr};
REQUEST limine_mp_request topology{LIMINE_MP_REQUEST, 0, nullptr, 0};
REQUEST limine_framebuffer_request screen{LIMINE_FRAMEBUFFER_REQUEST, 0, nullptr};
REQUEST limine_hhdm_request hhdm{LIMINE_HHDM_REQUEST, 0, nullptr};
REQUEST limine_memmap_request memory{LIMINE_MEMMAP_REQUEST, 0, nullptr};
REQUEST limine_executable_address_request location{LIMINE_EXECUTABLE_ADDRESS_REQUEST, 0, nullptr};
REQUEST limine_rsdp_request rsdp{LIMINE_RSDP_REQUEST, 0, nullptr};
REQUEST limine_firmware_type_request firmware{LIMINE_FIRMWARE_TYPE_REQUEST, 0, nullptr};
REQUEST limine_executable_file_request image{LIMINE_EXECUTABLE_FILE_REQUEST, 0, nullptr};
[[gnu::used, gnu::section(".requests_end")]] volatile LIMINE_REQUESTS_END_MARKER

bool testing;

bool starts_with(const char* text, const char* prefix) {
    while (*prefix)
        if (*text++ != *prefix++) return false;
    return true;
}

bool equal(const char* a, const char* b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

[[gnu::noinline]] void inject_fault(const char* mode) {
    if (equal(mode, "test=divide")) {
        asm volatile("mov $1, %%eax; xor %%edx, %%edx; divl %%edx"
                     : : : "rax", "rdx", "cc");
    } else if (equal(mode, "test=page")) {
        asm volatile("movq (%%rax), %%rdx" : : "a"(0) : "rdx", "memory");
    } else if (equal(mode, "test=double")) {
        cpu::inject_double_fault();
    } else if (equal(mode, "test=protection")) {
        asm volatile("mov %%ax, %%ds" : : "a"(0xffff));
    }
    panic("unknown test or missed exception");
}
}

[[noreturn]] void panic(const char* reason) {
    serial::write("[panic] ");
    serial::write(reason);
    serial::write("\n");
    if (testing) cpu::test_exit(0x11);
    cpu::halt();
}

extern "C" [[noreturn]] void kernel_main() {
    serial::init();
    serial::write("\nAetherOS | x86_64\n");
    if (!LIMINE_BASE_REVISION_SUPPORTED || !hhdm.response || !memory.response ||
        !location.response || !rsdp.response || !firmware.response || !image.response)
        panic("missing Limine boot information");
    const char* cmdline = image.response->executable_file->cmdline;
    testing = cmdline && starts_with(cmdline, "test=");
    const auto offset = hhdm.response->offset;
    if (offset < 0xffff800000000000) panic("invalid HHDM");
    serial::write(firmware.response->firmware_type == LIMINE_FIRMWARE_TYPE_UEFI64
                      ? "[boot] UEFI64" : "[boot] BIOS");
    serial::write(" HHDM=");
    serial::hex(offset);
    uint64_t available = 0;
    auto* map = memory.response;
    for (uint64_t i = 0; i < map->entry_count; ++i) {
        if (map->entries[i]->type == LIMINE_MEMMAP_USABLE)
            available += map->entries[i]->length;
    }
    serial::write(" usable_MiB=");
    serial::decimal(available >> 20);
    serial::write("\n");

    cpu::install_tables();
    serial::write("[cpu] GDT TSS IDT=256\n");
    mm::init_frames(*map, offset);
    mm::init_paging(location.response->physical_base, location.response->virtual_base);
    cpu::start_timer(rsdp.response->address, offset);
    asm volatile("sti" ::: "memory");
    cpu::start_cores(topology.response);
    while (cpu::ticks() < 3) asm volatile("hlt");
    serial::write("[timer] LAPIC ticks=");
    serial::decimal(cpu::ticks());
    serial::write("\n[ready] bootstrap CPU online\n");

    if (testing) {
        if (equal(cmdline, "test=boot")) cpu::test_exit(0x10);
        if (equal(cmdline, "test=memory") || equal(cmdline, "test=bench")) {
            mm::selftest(equal(cmdline, "test=bench"));
            cpu::test_exit(0x10);
        }
        if (equal(cmdline, "test=ipc") || equal(cmdline, "test=ping"))
            sched::start(true, equal(cmdline, "test=ping"));
        if (equal(cmdline, "test=storage")) sched::services(true);
        inject_fault(cmdline);
    }
    if (screen.response && screen.response->framebuffer_count)
        sched::framebuffer(*screen.response->framebuffers[0]);
    sched::services(false, clock_request.response ? clock_request.response->boot_time : 0);
}
