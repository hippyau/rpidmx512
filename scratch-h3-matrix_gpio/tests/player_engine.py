"""Clocked GStreamer playback and a bounded, direct sACN output worker."""
import socket
import threading
import time
import uuid

import gi
gi.require_version("Gst", "1.0")
gi.require_version("GstVideo", "1.0")
from gi.repository import Gst, GstVideo
from PIL import Image
from PyQt5.QtCore import QObject, QTimer, pyqtSignal

from animate import SIZE, SLOTS, SYNC, packets, sync_packet

Gst.init(None)
SYNC_DELAY = 0.008
BLACK = bytes(SIZE[0] * SIZE[1] * 3)


# Keep a small uncropped frame so changing the fit works even while paused.
SOURCE = (256, 128)
NO_CROP = (0, 0, 0, 0)  # Percent removed at left, top, right and bottom.
MODES = ("Default", "H fit", "V fit", "Scale")


def check_video_buffer(pad, info):
    """Drop decoder errors before videoconvert turns zero YUV into green."""
    buf = info.get_buffer()
    if not buf or not buf.get_size() or buf.has_flags(Gst.BufferFlags.CORRUPTED):
        return Gst.PadProbeReturn.DROP
    # VA-API can return an unflagged, zero-filled NV12 surface after a seek.
    # Only inspect the full frame if its first bytes are all zero. Real YUV
    # black has neutral chroma, while an all-zero RGB frame is valid black.
    if buf.get_size() >= 16 and buf.extract_dup(0, 16) == bytes(16):
        fmt = pad.get_current_caps().get_structure(0).get_string("format")
        video_format = GstVideo.VideoFormat.from_string(fmt)
        if GstVideo.VideoFormat.get_info(video_format).flags & GstVideo.VideoFormatFlags.YUV:
            size = buf.get_size()
            if buf.extract_dup(0, size).count(0) == size:
                return Gst.PadProbeReturn.DROP
    return Gst.PadProbeReturn.OK


