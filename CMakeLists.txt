cmake_minimum_required(VERSION 3.22)
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_CXX_COMPILER clang++)
set(CMAKE_CXX_COMPILER_TARGET x86_64-elf)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
set(CMAKE_ASM_NASM_OBJECT_FORMAT elf64)
project(AetherOS LANGUAGES CXX ASM_NASM)

find_program(LLD ld.lld REQUIRED)
find_program(HOST_CC cc REQUIRED)
find_program(XORRISO xorriso REQUIRED)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()
include(FetchContent)
FetchContent_Declare(limine
    URL https://codeload.github.com/limine-bootloader/limine/tar.gz/aad3edd370955449717a334f0289dee10e2c5f01
    URL_HASH SHA256=9c23ca261778cbe015041c02220ce26f45e05f38fe3e0c9913be71961f9023e5)
FetchContent_MakeAvailable(limine)

add_executable(kernel.elf
    kernel/main.cpp
    kernel/sched/image.asm
    kernel/sched/elf.cpp
    kernel/sched/scheduler.cpp
    kernel/arch/x86_64/pci.cpp
    kernel/mm/frames.cpp
    kernel/mm/space.cpp
    kernel/mm/selftest.cpp
    kernel/runtime.cpp
    kernel/arch/x86_64/entry.asm
    kernel/arch/x86_64/serial.cpp
    kernel/arch/x86_64/interrupts.cpp
    kernel/arch/x86_64/smp.cpp
    kernel/arch/x86_64/apic.cpp)
