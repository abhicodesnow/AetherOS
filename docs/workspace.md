# Files, Bash and Browser

Start the desktop with `make desktop`. Open **Terminal** and wait for the Bash prompt. On a new checkout the launcher downloads the Linux kernel, boot files, a minimal Alpine system and two Python libraries, then installs the signed Alpine packages inside the companion VM. Allow several minutes and an internet connection for that first boot. Later boots reuse the installed disk. The AetherOS desktop appears before the companion finishes booting.

## Try the workspace

In **Terminal → Bash**, run the following.

```bash
mkdir -p ~/Documents/demo
cd ~/Documents/demo
printf '%s\n' cedar pine maple | sort > trees.txt
cat trees.txt
apk add tree
tree ~/Documents
```

Open **Files**, click **Refresh**, then open Documents and demo. Click a row to select it and click it again or press Enter to open it. Open `trees.txt` in Nano, edit a line, press Ctrl+O, Enter and Ctrl+X. Run `cat trees.txt` again in Bash. Both apps use the same files.

![AetherOS Terminal reading a file saved in Files and listing the home directory](media/workspace.png)

| In Files | Action |
| --- | --- |
| Folder + or Ctrl+N, File + | Create a directory or empty file |
| Arrow keys, Enter, Backspace | Select an item, open it or go up |
| Path bar or Ctrl+L | Edit the current path. Ctrl+U clears it. Enter accepts an absolute path, a relative path or `~` |
| Copy, Cut, Paste | Copy or move a file or directory. Ctrl+C, Ctrl+X and Ctrl+V also work |
| Rename | Edit the name. Existing names are protected from replacement |
| Delete | Confirm permanent removal, including the contents of a directory. Escape cancels |
| Show hidden, Page Up or Page Down | Toggle dotfiles or page through long directories |

Files displays permissions, file sizes and free space. The graphical editor opens text files up to 1 MiB. Use Bash for large files, binary data, links, permission changes and scripts. Refresh a directory after making changes from another app.

### Two terminal tabs

**Bash** runs GNU Bash on a Linux pseudo-terminal as `aether`. It supports shell scripts, pipes, job control, history, Tab completion, Ctrl+C and interactive tools. Page Up and Page Down scroll through terminal history. Closing the window leaves the running session available until shutdown. Type `exit` for a new shell. The terminal uses an ASCII font atlas with basic ANSI colors. Some full-screen programs and Unicode characters display differently from a Linux terminal emulator.

**AetherShell** runs inside the microkernel guest. Select this tab for `ps | where cpu=0 | sort pid`, `snapshot`, `fault disk`, intents and the other [kernel and service commands](desktop.md#aethershell). The launcher routes native commands to this tab. Search for `bash` to return to Linux. The serial console always controls AetherShell.

## Install packages

Open **Terminal → Bash**. Python 3, Bash, Git, curl and Nano come with the workspace. After updating an existing checkout, close the QEMU window, wait for the launcher to exit and run `make desktop` again. This reloads the command shortcuts and keeps the installed disk and home directory.

```bash
python3 --version
apt update
sudo apt install -y python3-pip python3-requests jq
python3 -c "import requests; print(requests.__version__)"
jq --version
```

The [command shortcuts](../tools/guest/packages.py) print the APK command they run. Downloads come from the Alpine repositories and need internet access. Packages persist on the workspace disk across normal restarts.

| Task | Bash command |
| --- | --- |
| Find tools and check installed versions | `apt search editor` or `apt list --installed` |
| Install a C/C++ toolchain | `apt install build-essential cmake` |
| Install Node.js and npm | `apt-get install nodejs npm` |
| Install Go | `snap install go --classic` |
| Remove a tool | `apt remove jq` or `snap remove go` |
| Use native Alpine names | `apk add py3-pip` |
| Show supported commands | `apt --help` |

`apk add Python3` and `apk add python` both resolve to `python3`. In an APK error like `world[Python3]`, `world` means the list of requested packages. Use `apt search python` to look up available names. If `apt update` reports a network error, check the host connection and retry.

These commands cover common package operations and [name aliases](../tools/guest/packages.py) on Alpine Linux. Ubuntu repositories, Debian files, the Snap Store and Snap confinement are unsupported. The `--classic` spelling is accepted for compatibility. Programs that require glibc, systemd or a separate graphical desktop may fail to run.

The interactive `sudo` shortcut accepts package commands only. Package changes use `doas /sbin/apk` inside the VM. Use that explicit command for advanced native APK operations. Only install packages you trust.

## Browse the web

![Browser start page with an address field and site shortcuts](media/browser.png)

Open **Browser**, type a URL and press Enter. Bare domain names use HTTPS. Search terms go to Google. Use Ctrl+L to replace the address, the arrows for history and **Reload** to refresh. Click page controls, type in forms and use the mouse wheel, **Up**, **Down** or page keys to scroll. **Downloads** opens `~/Downloads` in Files.

The browser uses Chromium Headless Shell in the companion VM. It runs JavaScript and renders live HTTP and HTTPS pages. AetherOS forwards input and displays compressed frames. The viewer has one 864 × 460 viewport scaled to the window. Expect a delay on first use and on large pages, especially with software emulation. It is designed for reading and basic interaction. Audio, smooth video, extensions, system clipboard integration and a full tab manager are outside this version.

## Storage and startup

| Location | Contents |
| --- | --- |
| `state/aether.img` | Native AetherOS FAT32 disk for Notes, preferences and the demo module |
| `state/workspace.ext4` | Sparse 6 GiB Linux volume containing the workspace home, packages and Chromium profile |
| `state/runtime/` | Checksum-verified Alpine and Python boot dependencies |
| `state/workspace.log` | Startup diagnostics for the default workspace |

The launcher starts two QEMU processes. AetherOS still boots with 256 MiB and no NIC. The companion uses 1,536 MiB, two virtual CPUs and QEMU user networking, with no forwarded ports or host filesystem mounts. Bash has the network access of the Linux guest. Browser processes run under a separate Linux account. Keep private data out of this experimental environment. Time Travel only rewinds the WebAssembly demo.

Close the QEMU window normally and wait for the launcher to return before backing up the disks. Avoid launching two copies against the same image. `make clean` preserves both volumes. If first-time installation fails, check connectivity and the workspace log, then restart. The setup script retries until installation completes.

- `python3 tools/qemu.py --desktop --no-workspace` starts the native desktop without Linux downloads or networked apps.
- `python3 tools/qemu.py --desktop --workspace-disk state/second.ext4` creates or reuses a different Linux volume.
- `python3 tools/qemu.py --desktop --disposable` uses temporary disks, including a fresh Linux installation.
- `make run`, the standalone ISO and the offline test suite use the native services. `make test-workspace` installs a temporary companion and exercises the integrated apps.

## Implementation

[The launcher](../tools/workspace.py) builds an initramfs overlay, boots a separate Linux kernel and relays framed messages through private Unix sockets. [The agent](../tools/guest/agent.py) manages PTYs and the [file controller](../tools/guest/files.py) in the Linux guest. [The browser worker](../tools/guest/web.py) communicates with Chromium through inherited pipes. Shell input never goes to a host shell.

Inside AetherOS the [VirtIO console driver](../servers/serial.cpp) uses bounded shared rings for commands and incoming chunks. The [frame decoder](../include/aether/workspace.hpp) validates packet boundaries, output sizes and LZ4 matches. The [compositor](../servers/compositor/workspace.cpp) draws terminal cells and directory listings and swaps a browser frame into view only after successful decoding.
