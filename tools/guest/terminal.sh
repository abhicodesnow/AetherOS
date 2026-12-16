# Loaded by interactive workspace Bash on both new and existing disks.
if [[ -r ~/.bashrc ]]; then
    source ~/.bashrc
fi
# The first workspace release defined apk as a shell function. Retire that
# default in memory so the executable can handle aliases without editing home.
if [[ $(declare -f apk) == *'doas /sbin/apk'* ]]; then
    unset -f apk
fi
export PATH="/run/aether-bin:$PATH"

# Recognize common pasted package commands without granting general sudo.
if ! command -v sudo >/dev/null; then
    sudo() {
        case "$1" in
            apt|apt-get|snap|apk) "/run/aether-bin/$1" "${@:2}" ;;
            *) echo 'Only package management is authorized. Try apt install NAME.' >&2; return 1 ;;
        esac
    }
fi