target_compile_definitions(kernel.elf PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:LIMINE_API_REVISION=2>")
target_include_directories(kernel.elf PRIVATE kernel include)
target_include_directories(kernel.elf SYSTEM PRIVATE ${limine_SOURCE_DIR})
target_compile_options(kernel.elf PRIVATE
    "$<$<COMPILE_LANGUAGE:CXX>:-std=c++20;-ffreestanding;-fno-exceptions;-fno-rtti;-fno-stack-protector;-fno-pic;-mcmodel=kernel;-mno-red-zone;-mgeneral-regs-only;-fno-omit-frame-pointer;-fno-optimize-sibling-calls;-Wall;-Wextra;-Werror;-O2;-g>"
    "$<$<COMPILE_LANGUAGE:ASM_NASM>:-g;-F;dwarf>")
set(script ${CMAKE_CURRENT_SOURCE_DIR}/kernel/link.ld)
set_property(TARGET kernel.elf PROPERTY LINK_DEPENDS ${script})
set(CMAKE_CXX_LINK_EXECUTABLE "${LLD} <LINK_FLAGS> <OBJECTS> -o <TARGET>")
target_link_options(kernel.elf PRIVATE -T ${script} -z max-page-size=4096 --fatal-warnings)

add_custom_command(OUTPUT limine-install
    COMMAND ${HOST_CC} -std=c99 -O2 ${limine_SOURCE_DIR}/limine.c -o limine-install
    DEPENDS ${limine_SOURCE_DIR}/limine.c VERBATIM)
add_custom_command(OUTPUT aether.iso
    COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tools/iso.sh ${limine_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/boot/limine.conf ${XORRISO}
    DEPENDS kernel.elf limine-install tools/iso.sh boot/limine.conf LICENSE
            assets/JetBrainsMono-OFL.txt assets/SpaceGrotesk-OFL.txt VERBATIM)
add_custom_target(iso ALL DEPENDS aether.iso)

# Build a separate lower-half ELF. Keep symbols for tracing user faults.
add_executable(user.elf
    userspace/start.asm
    userspace/init.cpp
    userspace/apps/embedded.asm
    userspace/shell.cpp
    userspace/wasm/interpreter.cpp
    userspace/wasm/host.cpp
    userspace/wasm/service.cpp
    servers/input.cpp
    servers/serial.cpp
    servers/disk.cpp
    servers/vfs.cpp
    servers/compositor/fonts.asm
    servers/compositor/art.asm
    servers/compositor/widgets.cpp
    servers/compositor/apps.cpp
    servers/compositor/workspace.cpp
    servers/compositor/system_apps.cpp
    servers/compositor/desktop.cpp
    servers/compositor/gfx.cpp
    kernel/runtime.cpp)
target_include_directories(user.elf PRIVATE include userspace)
target_compile_options(user.elf PRIVATE
    "$<$<COMPILE_LANGUAGE:CXX>:-std=c++20;-ffreestanding;-fno-exceptions;-fno-rtti;-fno-stack-protector;-fno-pic;-mno-red-zone;-msse2;-fno-math-errno;-fno-omit-frame-pointer;-Wall;-Wextra;-Werror;-O2;-g>")
set(user_script ${CMAKE_CURRENT_SOURCE_DIR}/userspace/link.ld)
set_property(TARGET user.elf PROPERTY LINK_DEPENDS ${user_script})
target_link_options(user.elf PRIVATE -T ${user_script} -z max-page-size=4096 --fatal-warnings)
set_property(SOURCE kernel/sched/image.asm PROPERTY OBJECT_DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/user.elf)

find_program(WASM_LD wasm-ld REQUIRED)
add_custom_command(OUTPUT demo.wasm
    COMMAND ${CMAKE_CXX_COMPILER} -std=c++20 -fno-exceptions -fno-rtti --target=wasm32-unknown-unknown
        -Oz -ffreestanding -Wall -Wextra -Werror -c
        ${CMAKE_CURRENT_SOURCE_DIR}/userspace/apps/hello.cpp -o hello.o
    COMMAND ${WASM_LD} --no-entry --export=run --export=value --export=increment --strip-all --initial-memory=131072
        hello.o -o demo.wasm
    DEPENDS userspace/apps/hello.cpp VERBATIM)
set_property(SOURCE userspace/apps/embedded.asm PROPERTY OBJECT_DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/demo.wasm)
add_custom_command(OUTPUT seed.img
    COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/tools/disk.py seed.img demo.wasm
    DEPENDS tools/disk.py demo.wasm VERBATIM)
add_custom_target(disk ALL DEPENDS seed.img)

set(stb ${CMAKE_CURRENT_BINARY_DIR}/stb_truetype.h)
file(DOWNLOAD https://raw.githubusercontent.com/nothings/stb/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_truetype.h
    ${stb} EXPECTED_HASH SHA256=428cfe93520f2aed5e413a220b0db5bba5b17e2ebe5a64e4a8efa9eeeb67ec5f)
set(sans ${CMAKE_CURRENT_SOURCE_DIR}/assets/SpaceGrotesk-Medium.ttf)
set(mono ${CMAKE_CURRENT_SOURCE_DIR}/assets/JetBrainsMono-Regular.ttf)
add_custom_command(OUTPUT atlas.bin
    COMMAND ${HOST_CC} -I${CMAKE_CURRENT_BINARY_DIR} -O2 ${CMAKE_CURRENT_SOURCE_DIR}/tools/atlas.c -lm -o atlas
    COMMAND ./atlas ${sans} ${mono} atlas.bin
    DEPENDS tools/atlas.c ${stb} ${sans} ${mono} VERBATIM)
set_property(SOURCE servers/compositor/fonts.asm PROPERTY OBJECT_DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/atlas.bin)

# Decode trusted desktop artwork on the host. Only the compositor maps this segment.
find_program(FFMPEG ffmpeg REQUIRED)
add_custom_command(OUTPUT summit.bgr icons.bgra
    COMMAND ${FFMPEG} -loglevel error -y -i ${CMAKE_CURRENT_SOURCE_DIR}/assets/summit.png
        -vf scale=1280:800:flags=lanczos -pix_fmt bgr24 -f rawvideo summit.bgr
    COMMAND ${FFMPEG} -loglevel error -y -i ${CMAKE_CURRENT_SOURCE_DIR}/assets/icons.svg
        -pix_fmt bgra -f rawvideo icons.bgra
    DEPENDS assets/summit.png assets/icons.svg VERBATIM)
set_property(SOURCE servers/compositor/art.asm PROPERTY OBJECT_DEPENDS
    "${CMAKE_CURRENT_BINARY_DIR}/summit.bgr;${CMAKE_CURRENT_BINARY_DIR}/icons.bgra")
