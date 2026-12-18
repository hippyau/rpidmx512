import unittest

from animate import (SYNC, identify_frame, alignment_frame, cadence_frame, packets, ramp_frame,
                     render, sync_packet, timing_frame)


class AnimationTest(unittest.TestCase):
    def test_identify(self):
        both = identify_frame()
        self.assertEqual(both.size, (64, 64))
        self.assertEqual(both.getpixel((1, 1)), (255, 0, 0))
        self.assertEqual(both.getpixel((33, 1)), (0, 255, 0))
        for side, x in (("left", 0), ("right", 32)):
            single = identify_frame(side)
            area = (x, 0, x + 32, 64)
            self.assertEqual(single.crop(area).tobytes(), both.crop(area).tobytes())
            self.assertIsNone(single.crop((32-x, 0, 64-x, 64)).getbbox())

    def test_ramp(self):
        start = 16
        for leg, direction in enumerate((1, -1)):
            for stage, speed in enumerate((0, 10, 20, 40, 80, 120, 0)):
                for step in range(120):
                    frame = ramp_frame(leg * 840 + stage * 120 + step)
                    x = (start + direction * (step * speed // 40)) % 64
                    row = bytes(x * 3) + bytes([255] * 3) + bytes((63 - x) * 3)
                    self.assertEqual(frame.crop((0, 10, 64, 27)).tobytes(), row * 17)
                start += direction * 3 * speed

    def test_cadence(self):
        for i in range(320):
            frame = cadence_frame(i)
            for lane in range(2):
                hold = 1 if lane == i // 160 else 2
                x = i // hold * hold % 64
                self.assertEqual(frame.getpixel((x, 16 * lane + 5)), (255, 255, 255))

    def test_sync(self):
        cid = bytes(range(16))
        data = list(packets(timing_frame(1).tobytes(), 257, cid, sync=SYNC))
        for packet in data:
            self.assertEqual(packet[22:38], cid)
            self.assertEqual(packet[109:113], bytes([249, 255, 1, 0]))
        sync = sync_packet(257, cid, SYNC)
        self.assertEqual(len(sync), 49)
        self.assertEqual(sync[:16], data[0][:16])
        self.assertEqual(sync[16:22], bytes.fromhex("7021 00000008"))
        self.assertEqual(sync[22:38], cid)
        self.assertEqual(sync[38:], bytes.fromhex("700b 00000001 01 f9ff 0000"))

    def test_alignment(self):
        for i in range(320):
            frame = alignment_frame(i)
            row = frame.crop((0, 0, 64, 1)).tobytes()
            self.assertEqual(frame.tobytes(), row * 32)
            shift = min(max(i - 80, 0), 80, 320 - i)
            self.assertEqual(frame.getpixel(((7 + shift) % 64, 0)), (255, 255, 255))

    def test_sweep(self):
        for index in range(65):
            frame = timing_frame(index)
            for row in range(1, 31):
                self.assertEqual(frame.getpixel((index % 64, row)), (255, 255, 255))
            marker = 56 + index % 8
            self.assertEqual(frame.getpixel((marker, 0)), frame.getpixel((marker, 31)))

    def test_mapping_and_sequence_wrap(self):
        for seq in (0, 49, 150, 255, 256, 299):
            rgb = render(seq).tobytes()
            frame = list(packets(rgb, seq, bytes(16)))
            self.assertEqual([len(p) for p in frame], [636] * 12 + [150])
            self.assertEqual(b"".join(p[126:] for p in frame), rgb)
            for universe, packet in enumerate(frame, 1):
                self.assertEqual(packet[111:115], bytes([seq % 256, 0, 0, universe]))
                self.assertEqual(packet[125], 0)
                self.assertEqual(int.from_bytes(packet[123:125], "big"), len(packet) - 125)
                for offset in (16, 38, 115):
                    length = int.from_bytes(packet[offset:offset + 2], "big")
                    self.assertEqual(length, 0x7000 + len(packet) - offset)


if __name__ == "__main__":
    unittest.main()
