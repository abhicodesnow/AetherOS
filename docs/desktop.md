# AetherShell and desktop

Run `make desktop` to open the graphical console in QEMU with GTK. The guest requests a 1280 by 800, 32-bit RGB framebuffer. The compositor also accepts 960 by 640 through 1440 by 900. Use `make run` to send commands over COM1 in a terminal. Press Enter after a command. Serial input is echoed as a complete line.

![AetherOS home screen with three desks, a grouped dock and a live Time Travel widget](media/desktop.png)

Open the [workspace guide](workspace.md) for Files, GNU Bash, package installation and Chromium. The launcher starts Linux alongside the native desktop on graphical boots.

## Make the desktop yours

Click the clock to open Clock, the week strip to open Calendar, or either meter to open Kernel. The CPU ring averages recent scheduler samples across cores. The RAM ring shows the proportion of physical frames in use.

Click the sliders in the menu bar or right-click empty wallpaper for **Appearance**. This panel has three quick wallpaper choices and switches for dark mode, widgets, shortcuts and motion. Open **Settings** for the full gallery and preferences.

- **Appearance** offers Summit, Orbit, Dusk, Dunes, Aurora and Silk, plus six accent colors. The thumbnails use the same renderer as the desktop.
- **Desktop** controls dark mode, shortcuts, widgets and previews of open windows in the dock.
- **Preferences** controls reduced motion, a double-size pointer, 12-hour time and seconds in the menu bar. The Clock app and widget follow the local time format. The stopwatch always shows elapsed time.

**Restore defaults** resets the controls on the current tab. On a writable guest disk the settings persist in `/disk/DESKTOP.CFG`. Existing preferences load with the original pointer size and 24-hour clock. Booting the ISO alone keeps changes in memory.

![Settings showing the six wallpapers and accent colors](media/wallpapers.png)

### Improving responsiveness

The graphical launcher selects KVM when it has access to `/dev/kvm`. Under software emulation, enable **Settings → Preferences → Reduce motion** to skip fades and animated dock movement. For lower background activity, turn off **Desktop → Widgets** and **Dock previews**. The standalone desktop can also run without the companion VM using `python3 tools/qemu.py --desktop --no-workspace`. This disables Bash, Files and Browser.

![Dark mode with the Appearance panel open](media/appearance.png)

## Three desks

Use the three numbered buttons at the center of the top bar to group open windows. Each button shows an empty, single-window or multi-window layout. **Desktop** minimizes all windows on the current desk. Switching desks preserves each stack and its window positions for the session.

The three desks share a single instance of each app. An amber dock dot marks an app on another desk. Click it to return there. A white dot means the app belongs to this desk. A mint line marks the focused app. The window overview spans all three desks. Each preview shows its desk number in the lower right.

## Open and arrange apps

Single-click an icon to open its window. **Apps** and the four-point compass on the dock show every app. Start typing in the launcher to narrow the results. Exact matches come first, then prefixes, then names containing the letters in order. For example, type `ps` and press Enter to list processes in Terminal, or select **Processes** with the arrow keys to open the app. An unmatched request opens a preview in Terminal through the intent bridge.

Drag a title bar to move a window. Use the three buttons on its right to minimize, maximize or restore, and close. Drag to the top edge to maximize. At 1280 pixels wide or above, drag to either side to tile two windows. The top bar names the active app when there is room. Click **Desktop** to minimize all windows. Click a dock icon to bring a window back. Rest the pointer on a running app in the dock for a preview.

Click the overlapping rectangles in the menu bar to see all open windows. The thumbnails show the last captured window contents, including minimized apps. Select one with the mouse or arrows and Enter. Escape returns to your previous window.

![Open windows and their previews](media/overview.png)

| Input | Effect |
| --- | --- |
| Super + Space | Open search. The menu bar magnifier works if the host intercepts this shortcut |
| Alt + Tab | Cycle through recent apps. Release Alt to activate the selection |
| Super + 1, 2 or 3 | Switch to a desk |
| Super + Shift + 1, 2 or 3 | Move the active window to that desk and follow it |
| Super + Tab | Open or dismiss the window overview |
| Super + Left or Right | Snap the active window to that side. Repeat to restore |
| Escape | Dismiss the launcher or minimize the active window |
| F12 | Show or hide Kernel |
| Tab | Switch between Time Travel and AetherShell. Bash, Nano and Browser handle Tab themselves |
| Up in AetherShell | Recall the last line |
| Typing on an empty desktop | Open Terminal and start a command |

## Everyday apps

- **Notes** keeps one plain-text notebook of up to 2,047 ASCII characters. Click to position the caret or use Left and Right. Wait for **Saved** or click **Save** before quitting. The combined disk and ISO launch stores the note at `/disk/NOTES.TXT` in the guest. An ISO-only boot shows **Temporary note** and keeps edits in memory.
- **Calculator** supports arithmetic, decimals, sign changes and percentages. Enter evaluates the expression. C clears the display.
- **Sketch** offers nine colors including white for erasing. Click the brush size to cycle through Fine, Medium and Bold. Undo reverses the last stroke or Clear.
- **Clock** uses the guest's local boot time and elapsed timer ticks. Its stopwatch continues while minimized. **Calendar** opens from the date in the menu bar. Use the arrows to browse months or click Today to return.
- **Settings** groups the wallpaper gallery, desktop controls and preferences into three tabs. Drawings and window positions last for the session. Closing an app releases its window and leaves its in-memory contents available until reboot.

