"""Boot the benchmark guest and retain raw TSC samples alongside the summary."""
import csv
import re
from statistics import median

from boot import BUILD, boot
from session import Guest


def frequency(log):
    return int(re.search(r"tsc_per_ms=(\d+)", log)[1])


def memory():
    boot("bench")
    log = (BUILD / "UEFI64-bench.log").read_text()
    samples = [tuple(map(int, row)) for row in re.findall(
        r"\[bench\] mib=(\d+) cow_cycles=(\d+) full_cycles=(\d+)", log)]
    with (BUILD / "memory.csv").open("w", newline="") as output:
        writer = csv.writer(output)
        writer.writerow(["MiB", "cow_cycles", "full_cycles", "tsc_per_ms"])
        writer.writerows([*sample, frequency(log)] for sample in samples)
    print("MiB   COW median cycles   Full copy median cycles")
    for size in (1, 4, 8, 32):
        rows = [row for row in samples if row[0] == size]
        if len(rows) != 5 or any(min(row) <= 0 for row in rows):
            raise SystemExit(f"Invalid benchmark data for {size} MiB")
        print(f"{size:3} {median(row[1] for row in rows):19,} {median(row[2] for row in rows):25,}")


def ipc():
    boot("ping")
    log = (BUILD / "UEFI64-ping.log").read_text()
    times = [int(n) for n in re.findall(r"\[snapshot\] private_mib=4 cycles=(\d+)", log)]
    if len(times) != 5 or min(times) <= 0:
        raise RuntimeError("Expected five live checkpoint samples")
    with (BUILD / "checkpoint.csv").open("w", newline="") as output:
        writer = csv.writer(output)
        writer.writerow(["private_MiB", "cycles", "tsc_per_ms"])
        writer.writerows((4, ticks, frequency(log)) for ticks in times)
    print(f"4 MiB live checkpoint median {median(times)*1000/frequency(log):.2f} us")
    with (BUILD / "ipc.csv").open("w", newline="") as output:
        writer = csv.writer(output)
        writer.writerow(["bytes", "rounds", "cycles", "cycles_per_round", "tsc_per_ms"])
        for row in re.findall(r"\[ipc\] bytes=(\d+) rounds=(\d+) cycles=(\d+)", log):
            size, rounds, cycles = map(int, row)
            writer.writerow([size, rounds, cycles, cycles / rounds, frequency(log)])
            print(f"{size} B, {rounds:,} rounds, {cycles / rounds:,.1f} guest cycles/round")


def desktop():
    guest = Guest()
    try:
        elapsed = guest.connect()
        guest.serial("fault disk", "[supervisor] disk restarted us=")
        guest.wait("[driver] disk fault requested")
        guest.proc.stdin.write(b"bench frames\n")
        guest.proc.stdin.flush()
        guest.wait("[paced] frames=120", timeout=120)
        log = guest.log.read_text()
        restart = int(re.search(r"disk restarted us=(\d+)", log)[1])
        with (BUILD / "desktop.csv").open("w", newline="") as output:
            writer = csv.writer(output)
            duration = int(re.search(r"\[paced\] frames=120 elapsed_us=(\d+)", log)[1])
            writer.writerow(["kernel_entry_ms", "shell_ms", "cold_boot_ms", "driver_restart_us",
                             "paced_frames", "paced_us"])
            writer.writerow([round(guest.kernel_entry * 1000), round(guest.prompt * 1000),
                             round(elapsed * 1000), restart, 120, duration])
            print(f"Kernel entry {guest.kernel_entry:.3f}s, prompt {guest.prompt:.3f}s, "
                  f"paced cursor {120000000 / duration:.2f} FPS")
        with (BUILD / "motion.csv").open("w", newline="") as output:
            writer = csv.writer(output)
            writer.writerow(["mode", "p50_ns", "p95_ns", "p99_ns"])
            rows = re.findall(r"\[motion\] (drag|dock) p50_ns=(\d+) p95_ns=(\d+) p99_ns=(\d+)", log)
            if [row[0] for row in rows] != ["drag", "dock"]:
                raise RuntimeError("Missing interaction samples")
            for row in rows:
                writer.writerow(row)
                print(f"{row[0]} p50/p95/p99 (ns): {', '.join(row[1:])}")
        with (BUILD / "frames.csv").open("w", newline="") as output:
            writer = csv.writer(output)
            writer.writerow(["mode", "p50_ns", "p95_ns", "p99_ns"])
            rows = re.findall(r"\[frames\] mode=(\w+) p50_ns=(\d+) p95_ns=(\d+) p99_ns=(\d+)", log)
            if len(rows) != 2:
                raise RuntimeError("Missing frame samples")
            for row in rows:
                writer.writerow(row)
                print(f"{row[0]} cursor update p50/p95/p99 (ns): {', '.join(row[1:])}")
    finally:
        guest.close()


def bios():
    guest = Guest("--bios")
    try:
        elapsed = guest.connect()
        guest.serial("status", "CPUs")
        with (BUILD / "bios.csv").open("w", newline="") as output:
            writer = csv.writer(output)
            writer.writerow(["kernel_entry_ms", "shell_ms", "cold_boot_ms"])
            writer.writerow([round(guest.kernel_entry * 1000), round(guest.prompt * 1000),
                             round(elapsed * 1000)])
    finally:
        guest.close()


if __name__ == "__main__":
    memory()
    ipc()
    desktop()
    bios()
