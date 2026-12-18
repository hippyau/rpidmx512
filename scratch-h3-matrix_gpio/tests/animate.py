"""Render a 64x32 test loop and optionally stream it to one HUB75 node."""
import argparse
from math import sin, tau
from pathlib import Path
import socket
import struct
import time
import uuid

from PIL import Image, ImageDraw

SIZE = (64, 32)
FPS = 25
FRAMES = FPS * 12
SLOTS = 510


def render(index):
    image = Image.new("RGB", SIZE)
    draw = ImageDraw.Draw(image)
    if index < 2 * FPS:
        # A moving white line crosses the RGB bands and every universe boundary.
        for y, color in zip((1, 12, 23), ("red", "lime", "blue")):
            draw.rectangle((0, y, 63, y + 7), color)
        x = round(index * 63 / (2 * FPS - 1))
        draw.line((x, 0, x, 31), "white")
        return image

    t = (index - 2 * FPS) / (10 * FPS)
    for y in range(21):
        draw.line((0, y, 63, y), (12 + int(230 * (y / 20)**2), 8 + y, 55 + 5*y))
    for i in range(26):
        v = int(145 + 100 * sin(4*tau*t + i))
        draw.point(((17*i + 7) % 64, (i*i + i*3) % 11), (v, v, 245))
    # Striped setting sun and distant ridgelines.
    cy = 10 + round(7*t)
    for dy in range(-8, 9):
        if dy in (2, 5, 7):
            continue
        dx = int((68 - dy*dy)**0.5)
        draw.line((38-dx, cy+dy, 38+dx, cy+dy), (255, 144-12*dy, 52))
    draw.polygon([(0, 9), (9, 15), (15, 11), (29, 20), (0, 20)], "#42165e")
    draw.polygon([(64, 8), (52, 16), (49, 15), (43, 20), (64, 20)], "#42165e")
    draw.polygon([(0, 13), (5, 12), (18, 20), (0, 20)], "#100934")
    draw.polygon([(64, 13), (54, 20), (64, 20)], "#100934")
    for y in range(21, 32):
        draw.line((0, y, 63, y), (32, 130 - 10*(y-21), 183 - 9*(y-21)))
        for j in range(5):
            x = (13*j + y*y + int(32*t + 3*sin(y + 6*tau*t))) % 64
            draw.line((x, y, x + 3, y), "#16bbd9")
        x = 38 + round(2*sin(y + 5*tau*t))
        width = 2 + round(3*(1 + sin(3*y + 4*tau*t)))
        draw.line((x-width, y, x+width, y), "#ffbb50" if y % 2 else "#fa537b")
    x = round(-7 + 78*t)
    y = 26 + round(sin(4*tau*t))
    draw.polygon([(x-5, y-1), (x+5, y-1), (x+3, y+1), (x-3, y+1)], "#09051f")
    draw.polygon([(x, y-10), (x, y-2), (x-5, y-2)], "#fff4ce")
    draw.polygon([(x+2, y-8), (x+2, y-2), (x+5, y-2)], "#ff7263")
    return image


def packets(rgb, seq, cid, options=0):
    for offset in range(0, len(rgb), SLOTS):
        data = rgb[offset:offset + SLOTS]
        n = len(data)
        universe = 1 + offset // SLOTS
        root = struct.pack("!HH12sHI16s", 16, 0, b"ASC-E1.17", 0x7000 | (110+n), 4, cid)
        framing = struct.pack("!HI64sBHBBH", 0x7000 | (88+n), 2, b"HUB75 sunset",
                              100, 0, seq % 256, options, universe)
        dmp = struct.pack("!HBBHHHB", 0x7000 | (11+n), 2, 0xa1, 0, 1, n+1, 0)
        yield root + framing + dmp + data


def stream(target, frames, loops):
    cid = uuid.uuid4().bytes
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        sock.connect((target, 5568))
        def send(rgb, seq, options=0):
            for packet in packets(rgb, seq, cid, options):
                sock.send(packet)
                # Space the universes to avoid overflowing the H3 receive queue.
                time.sleep(0.0005)

        start = time.monotonic()
        seq = 0
        try:
            for _ in range(loops):
                for rgb in frames:
                    send(rgb, seq)
                    seq += 1
                    time.sleep(max(0, start + seq / FPS - time.monotonic()))
                print(f"Sent {seq} frames to {target}", flush=True)
        finally:
            black = bytes(64 * 32 * 3)
            for i in range(6):
                send(black, seq + i, 0 if i < 3 else 0x40)
                time.sleep(1 / FPS)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--target", help="sACN unicast destination")
    parser.add_argument("--preview", type=Path, help="save an enlarged animated GIF")
    parser.add_argument("--loops", type=int, default=1)
    args = parser.parse_args()
    if not (args.target or args.preview) or args.loops < 1:
        parser.error("provide --target or --preview and a positive loop count")
    frames = [render(i) for i in range(FRAMES)]
    if args.preview:
        images = [f.resize((384, 192), Image.Resampling.NEAREST) for f in frames]
        images[0].save(args.preview, save_all=True, append_images=images[1:],
                       duration=1000 // FPS, loop=0, optimize=False)
    if args.target:
        stream(args.target, [f.point(lambda v: round(v * 0.35)).tobytes() for f in frames], args.loops)


if __name__ == "__main__":
    main()