## System apps

![Terminal and Kernel tiled side by side with a preview above the dock](media/kernel.png)

Open **Kernel** for per-core load, physical memory, uptime and copy-on-write counts. When snapped or maximized at the default resolution, it also shows service, message and restart totals. Its buttons open **Processes** and **IPC Flow**. Click **All cores** to cycle through individual cores. In IPC Flow, **Reload demo** requests a fresh module read. **Drivers** lists service availability and requires a second click to run a controlled fault. A notification reports recovery time.

## Time Travel

On the desktop, **+** in the Time Travel widget saves a checkpoint. Each diamond represents one of four checkpoint slots. The value at the right tracks the WebAssembly counter. Click the rest of the widget to inspect or restore checkpoints. All desks share the runtime and its history.

The WebAssembly demo draws a Julia set. Click **Snapshot** to save it, then **Increment** to change the counter and image. **Rewind** restores the latest checkpoint. To see automatic recovery, repeat the first two steps and choose **Test crash**. The kernel handles a fault in the runtime and restores its saved state.

![Time Travel showing the WebAssembly counter and a saved checkpoint](media/time-travel.png)

The timeline lists up to four checkpoints from oldest to newest. A fifth save replaces the oldest. Click a timestamp to restore that state. Restoring removes the selected checkpoint and all newer ones. Only the demo rewinds. Your notes, disk writes and terminal history stay intact.

## AetherShell

Select **AetherShell** in Terminal to use these native commands.

| Command | Effect |
| --- | --- |
| `ps \| where cpu=0 \| sort pid` | Filter typed process records and sort by process ID |
| `ps \| where name=wasm \| count` | Count the WebAssembly service |
| `status`, `memory` | Query kernel telemetry |
| `run` | Read and interpret the demo module from the FAT32 volume |
| `snapshot` | Capture the runtime's private memory, integer and SSE registers |
| `increment` | Change the counter in the runtime process |
| `rewind` or `rewind 1` | Restore the newest or the first retained checkpoint |
| `crash` | Trigger an invalid instruction in the runtime and recover from a saved checkpoint |
| `fault disk` | Request a controlled driver fault while the queue is idle. Run `run` afterward to verify a fresh read |
| `fault input`, `fault serial`, `fault wasm` | Inject an instruction fetch fault into a sleeping service. The runtime prefers a saved checkpoint when available |
| `bench frames` | Record drag, dock, full redraw and cursor timings to the serial log |
| `clear`, `help` | Clear the terminal or display commands |

## Intents

Try `intent take a snapshot`. Inspect the preview and enter `yes` or `no`. Known phrases work offline. To interpret other phrases with an existing local Ollama installation, set `AETHER_MODEL` to an installed model name when launching QEMU. Only explicit intent text goes to the optional model on loopback. Conventional shell commands stay in the guest.

To check an installed model through the complete guest path, run `AETHER_MODEL=llama3.1:latest make test-model` with the local Ollama server running. The test asks “how much RAM is available right now?” and checks the preview and confirmed output. This phrase has no offline mapping. A model can take up to 45 seconds to reply. The bridge requests a JSON string with an enumerated command name and independently checks the result. Unsupported responses are rejected. Use `no` to cancel a pending request.

The host bridge accepts bounded, framed messages from the VirtIO console. Its output is restricted to individual allowlisted commands. The shell checks the matching request ID, rejects actions without authority, requires explicit confirmation within 30 seconds, and rechecks before dispatch. The bridge never executes host shell commands. The runtime and telemetry services enforce their own kernel capabilities. The desktop, input, bridge and shell services share a trusted session channel.

## Rendering

The runtime publishes double-buffered 320 by 160 pixel surfaces through shared frames. Its capability allows writing, while the compositor receives a read-only grant and checks the producer sequence when sampling a frame. The WASM module owns the counter and the native C++ runtime paints the fractal from its exported value. A rewind restores WASM linear memory and calls the getter again. The module also demonstrates a capability-gated console import.

The Ring 3 compositor renders into RAM. It caches wallpaper thumbnails, the desktop background, widget artwork, dock shelves and icon rasters. For an unobstructed terminal it repaints changed rows and the two cursor positions. The [frame measurements](benchmarks/README.md#desktop-rendering-and-input) cover the native compositor. The widgets sample a blurred backdrop. Moving the cursor, dragging a window, drawing a stroke and hovering over the dock each have a dedicated partial repaint path. Changes to the window stack trigger a full composition pass. The CPU graph samples scheduler ticks in user mode. The memory grid samples 128 groups of 64 physical frames, with violet marking shared groups. IPC counters reflect successful rendezvous on the disk and filesystem endpoints.

The atlas builder uses [stb_truetype](https://github.com/nothings/stb) on the host to rasterize trusted project fonts. Space Grotesk and JetBrains Mono are bundled under their respective SIL Open Font Licenses in the assets directory.
