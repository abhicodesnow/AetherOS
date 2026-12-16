#!/bin/sh
# Runs as PID 1 in the companion's initramfs.
set -e
export PATH=/usr/bin:/usr/sbin:/bin:/sbin
/usr/bin/busybox --install -s /usr/bin
mount -t proc proc /proc
mount -t sysfs sys /sys
mount -t devtmpfs dev /dev
modprobe virtio_blk
modprobe virtio_net
modprobe squashfs
mkdir -p /mod /new
sleep .2
mount -t squashfs -o ro /dev/vdb /mod
mount -o bind /mod/modules /lib/modules
modprobe ext4
mount -t ext4 -o commit=1 /dev/vda /new
[ -x /new/bin/sh ] || tar xzf /base.tar.gz -C /new
mkdir -p /new/run
mount -t tmpfs tmpfs /new/run
cp /start.sh /terminal.sh /*.py /*.zip /new/run/
for fs in dev proc sys; do mount --move /$fs /new/$fs; done
exec switch_root /new /bin/sh /run/start.sh
