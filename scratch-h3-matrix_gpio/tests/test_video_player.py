"""Headless desktop and sACN tests. No panel or sound output required."""
import os
from pathlib import Path
import shutil
import socket
import subprocess
import tempfile
import time
import unittest

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
from PyQt5.QtCore import Qt, QPoint
from PyQt5.QtTest import QTest
from video_player import QApplication, Player
from PIL import Image
from animate import SIZE, STACK, receiver_layout
from player_engine import BLACK, SOURCE, Gst, PanelOutput, check_video_buffer, render_frame


class DecoderTest(unittest.TestCase):
    def test_empty_surface_before_color_conversion(self):
        pipeline = Gst.parse_launch(
            "appsrc name=src format=time caps=video/x-raw,format=NV12,width=8,height=4,"
            "framerate=24/1,colorimetry=bt709 ! videoconvert name=convert ! "
            "video/x-raw,format=RGB ! appsink name=sink sync=false")
        src = pipeline.get_by_name("src")
        sink = pipeline.get_by_name("sink")
        pad = pipeline.get_by_name("convert").get_static_pad("sink")
        pad.add_probe(Gst.PadProbeType.BUFFER, check_video_buffer)
        pipeline.set_state(Gst.State.PLAYING)
        try:
            black = bytes(32) + bytes([128]) * 16
            green = bytes([173]) * 32 + bytes([42, 26]) * 8
            for index, data in enumerate((black, bytes(48), green, green)):
                buf = Gst.Buffer.new_wrapped(data)
                buf.pts = index * Gst.SECOND // 24
                if index == 2:
                    buf.set_flags(Gst.BufferFlags.CORRUPTED)
                self.assertEqual(src.emit("push-buffer", buf), Gst.FlowReturn.OK)
            src.emit("end-of-stream")
            first = sink.emit("try-pull-sample", Gst.SECOND)
            second = sink.emit("try-pull-sample", Gst.SECOND)
            self.assertEqual(first.get_buffer().pts, 0)
            self.assertEqual(second.get_buffer().pts, 3 * Gst.SECOND // 24)
            self.assertGreater(second.get_buffer().extract_dup(0, 3)[1], 240)
            self.assertIsNone(sink.emit("try-pull-sample", Gst.SECOND))
        finally:
            pipeline.set_state(Gst.State.NULL)


class FramingTest(unittest.TestCase):
    def test_centered_framing(self):
        white = Image.new("RGB", SOURCE, "white")

        def bounds(ratio, mode, scale=100):
            pixels = render_frame(white, ratio, mode, scale)
            return Image.frombytes("RGB", (64, 32), pixels).getbbox()

        full = (0, 0, 64, 32)
        for ratio in (0.5, 1, 2):
            self.assertEqual(bounds(ratio, "Default"), full)
            self.assertEqual(bounds(ratio, "Scale"), full)
            self.assertEqual(bounds(ratio, "Scale", 50), (16, 8, 48, 24))
        self.assertEqual(bounds(2, "H fit"), (0, 8, 64, 24))
        self.assertEqual(bounds(2, "V fit"), full)
        self.assertEqual(bounds(0.5, "V fit"), (16, 0, 48, 32))
        self.assertEqual(bounds(0.5, "H fit"), full)

    def test_zoom_crops_edges(self):
        image = Image.new("RGB", SOURCE, "red")
        w, h = SOURCE
        image.paste("black", (w//4, h//4, 3*w//4, 3*h//4))
        self.assertNotEqual(render_frame(image, 1, "Scale", 100), BLACK)
        self.assertEqual(render_frame(image, 1, "Scale", 300), BLACK)

    def test_crop_before_fit(self):
        image = Image.new("RGB", SOURCE, "red")
        image.paste("blue", (0, 0, SOURCE[0] // 2, SOURCE[1]))
        frame = render_frame(image, 1, "V fit", 100, (50, 0, 0, 0))
        output = Image.frombytes("RGB", (64, 32), frame)
        self.assertEqual(output.getbbox(), (16, 0, 48, 32))
        self.assertEqual(output.getpixel((16, 0)), (255, 0, 0))

    def test_portrait_wire_mapping(self):
        image = Image.new("RGB", SOURCE, "red")
        image.paste("blue", (0, SOURCE[1] // 2, SOURCE[0], SOURCE[1]))
        for rotation, left in ((90, (255, 0, 0)), (-90, (0, 0, 255))):
            frame = render_frame(image, 1, "Scale", 100, rotation=rotation)
            wire = Image.frombytes("RGB", (64, 32), frame)
            self.assertEqual(wire.getpixel((0, 0)), left)
            upright = wire.rotate(-rotation, expand=True)
            self.assertEqual(upright.size, (32, 64))
            self.assertEqual(upright.getpixel((0, 0)), (255, 0, 0))
            self.assertEqual(upright.getpixel((31, 63)), (0, 0, 255))
            fit = render_frame(image, 1, "H fit", 100, rotation=rotation)
            self.assertEqual(Image.frombytes("RGB", (64, 32), fit).getbbox(), (24, 0, 40, 32))


class OutputTest(unittest.TestCase):
    def test_active_receiver_range(self):
        self.assertEqual(receiver_layout(dict(start_universe=5, universe_count=13)), (SIZE, 5))
        self.assertEqual(receiver_layout(dict(start_universe=1, active_start_universe=63975,
                                              universe_count=25, panel_count=1, reboot_required=True)),
                         (STACK, 63975))
        for first, count in ((0, 25), (63976, 25), (63988, 13), (1, 26), (None, 13)):
            with self.assertRaises(ValueError):
                receiver_layout(dict(start_universe=first, universe_count=count))

    def test_stack_sync_and_disconnect(self):
        pixels = render_frame(Image.new("RGB", SOURCE, "red"), 1, "H fit", 100, panel_size=STACK)
        self.assertEqual(len(pixels), 12288)
        self.assertEqual(Image.frombytes("RGB", STACK, pixels).getbbox(), (0, 16, 64, 48))
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as receiver:
            receiver.bind(("127.0.0.4", 5568))
            receiver.settimeout(2)
            output = PanelOutput()
            output.brightness(100)
            try:
                output.target = ("127.0.0.4", 63975)
                output.update(pixels)
                data = [receiver.recv(1024) for _ in range(25)]
                self.assertEqual([int.from_bytes(p[113:115], "big") for p in data], list(range(63975, 64000)))
                self.assertEqual(len(data[-1]), 126 + 48)
                self.assertEqual(b"".join(p[126:] for p in data), pixels)
                self.assertEqual(int.from_bytes(receiver.recv(1024)[45:47], "big"), 1)
            finally:
                output.close()
            self.assertEqual(b"".join(receiver.recv(1024)[126:] for _ in range(25)), bytes(12288))
            self.assertEqual(len(receiver.recv(1024)), 49)
            for _ in range(75):
                self.assertEqual(receiver.recv(1024)[112], 0x40)

    def test_level_sync_and_disconnect(self):
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as receiver:
            receiver.bind(("127.0.0.3", 5568))
            receiver.settimeout(2)
            output = PanelOutput()
            output.brightness(50)
            try:
                output.target = ("127.0.0.3", 301)
                output.update(bytes([200]) * len(BLACK))
                frame = [receiver.recv(1024) for _ in range(13)]
                self.assertEqual([int.from_bytes(p[113:115], "big") for p in frame],
                                 list(range(301, 314)))
                self.assertEqual(b"".join(p[126:] for p in frame), bytes([100]) * len(BLACK))
                sync = receiver.recv(1024)
                self.assertEqual(len(sync), 49)
                self.assertEqual(sync[45:47], frame[0][109:111])
                self.assertEqual(sync[44], frame[0][111])
            finally:
                output.close()
            self.assertEqual(b"".join(receiver.recv(1024)[126:] for _ in range(13)), BLACK)
            self.assertEqual(len(receiver.recv(1024)), 49)
            for _ in range(3 * 13):
                self.assertEqual(receiver.recv(1024)[112], 0x40)


@unittest.skipUnless(shutil.which("ffmpeg"), "needs ffmpeg for a temporary video")
class PlayerTest(unittest.TestCase):
    def wait_for(self, predicate):
        deadline = time.monotonic() + 6
        while not predicate():
            self.assertLess(time.monotonic(), deadline, self.player.status.text())
            QTest.qWait(20)

    def test_detect_pair(self):
        self.app = QApplication.instance() or QApplication([])
        w = self.player = Player()
        self.addCleanup(w.close)
        w.send.setChecked(False)
        w.orientation.setCurrentIndex(1)
        for wiring in range(16):
            w.apply_layout(STACK, 7, {"panel_wiring": wiring})
            self.assertEqual(w.preview.panel_size, STACK)
            self.assertEqual(w.preview.rotation, 0)
            self.assertEqual(w.engine.rotation, 0)
            self.assertEqual(w.first.value(), 7)
            order = ("Left", "Right") if wiring >= 8 else ("Top", "Bottom")
            self.assertEqual(w.preview.order, order[::-1] if wiring % 2 else order)
            self.assertIn(" → ".join(w.preview.order), w.details.text())
        w.host.setText("192.168.1.100")
        self.assertFalse(w.preview.order)
        w.apply_layout(STACK, 1, {"panel_wiring": 8, "reboot_required": True})
        self.assertFalse(w.preview.order)
        w.apply_layout(SIZE, 1, {"panel_wiring": 8})
        self.assertFalse(w.preview.order)
        self.assertEqual(w.preview.panel_size, SIZE)

    def test_queue_and_transport(self):
        self.app = QApplication.instance() or QApplication([])
        with tempfile.TemporaryDirectory() as folder:
            clip = str(Path(folder) / "test.mp4")
            subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i",
                            "testsrc2=size=160x90:rate=24", "-t", "2", "-c:v", "mpeg4", clip],
                           check=True)
            w = self.player = Player()
            self.addCleanup(w.close)
            w.send.setChecked(False)
            w.add([clip, clip])
            w.play.click()
            self.wait_for(lambda: w.preview.frame and w.duration > 0)
            self.assertEqual(len(w.preview.frame), len(BLACK))
            w.play.click()
            self.assertTrue(w.engine.paused)
            w.engine.seek(1.5)
            self.wait_for(lambda: abs(w.engine.position()[0] - 1.5) < 0.1)
            self.assertEqual(w.aspect.currentText(), "H fit")
            self.assertAlmostEqual(w.engine.source[1], 8/9)
            w.aspect.setCurrentText("V fit")
            self.assertEqual(w.preview.frame[:9], bytes(9))
            w.aspect.setCurrentText("Scale")
            w.scale.setValue(50)
            self.assertEqual(w.preview.frame[:8*64*3], bytes(8*64*3))
            self.assertTrue(w.engine.paused)
            w.show()
            w.crop_button.click()
            self.wait_for(lambda: not w.crop_view.bounds.isEmpty())
            r = w.crop_view.bounds
            QTest.mousePress(w.crop_view, Qt.LeftButton, pos=r.topLeft()+QPoint(10, 10))
            QTest.mouseRelease(w.crop_view, Qt.LeftButton, pos=r.center())
            self.assertAlmostEqual(w.engine.crop[2], 50, delta=1)
            w.edges[0].setValue(95)
            self.assertEqual(w.engine.crop[0]+w.engine.crop[2], 95)
            w.orientation.setCurrentIndex(1)
            self.assertEqual(w.preview.rotation, 90)
            self.assertEqual(w.preview.frame, w.engine.output.frame)
            self.assertEqual(len(w.preview.frame), len(BLACK))
            QTest.mouseDClick(w.crop_view, Qt.LeftButton, pos=r.center())
            self.assertEqual(w.engine.crop, (0, 0, 0, 0))
            self.assertTrue(w.engine.paused)
            w.orientation.setCurrentIndex(3)
            self.assertEqual(w.preview.panel_size, STACK)
            self.assertEqual(len(w.preview.frame), 12288)
            self.assertEqual(w.first.maximum(), 63975)
            w.orientation.setCurrentIndex(0)
            self.assertEqual(len(w.preview.frame), 6144)
            w.down.click()
            self.assertIs(w.current, w.queue.item(1))
            w.up.click()
            w.play.click()
            self.wait_for(lambda: w.current is w.queue.item(1))
            self.wait_for(lambda: w.current is None)
            self.assertIsNone(w.engine.output.frame)
            w.remove.click()
            self.assertEqual(w.queue.count(), 1)
            w.clear.click()
            self.assertEqual(w.queue.count(), 0)


if __name__ == "__main__":
    unittest.main()
