#pragma once

#include <arm_neon.h>
#include "pairedpwm.h"

namespace rgbpanel {
// PA7 (OE) through PA19 (B2) fit in a halfword. The scan core restores
// the pin positions with the shifted operand of the GPIO OR instruction.
inline constexpr unsigned kPinShift = 7;

template <unsigned R1, unsigned G1, unsigned B1, unsigned R2, unsigned G2, unsigned B2>
// GCC's automatic vectorization expands the six indexed byte lookups
// into lane shuffles. Only vectorize the actual PWM comparisons.
[[gnu::optimize("O3", "no-tree-vectorize")]] inline void EncodePacked(uint16_t* output, const uint8_t* rgb, unsigned columns, unsigned rows,
                         const uint8_t* pwm, bool halfDuty) {
    static_assert(std::min({R1, G1, B1, R2, G2, B2}) > kPinShift);
    static_assert(std::max({R1, G1, B1, R2, G2, B2}) < kPinShift + 16);
    // Full-frame H3 path only. Both supported row widths have a multiple
    // of eight columns on either side of the half-duty boundary.
    assert(columns == 64 || columns == 128);
    const auto pairs = rows / 2;
    const auto* lower = rgb + 3 * columns * pairs;
    alignas(16) uint16_t thresholds[6][128];
    for (unsigned row = 0; row < pairs; ++row) {
        for (unsigned x = 0; x < columns; ++x, rgb += 3, lower += 3) {
            for (unsigned c = 0; c < 3; ++c) {
                thresholds[c][x] = pwm[rgb[c]];
                thresholds[c + 3][x] = pwm[lower[c]];
            }
        }
        // Write a full contiguous scan line at a time. Thresholds for
        // this pair of rows stay in L1 for all 84 passes.
        for (unsigned level = 0; level < kPwmWidth; ++level) {
            const auto l = vdupq_n_u16(static_cast<uint16_t>(level));
            for (unsigned x = 0; x < columns; x += 8) {
                auto pins = vdupq_n_u16(halfDuty && x >= columns / 2 ? 1 : 0);
                const auto add = [&](unsigned channel, unsigned pin) __attribute__((always_inline)) {
                    const auto on = vcgtq_u16(vld1q_u16(&thresholds[channel][x]), l);
                    pins = vbslq_u16(vdupq_n_u16(static_cast<uint16_t>(1U << (pin - kPinShift))), on, pins);
                };
                add(0, R1);
                add(1, G1);
                add(2, B1);
                add(3, R2);
                add(4, G2);
                add(5, B2);
                vst1q_u16(output, pins);
                output += 8;
            }
        }
    }
}
} // namespace rgbpanel
