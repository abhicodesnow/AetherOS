#!/bin/sh
# Runs exclusively inside the Linux VM.
set -e
export PATH=/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin HOME=/root
hostname aether
mkdir -p /dev/pts /dev/shm
mount -t devpts devpts /dev/pts
mount -t tmpfs tmpfs /dev/shm
mount -t tmpfs tmpfs /tmp
chmod 1777 /tmp /dev/shm
ip link set lo up
ip addr add 10.0.2.15/24 dev eth0
ip link set eth0 up
ip route add default via 10.0.2.2
echo nameserver 10.0.2.3 >/etc/resolv.conf
port=$(echo /dev/vport*p1)
status() {
    echo "$1"
    printf 'WS%s\n' "$(printf '%s' "$1" | base64 | tr -d '\n')" >"$port" || true
}
if [ ! -f /etc/aether-runtime-v1 ]; then
    status "Installing Bash and Chromium. First boot takes several minutes."
    if ! apk add --no-progress bash python3 py3-pillow lz4-libs curl ca-certificates coreutils nano less grep findutils tar git chromium-headless-shell font-dejavu doas; then
        status "Package setup failed. Check your network and restart."
        sync
        poweroff -f
    fi
    id aether >/dev/null 2>&1 || adduser -D -s /bin/bash aether
    id browser >/dev/null 2>&1 || adduser -D browser
    mkdir -p /home/aether/Documents /home/aether/Downloads /etc/doas.d
    chown aether:aether /home/aether/Documents /home/aether/Downloads
    chmod 711 /home/aether
    addgroup browser aether || true
    chmod 2770 /home/aether/Downloads
    echo 'permit nopass aether as root cmd /sbin/apk' > /etc/doas.d/aether.conf
    chmod 600 /etc/doas.d/aether.conf
    if [ ! -e /home/aether/.bashrc ]; then
        cat > /home/aether/.bashrc <<'RC'
PS1='\[\e[1;36m\]\u@\h\[\e[0m\] \[\e[1;34m\]\w\[\e[0m\] \$ '
export EDITOR=nano
alias ls='ls --color=auto'
RC
        chown aether:aether /home/aether/.bashrc
    fi
    touch /etc/aether-runtime-v1
    sync
fi
# Reinstall the command entry points from the boot overlay on every boot.
mkdir -p /run/aether-bin
chmod 755 /run/packages.py
for name in apk apt apt-get snap; do
    ln -s /run/packages.py "/run/aether-bin/$name"
done
status "Opening workspace"
export PYTHONPATH=/run/pyte.zip:/run/wcwidth.zip
python3 -Bu /run/agent.py "$port" || echo 'Workspace stopped'
sync
poweroff -f
