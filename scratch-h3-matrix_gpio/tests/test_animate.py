import unittest

from animate import packets, render


class AnimationTest(unittest.TestCase):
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
