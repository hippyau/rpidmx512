import unittest

from animate import SYNC, alignment_frame, packets, render, sync_packet, timing_frame


class AnimationTest(unittest.TestCase):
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
