#!/bin/sh
# Run from the build directory. A separate ISO keeps fault injection out of the default boot.
set -eu
limine=$1
config=$2
xorriso=$3
mode=${4:-normal}
root="iso-$mode"
image="aether-$mode.iso"
if [ "$mode" = normal ]; then image=aether.iso; fi
mkdir -p "$root/boot/limine" "$root/EFI/BOOT"
cp kernel.elf "$root/boot/"
cp "$limine"/limine-bios.sys "$limine"/limine-*-cd.bin "$root/boot/limine/"
cp "$limine"/BOOTX64.EFI "$root/EFI/BOOT/"
cp "$limine"/LICENSE "$root/boot/limine/LICENSE"
cp "$(dirname "$config")/../LICENSE" "$root/LICENSE"
cp "$(dirname "$config")"/../assets/*-OFL.txt "$root/"
cp "$config" "$root/boot/limine/limine.conf"
if [ "$mode" != normal ]; then
    printf '    cmdline: test=%s\n' "$mode" >> "$root/boot/limine/limine.conf"
fi
"$xorriso" -as mkisofs -quiet -b boot/limine/limine-bios-cd.bin \
    -no-emul-boot -boot-load-size 4 -boot-info-table \
    --efi-boot boot/limine/limine-uefi-cd.bin -efi-boot-part --efi-boot-image \
    --protective-msdos-label -o "$image" "$root"
./limine-install bios-install "$image"
