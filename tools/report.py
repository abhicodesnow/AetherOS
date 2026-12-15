"""Generate the snapshot comparison from CSV, using a log scale to show both series."""
import csv
from math import log10
from pathlib import Path
from statistics import median
import sys

folder = Path(sys.argv[1]) if len(sys.argv) > 1 else Path("build")
with (folder / "memory.csv").open() as f:
    samples = list(csv.DictReader(f))
colors = ["#00f0ff", "#a78bfa"]
svg = ['<svg xmlns="http://www.w3.org/2000/svg" width="900" height="425" viewBox="0 0 900 425">',
       '<title>Median address-space clone duration by size</title>',
       '<rect width="900" height="425" rx="18" fill="#0d1526"/>',
       '<g font-family="system-ui,sans-serif" fill="#e6f1ff">',
       '<text x="40" y="45" font-size="23" font-weight="600">Address-space clone time</text>',
       '<text x="40" y="75" font-size="15" fill="#a0afca">Median of five samples per size · guest microseconds · logarithmic scale</text>']
for i, label in enumerate(["Copy-on-write", "Full copy"]):
    x = 613 + i * 145
    svg += [f'<circle cx="{x}" cy="41" r="5" fill="{colors[i]}"/>',
            f'<text x="{x+12}" y="46" font-size="15">{label}</text>']


def position(value):
    return 360 - 48 * log10(value)


for power in range(6):
    y = position(10 ** power)
    svg.append(f'<path d="M106 {y} H850" stroke="#293754"/>')
    svg.append(f'<text x="91" y="{y+5}" text-anchor="end" font-size="14" fill="#a0afca">{10**power:,}</text>')
for i, size in enumerate((1, 4, 8, 32)):
    x = 200 + 184 * i
    points = [s for s in samples if int(s["MiB"]) == size]
    if len(points) != 5:
        raise ValueError("Run make bench first")
    for j, key in enumerate(("cow_cycles", "full_cycles")):
        us = median(int(s[key])*1000 / int(s["tsc_per_ms"]) for s in points)
        y = round(position(us), 1)
        left = x - 66 + 72 * j
        svg.append(f'<rect x="{left}" y="{y}" width="60" height="{360-y:.1f}" fill="{colors[j]}" rx="4"/>')
        svg.append(f'<text x="{left+30}" y="{y-9:.1f}" text-anchor="middle" font-size="14">{us:,.1f}</text>')
    svg.append(f'<text x="{x}" y="394" text-anchor="middle" font-size="16">{size} MiB</text>')
svg.append('</g></svg>')
(folder / "memory.svg").write_text("\n".join(svg) + "\n")

with (folder / "ipc.csv").open() as f:
    rows = {int(row["bytes"]): row for row in csv.DictReader(f)}
latency = [float(rows[n]["cycles_per_round"])*1000/int(rows[n]["tsc_per_ms"])
           for n in (64, 4096)]
chart = ['<svg xmlns="http://www.w3.org/2000/svg" width="900" height="236" viewBox="0 0 900 236">',
         '<title>Mean round-trip time per IPC workload in microseconds</title>',
         '<rect width="900" height="236" rx="18" fill="#0d1526"/>',
         '<g font-family="system-ui,sans-serif" fill="#e6f1ff">',
         '<text x="40" y="45" font-size="23" font-weight="600">Interprocess communication</text>',
         '<text x="40" y="75" font-size="15" fill="#a0afca">Mean round-trip time · includes rendezvous and validation · payloads differ</text>']
for i, name in enumerate(("64 B registers", "4 KiB shared ring")):
    w = round(540 * latency[i] / max(latency), 1)
    y = 104 + 56*i
    chart += [f'<text x="40" y="{y+23}" font-size="16">{name}</text>',
              f'<rect x="210" y="{y}" width="{w}" height="32" fill="{colors[i]}" rx="5"/>',
              f'<text x="{220+w}" y="{y+23}" font-size="16">{latency[i]:.2f} µs</text>']
chart.append('</g></svg>')
(folder / "ipc.svg").write_text("\n".join(chart) + "\n")
