# AetherShell and desktop

Run `make desktop` to open the graphical console in QEMU with GTK. The guest requests a 1280 by 800, 32-bit RGB framebuffer. The compositor also accepts 960 by 640 through 1440 by 900. Use `make run` to send commands over COM1 in a terminal. Press Enter after a command. Serial input is echoed as a complete line.

| Input | Effect |
| --- | --- |
| F12 | Toggle the telemetry panel |
| Super + Space | Search commands by subsequence, navigate with the arrow keys, press Enter or Escape |
| Up | Recall the last line |
| `ps \| where cpu=0 \| sort pid` | Filter typed process records and sort by process ID |
| `ps \| where name=wasm \| count` | Count the WebAssembly service |
| `status`, `memory` | Query kernel telemetry |
| `run` | Read and interpret the demo module from the FAT32 volume |
| `snapshot` | Capture the runtime's private memory, integer and SSE registers |
| `increment` | Change the counter in the runtime process |
| `rewind` or `rewind 1` | Restore the newest or the first retained checkpoint |
| `crash` | Trigger an invalid instruction in the runtime and recover from a saved checkpoint |
| `fault disk` | Request a controlled driver fault while the queue is idle. Run `run` afterward to verify a fresh read |
| `bench frames` | Record full redraw and dirty-rectangle timings to the serial log |
| `clear`, `help` | Clear the terminal or display commands |

Four snapshots are retained. The timeline numbers them from oldest to newest. Click a checkpoint to rewind. Restoring a checkpoint consumes that checkpoint and discards newer history. The console and shared session state stay live.

## Intents

Try `intent take a snapshot`. Inspect the preview and enter `yes` or `no`. Known phrases work offline. To interpret other phrases with an existing local Ollama installation, set `AETHER_MODEL` to an installed model name when launching QEMU. Only explicit intent text goes to the optional model on loopback. Conventional shell commands stay in the guest.

The host bridge accepts bounded, framed messages from the VirtIO console. Its output is restricted to individual allowlisted commands. The shell checks the matching request ID, rejects actions without authority, requires explicit confirmation within 30 seconds, and rechecks before dispatch. The bridge never executes host shell commands. The runtime and telemetry services enforce their own kernel capabilities. The desktop, input, bridge and shell services share a trusted session channel.

## Rendering

The Ring 3 compositor renders into RAM. It caches a blurred wallpaper, panel chrome and font coverage masks, tracks damaged rectangles and only copies those rectangles to the mapped framebuffer. The CPU graph samples scheduler ticks in user mode. The memory grid samples 128 groups of 64 physical frames, with violet marking shared groups. IPC counters reflect successful rendezvous on the disk and filesystem endpoints.

The atlas builder uses [stb_truetype](https://github.com/nothings/stb) on the host to rasterize trusted project fonts. Space Grotesk and JetBrains Mono are bundled under their respective SIL Open Font Licenses in the assets directory.
