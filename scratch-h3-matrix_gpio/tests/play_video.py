"""Play a local video on a single or stacked HUB75 receiver using synchronized sACN."""
import argparse
import http.client
import json
from fractions import Fraction
from pathlib import Path
import subprocess

from animate import SIZE, STACK, SYNC, receiver_layout, stream, universe_count


def detect(target):
    connection = http.client.HTTPConnection(target, timeout=1.5)
    try:
        connection.request("GET", "/json/config/e131")
        response = connection.getresponse()
        if response.status != 200:
            raise ValueError("No receiver configuration")
        return receiver_layout(json.loads(response.read(4096)))
    finally:
        connection.close()


def decode(path, start, seconds, panel_size=SIZE):
    rate = subprocess.check_output([
        "ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries",
        "stream=avg_frame_rate", "-of", "csv=p=0", str(path)], text=True)
    fps = min(Fraction(rate.strip()), Fraction(40))
    if fps <= 0:
        raise ValueError("Video has no usable frame rate")
    width, height = panel_size
    filters = (f"fps={fps},scale={width}:{height}:force_original_aspect_ratio=increase:"
               f"flags=area,crop={width}:{height},format=rgb24")
    # Decode before playback so video decoding cannot stall the network sender.
    raw = subprocess.check_output([
        "ffmpeg", "-nostdin", "-v", "error", "-ss", str(start), "-i", str(path),
        "-t", str(seconds), "-map", "0:v:0", "-vf", filters, "-f", "rawvideo", "-"])
    size = width * height * 3
    if not raw or len(raw) % size:
        raise ValueError("No complete video frames in the selected interval")
    levels = bytes(round(v * 0.35) for v in range(256))
    return float(fps), [raw[i:i+size].translate(levels) for i in range(0, len(raw), size)]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("video", type=Path)
    parser.add_argument("--target", required=True)
    parser.add_argument("--start", type=float, default=0, help="start time in seconds")
    parser.add_argument("--seconds", type=float, default=60, help="duration to play")
    parser.add_argument("--panels", type=int, choices=(1, 2), help="override detection (default start universe 1)")
    parser.add_argument("--universe", type=int, help="override the first sACN universe")
    args = parser.parse_args()
    if args.start < 0 or args.seconds <= 0:
        parser.error("start must be nonnegative and seconds must be positive")
    if args.panels:
        panel_size, first = (STACK if args.panels == 2 else SIZE), 1
    else:
        try:
            panel_size, first = detect(args.target)
        except (OSError, ValueError, http.client.HTTPException):
            print("Detection unavailable. Using one panel starting at universe 1.", flush=True)
            panel_size, first = SIZE, 1
    if args.universe is not None:
        first = args.universe
    last = first + universe_count(panel_size) - 1
    if first < 1 or last > 63999:
        parser.error("universe range must be within 1–63999")
    fps, frames = decode(args.video.resolve(), args.start, args.seconds, panel_size)
    print(f"Playing {len(frames)} frames at {fps:g} fps on {args.target} "
          f"({panel_size[0]}×{panel_size[1]}, universes {first}–{last})", flush=True)
    stream(args.target, frames, 1, fps, sync=SYNC if last < SYNC else 1,
           sync_delay_ms=8, unicast_sync=True, start_universe=first)


if __name__ == "__main__":
    main()
