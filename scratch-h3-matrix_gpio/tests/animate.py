"""Render a HUB75 test loop and optionally stream it to one HUB75 node."""
import argparse
from math import sin, tau
from pathlib import Path
import socket
import struct
import time
import uuid

from PIL import Image, ImageDraw

SIZE = (64, 32)
STACK = (64, 64)
FPS = 25
FRAMES = FPS * 12
SLOTS = 510
SYNC = 63999
TIMING_FPS = 40
RAMP_SPEEDS = (0, 10, 20, 40, 80, 120, 0)
STAGE_SECONDS = 3
RAMP_LEG = len(RAMP_SPEEDS) * STAGE_SECONDS * TIMING_FPS


def universe_count(size):
    return (size[0] * size[1] * 3 + SLOTS - 1) // SLOTS


def receiver_layout(config):
    """Follow the running range even when a different layout is pending reboot."""
    if not isinstance(config, dict):
        raise ValueError("Missing panel configuration")
    start = config.get("active_start_universe", config.get("start_universe"))
    count = config.get("universe_count")
    for size in (SIZE, STACK):
        if count == universe_count(size) and type(start) is int and 1 <= start <= 64000 - count:
            return size, start
    raise ValueError("Invalid or unsupported panel range")


def identify_frame(side="both"):
    """Portrait pair with independent orientation marks on each tile."""
    image = Image.new("RGB", STACK)
    draw = ImageDraw.Draw(image)
    tiles = (
        ("left", 0, (255, 0, 0), (4, 12, 20, 4, 4, 4, 31)),
        ("right", 32, (0, 255, 0), (14, 17, 1, 2, 4, 8, 31)),
    )
    for name, x, color, digit in tiles:
        if side not in ("both", name):
            continue
        draw.rectangle((x+1, 1, x+30, 62), outline=color)
        draw.polygon([(x+15, 4), (x+8, 11), (x+13, 11), (x+13, 16),
                      (x+17, 16), (x+17, 11), (x+22, 11)], fill="white")
        for y, row in enumerate(digit):
            for i in range(5):
                if row & (16 >> i):
                    draw.rectangle((x+6+i*4, 22+y*4, x+9+i*4, 25+y*4), fill=color)
        draw.rectangle((x+4, 56, x+27, 58), fill="blue")
    return image


def ramp_frame(index):
    """Increase speed in exact steps, then retrace the path in reverse."""
    leg, tick = divmod(index, RAMP_LEG)
    stage, step = divmod(tick, STAGE_SECONDS * TIMING_FPS)
    speed = RAMP_SPEEDS[stage]
    distance = sum(RAMP_SPEEDS[:stage]) * STAGE_SECONDS + step * speed // TIMING_FPS
    if leg % 2:
        distance = sum(RAMP_SPEEDS) * STAGE_SECONDS - distance
    x = (16 + distance) % SIZE[0]
    image = Image.new("RGB", SIZE)
    draw = ImageDraw.Draw(image)
    draw.text((0, -1), str(speed), "#44dcff")
    draw.line((x, 10, x, 26), "white")
    draw.line((32, 0, 32, 7), "white")
    draw.line((32, 29, 32, 31), "white")
    return image


