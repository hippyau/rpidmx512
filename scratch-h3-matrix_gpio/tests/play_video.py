"""Play a local video on the 64x32 HUB75 receiver using synchronized sACN."""
import argparse
from fractions import Fraction
from pathlib import Path
import subprocess

from animate import SIZE, stream


def decode(path, start, seconds):
    rate = subprocess.check_output([
        "ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries",
        "stream=avg_frame_rate", "-of", "csv=p=0", str(path)], text=True)
    fps = min(Fraction(rate.strip()), Fraction(40))
    if fps <= 0:
        raise ValueError("Video has no usable frame rate")
    width, height = SIZE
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
    args = parser.parse_args()
    if args.start < 0 or args.seconds <= 0:
        parser.error("start must be nonnegative and seconds must be positive")
    fps, frames = decode(args.video.resolve(), args.start, args.seconds)
    print(f"Playing {len(frames)} frames at {fps:g} fps on {args.target}", flush=True)
    stream(args.target, frames, 1, fps, sync_delay_ms=8, unicast_sync=True)


if __name__ == "__main__":
    main()
