"""Regenerate test cases from a local Orchard source tree. Never shipped with Omarec."""
import json
import math
from pathlib import Path
import re
import sys
import tomllib

# Several early panels report just a scale. The simulated monitor supplies the missing
# geometry, like the Wayland compositor does on a real device.
def display_size(device, panel):
    if "width" in panel:
        return panel["width"], panel["height"]
    if device["name"].startswith("iPad"):
        return (768, 1024) if panel["scale"] == 1 else (1536, 2048)
    if device["name"].startswith("iPhone 4s"):
        return 640, 960
    if device["name"].startswith("iPhone 5"):
        return 640, 1136
    raise ValueError(device["name"])

def notch_depth(panel, width, height):
    # Measure the upper inner edge of the screen mask in physical pixels.
    # Only the numeric depth is retained for the offscreen tests.
    pairs = re.findall(r"(\d+(?:\.\d+)?)\s+(\d+(?:\.\d+)?)", panel.get("outline", ""))
    top = (float(y) for x, y in pairs if .15 * width < float(x) < .85 * width
           and float(y) < .1 * height)
    return math.ceil(max(top, default=0))


def collect(root):
    rows = []
    for path in sorted((root / "devices").glob("*/device.toml")):
        spec = tomllib.loads(path.read_text())
        device = spec["device"]
        if spec.get("support", {}).get("status") != "supported":
            continue
        if not device["name"].startswith(("iPhone", "iPad")):
            continue
        panel = json.loads(path.with_name("screen.json").read_text())
        width, height = display_size(device, panel)
        rows.append((device["dt_compatible"][0], width, height, panel["scale"],
                     int("width" in panel), panel.get("corner_radius", 0),
                     notch_depth(panel, width, height), device["name"]))
    return rows

if __name__ == "__main__":
    print("compatible", "width", "height", "scale", "geometry", "corner", "notch", "model", sep="\t")
    for row in collect(Path(sys.argv[1])):
        print(*row, sep="\t")
