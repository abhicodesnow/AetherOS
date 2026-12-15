"""Boot the benchmark guest and retain raw TSC samples alongside the summary."""
import csv
import re
from statistics import median

from boot import BUILD, boot


def memory():
    boot("bench")
    log = (BUILD / "UEFI64-bench.log").read_text()
    samples = [tuple(map(int, row)) for row in re.findall(
        r"\[bench\] mib=(\d+) cow_cycles=(\d+) full_cycles=(\d+)", log)]
    with (BUILD / "memory.csv").open("w", newline="") as output:
        writer = csv.writer(output)
        writer.writerow(["MiB", "cow_cycles", "full_cycles"])
        writer.writerows(samples)
    print("MiB   COW median cycles   Full copy median cycles")
    for size in (1, 4, 8, 32):
        rows = [row for row in samples if row[0] == size]
        if len(rows) != 5 or any(min(row) <= 0 for row in rows):
            raise SystemExit(f"Invalid benchmark data for {size} MiB")
        print(f"{size:3} {median(row[1] for row in rows):19,} {median(row[2] for row in rows):25,}")


if __name__ == "__main__":
    memory()
