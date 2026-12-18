// Freestanding executable for qemu-arm. No ARM Linux sysroot required.
#include "packedpwm.h"

namespace {
constexpr unsigned maxWords = 128 * 16 * rgbpanel::kPwmWidth;
alignas(64) uint32_t reference[maxWords];
alignas(64) uint16_t packed[maxWords + 1];
uint8_t frame[128 * 32 * 3];
uint8_t table[256];
}

extern "C" int verify() {
    for (unsigned n = 0; n < 256; ++n) table[n] = n * rgbpanel::kPwmWidth / 255;
    uint32_t seed = 1234;
    for (unsigned columns : {64U, 128U}) {
        const auto words = columns * 16 * rgbpanel::kPwmWidth;
        for (unsigned trial = 0; trial < 10; ++trial) {
            for (auto& value : frame) {
                seed = seed * 1664525U + 1013904223U;
                value = trial < 2 ? trial * 255 : trial == 2 ? seed & 255 : seed >> 24;
            }
            for (bool half : {false, true}) {
                packed[words] = 0xbeef;
                rgbpanel::EncodeFrame<13,14,15,16,18,19>(reference, frame, columns, 32, table, half ? 128 : 0);
                rgbpanel::EncodePacked<13,14,15,16,18,19>(packed, frame, columns, 32, table, half);
                if (packed[words] != 0xbeef) return 2;
                for (unsigned i = 0; i < words; ++i) {
                    if (reference[i] != (static_cast<uint32_t>(packed[i]) << rgbpanel::kPinShift)) return 1;
                }
            }
        }
    }
    return 0;
}

// Linux ARM EABI exit with verify's result.
asm(".global _start\n_start:\n bl verify\n mov r7, #1\n svc #0");