def render_frame(image, ratio, mode, scale, crop=NO_CROP, rotation=0, panel_size=SIZE):
    """Crop first, fit in viewer coordinates, then undo the panel's physical rotation."""
    left, top, right, bottom = crop
    width, height = panel_size[::-1] if rotation else panel_size
    # GStreamer's pixel aspect describes the uncropped 2:1 intermediate.
    if crop != NO_CROP:
        # Exclude the trimmed pixels from the resampling filter at each edge.
        image = image.crop((round(image.width * left / 100), round(image.height * top / 100),
                            round(image.width * (100 - right) / 100), round(image.height * (100 - bottom) / 100)))
    ratio *= image.width * height / (image.height * width)
    w, h = width, height
    if mode == "Default":
        mode = "H fit" if ratio <= 1 else "V fit"
    if mode == "H fit":
        h /= ratio
    elif mode == "V fit":
        w *= ratio
    elif mode == "Scale":
        w *= scale / 100
        h *= scale / 100

    # Crop before resizing to bound the work even for extreme aspect ratios.
    x = max(0, (1 - width / w) * image.width / 2)
    y = max(0, (1 - height / h) * image.height / 2)
    size = (max(1, min(width, round(w))), max(1, min(height, round(h))))
    frame = image.resize(size, Image.Resampling.BILINEAR, box=(x, y, image.width - x, image.height - y))
    if size != (width, height):
        canvas = Image.new("RGB", (width, height))
        canvas.paste(frame, ((width - size[0]) // 2, (height - size[1]) // 2))
        frame = canvas
    if rotation:
        frame = frame.transpose(Image.Transpose.ROTATE_90 if rotation == 90 else Image.Transpose.ROTATE_270)
    return frame.tobytes()


class PanelOutput(threading.Thread):
    """Keep one pending frame. Slow network I/O must never stall local audio."""

    def __init__(self):
        super().__init__(name="HUB75 output", daemon=True)
        self.wake = threading.Event()
        self.target = None
        self.frame = None
        self.levels = None
        self.brightness(35)
        self.error = ""
        self.closed = False
        self.sent = 0
        self.start()

    def brightness(self, percent):
        self.levels = bytes(round(i * percent / 100) for i in range(256))
        self.wake.set()

    def update(self, frame):
        self.frame = frame
        self.wake.set()

    def close(self):
        self.closed = True
        self.wake.set()
        self.join(timeout=1)

    def run(self):
        cid = uuid.uuid4().bytes
        seq = 0
        active = None
        blank = BLACK
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
            sock.settimeout(0.04)

            def send(destination, frame, terminated=False):
                nonlocal seq
                host, first = destination
                addr = (host, 5568)
                sync = SYNC if first + (len(frame) - 1) // SLOTS < SYNC else 1
                seq = (seq + 1) % 256
                for packet in packets(frame, seq, cid, 0x40 if terminated else 0, sync, first):
                    sock.sendto(packet, addr)
                if not terminated:
                    time.sleep(SYNC_DELAY)
                    sock.sendto(sync_packet(seq, cid, sync), addr)

            while True:
                self.wake.wait(0.8 if active else None)
                self.wake.clear()
                closing = self.closed
                frame = self.frame
                target = self.target if frame is not None and not closing else None
                try:
                    if active and (active != target or len(frame) != len(blank)):
                        old, active = active, None
                        send(old, blank)
                        for _ in range(3):
                            send(old, blank, True)
                    if target:
                        if len(blank) != len(frame):
                            blank = bytes(len(frame))
                        active = target
                        send(target, frame.translate(self.levels))
                        self.sent += 1
                    self.error = ""
                except OSError as error:
                    self.error = str(error)
                if closing:
                    return


class Playback(QObject):
    frame_ready = pyqtSignal()
    ended = pyqtSignal()
    failed = pyqtSignal(str)

    def __init__(self):
        super().__init__()
        self.output = PanelOutput()
        self.render_lock = threading.Lock()
        self.source = None
        self.mode = "H fit"
        self.scale = 100
        self.crop = NO_CROP
        self.rotation = 0
        self.panel_size = SIZE
        self.pipeline = None
        self.paused = False
        self.volume = 0.5
        self.muted = False
        self.fps = 0
        self.timer = QTimer(self)
        self.timer.timeout.connect(self.poll)

    def load(self, path):
        self.stop(clear=False)
        # Both sinks share playbin's clock. Start the network transfer just
        # before presentation so the sync packet coincides with the audio.
        sink = Gst.parse_bin_from_description(
            'videorate drop-only=true max-rate=40 ! '
            'videoscale method=bilinear2 add-borders=false ! videoconvert name=to_rgb ! '
            # Leave pixel aspect unconstrained so videoscale preserves display aspect.
            f'video/x-raw,format=RGB,width={SOURCE[0]},height={SOURCE[1]} ! '
            'appsink name=matrix sync=true emit-signals=true max-buffers=1 drop=true '
            'enable-last-sample=false', True)
        raw = sink.get_by_name("to_rgb").get_static_pad("sink")
        raw.add_probe(Gst.PadProbeType.BUFFER, check_video_buffer)
        app = sink.get_by_name("matrix")
        app.connect("new-sample", self.sample, "pull-sample")
        app.connect("new-preroll", self.sample, "pull-preroll")
        pipeline = Gst.ElementFactory.make("playbin")
        pipeline.set_property("flags", pipeline.get_property("flags") & ~4)  # no subtitles
        pipeline.set_property("video-sink", sink)
        pipeline.set_property("uri", path.resolve().as_uri())
        self.pipeline = pipeline
        self.set_audio(self.volume, self.muted)
        self.timer.start(40)
        pipeline.set_state(Gst.State.PLAYING)

    def sample(self, sink, action):
        sample = sink.emit(action)
        if sample is None:
            return Gst.FlowReturn.FLUSHING
        # playbin resets sink offsets during setup, so apply ours at preroll.
        if action == "pull-preroll":
            sink.set_property("ts-offset", -int(SYNC_DELAY * Gst.SECOND))
            if not self.paused:
                return Gst.FlowReturn.OK
        caps = sample.get_caps().get_structure(0)
        valid, num, den = caps.get_fraction("framerate")
        self.fps = num / den if valid and den else 0
        valid, num, den = caps.get_fraction("pixel-aspect-ratio")
        ratio = num / den if valid and num and den else 1
        pixels = sample.get_buffer().extract_dup(0, SOURCE[0] * SOURCE[1] * 3)
        image = Image.frombytes("RGB", SOURCE, pixels)
        with self.render_lock:
            self.source = (image, ratio)
            self.render()
        return Gst.FlowReturn.OK

    def set_framing(self, mode, scale, crop=NO_CROP, rotation=0, panel_size=SIZE):
        with self.render_lock:
            self.mode, self.scale = mode, scale
            self.crop, self.rotation = crop, rotation
            self.panel_size = panel_size
            if self.source:
                self.render()

    def render(self):
        self.output.update(render_frame(*self.source, self.mode, self.scale, self.crop, self.rotation, self.panel_size))
        self.frame_ready.emit()

    def poll(self):
        if not self.pipeline:
            return
        bus = self.pipeline.get_bus()
        while (message := bus.pop()) is not None:
            if message.type == Gst.MessageType.ERROR:
                error, _ = message.parse_error()
                self.stop()
                self.failed.emit(error.message)
                return
            if message.type == Gst.MessageType.EOS:
                self.ended.emit()
                return
            if message.type == Gst.MessageType.ASYNC_DONE and not self.pipeline.get_property("n-video"):
                self.stop()
                self.failed.emit("No decodable video track in this file.")
                return

    def set_audio(self, volume, muted):
        self.volume, self.muted = volume, muted
        if self.pipeline:
            self.pipeline.set_property("volume", volume)
            self.pipeline.set_property("mute", muted)

    def pause(self):
        if self.pipeline:
            self.paused = not self.paused
            self.pipeline.set_state(Gst.State.PAUSED if self.paused else Gst.State.PLAYING)

    def position(self):
        if not self.pipeline:
            return 0, 0
        ok, pos = self.pipeline.query_position(Gst.Format.TIME)
        known, duration = self.pipeline.query_duration(Gst.Format.TIME)
        return (max(0, pos) if ok else 0) / Gst.SECOND, (max(0, duration) if known else 0) / Gst.SECOND

    def seek(self, seconds):
        if self.pipeline:
            self.pipeline.seek_simple(Gst.Format.TIME, Gst.SeekFlags.FLUSH | Gst.SeekFlags.ACCURATE,
                                      int(seconds * Gst.SECOND))

    def stop(self, clear=True):
        self.timer.stop()
        if self.pipeline:
            self.pipeline.set_state(Gst.State.NULL)
            self.pipeline = None
        self.source = None
        self.paused = False
        self.fps = 0
        if clear:
            self.output.update(None)

    def close(self):
        self.stop()
        self.output.close()