def cadence_frame(index):
    """Same speed in both lanes, with one lane held for two frames per step."""
    image = Image.new("RGB", SIZE)
    draw = ImageDraw.Draw(image)
    swap = (index // (4 * TIMING_FPS)) % 2
    for lane in range(2):
        hold = 1 if lane == swap else 2
        x = (index // hold * hold) % SIZE[0]
        y = 16 * lane
        draw.line((x, y + 1, x, y + 10), "white")
        # Cyan identifies the 40 Hz lane. Amber identifies the 20 Hz lane.
        draw.line((29, y + 13, 34, y + 13), "#00ccff" if hold == 1 else "#ffa000")
    return image


def timing_frame(index):
    """The two heads move one column per frame even at the loop boundary."""
    image = Image.new("RGB", SIZE)
    draw = ImageDraw.Draw(image)
    for x in range(0, 64, 8):
        draw.line((x, 0, x, 31), "#18203c")
        for y in (0, 30):
            draw.line((x, y, x, y + 1), "#7281ad")
    for i, color in enumerate(("#ffb538", "#d2601d", "#943118", "#58150a")):
        x = (63 - index + i) % 64
        draw.line((x, 10, x, 21), color)
    for i, color in enumerate(("white", "#00e5ff", "#0084d6", "#00367b")):
        x = (index - i) % 64
        draw.line((x, 0, x, 31), color)
    # Universe 13 carries exactly the last eight pixels. Compare with the top.
    for y in (0, 31):
        draw.rectangle((56, y, 63, y), "#33143b")
        draw.point((56 + index % 8, y), "#ff60ef")
    return image


def alignment_frame(index):
    # Four 2-second phases at 40 fps. All rows carry exactly the same RGB data.
    phase, step = divmod(index, 2 * TIMING_FPS)
    offset = (0, step, 2 * TIMING_FPS, 2 * TIMING_FPS - step)[phase]
    image = Image.new("RGB", SIZE)
    draw = ImageDraw.Draw(image)
    for x, color in zip((7, 23, 39, 55), ("white", "red", "lime", "blue")):
        col = (x + offset) % 64
        draw.line((col, 0, col, 31), color)
    return image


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


def sync_packet(seq, cid, address):
    root = struct.pack("!HH12sHI16s", 16, 0, b"ASC-E1.17", 0x7021, 8, cid)
    return root + struct.pack("!HIBHH", 0x700b, 1, seq % 256, address, 0)


def packets(rgb, seq, cid, options=0, sync=0, start_universe=1):
    for offset in range(0, len(rgb), SLOTS):
        data = rgb[offset:offset + SLOTS]
        n = len(data)
        universe = start_universe + offset // SLOTS
        root = struct.pack("!HH12sHI16s", 16, 0, b"ASC-E1.17", 0x7000 | (110+n), 4, cid)
        framing = struct.pack("!HI64sBHBBH", 0x7000 | (88+n), 2, b"HUB75 animation",
                              100, sync, seq % 256, options, universe)
        dmp = struct.pack("!HBBHHHB", 0x7000 | (11+n), 2, 0xa1, 0, 1, n+1, 0)
        yield root + framing + dmp + data


def stream(target, frames, loops, fps=FPS, sync=SYNC, sync_delay_ms=0, unicast_sync=False, start_universe=1):
    cid = uuid.uuid4().bytes
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        sync_target = (target, 5568)
        if sync and not unicast_sync:
            # Route multicast synchronization over the same interface as the data.
            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as route:
                route.connect((target, 5568))
                local = socket.inet_aton(route.getsockname()[0])
            sock.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_IF, local)
            sync_target = (f"239.255.{sync >> 8}.{sync & 255}", 5568)

        def send(rgb, seq, options=0):
            for packet in packets(rgb, seq, cid, options, sync, start_universe):
                sock.sendto(packet, (target, 5568))
            if sync and not options:
                if sync_delay_ms:
                    time.sleep(sync_delay_ms / 1000)
                sock.sendto(sync_packet(seq, cid, sync), sync_target)

        deadline = time.monotonic()
        seq = 0
        late = 0
        try:
            for _ in range(loops):
                for rgb in frames:
                    send(rgb, seq)
                    seq += 1
                    deadline += 1 / fps
                    now = time.monotonic()
                    if now >= deadline:
                        late += 1
                        deadline = now + 1 / fps
                    time.sleep(deadline - now)
                print(f"Sent {seq} frames to {target}, {late} missed deadlines", flush=True)
        finally:
            black = bytes(len(frames[0]))
            for i in range(6):
                send(black, seq + i, 0 if i < 3 else 0x40)
                time.sleep(1 / fps)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--target", help="sACN unicast destination")
    parser.add_argument("--preview", type=Path, help="save an enlarged animated GIF")
    parser.add_argument("--loops", type=int, default=1)
    pattern = parser.add_mutually_exclusive_group()
    pattern.add_argument("--identify", choices=("both", "left", "right"),
                         help="label portrait panels on a 64x64 canvas for 15 seconds")
    pattern.add_argument("--ramp", action="store_true", help="0 to 120 pixels/s in both directions")
    pattern.add_argument("--cadence", action="store_true", help="compare 20 and 40 updates/s at equal speed")
    pattern.add_argument("--alignment", action="store_true", help="hold, move right, hold, move left")
    pattern.add_argument("--timing", action="store_true", help="64-frame timing sweep at 40 fps")
    parser.add_argument("--no-sync", action="store_true", help="publish on the last universe for comparison")
    parser.add_argument("--sync-delay-ms", type=float, default=0,
                        help="allow data packets to arrive before multicast sync")
    args = parser.parse_args()
    if not (args.target or args.preview) or args.loops < 1:
        parser.error("provide --target or --preview and a positive loop count")
    if args.identify:
        fps, count = 4, 60
        frames = [identify_frame(args.identify)] * count
    elif args.ramp:
        fps, render_frame, count = TIMING_FPS, ramp_frame, 2 * RAMP_LEG
    elif args.cadence:
        fps, render_frame, count = TIMING_FPS, cadence_frame, 8 * TIMING_FPS
    elif args.alignment:
        fps, render_frame, count = TIMING_FPS, alignment_frame, 8 * TIMING_FPS
    elif args.timing:
        fps, render_frame, count = TIMING_FPS, timing_frame, 64
    else:
        fps, render_frame, count = FPS, render, FRAMES
    if not 0 <= args.sync_delay_ms < 1000 / fps or (args.no_sync and args.sync_delay_ms):
        parser.error("sync delay must be nonnegative, shorter than a frame and used with sync")
    if not args.identify:
        frames = [render_frame(i) for i in range(count)]
    if args.preview:
        images = [f.resize((384, 6 * f.height), Image.Resampling.NEAREST) for f in frames]
        images[0].save(args.preview, save_all=True, append_images=images[1:],
                       duration=[10 * (round((i+1)*100/fps) - round(i*100/fps))
                                 for i in range(len(images))], loop=0, optimize=False)
    if args.target:
        rgb = [f.point(lambda v: round(v * 0.35)).tobytes() for f in frames]
        stream(args.target, rgb, args.loops, fps, 0 if args.no_sync else SYNC, args.sync_delay_ms)


if __name__ == "__main__":
    main()
