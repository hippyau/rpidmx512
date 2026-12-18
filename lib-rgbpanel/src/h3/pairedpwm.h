#pragma once

#include <algorithm>
#include <cstdint>

#include "rgbpanel.h"

namespace rgbpanel {
// One word clocks both halves of the panel. The scan loop consumes a row
// pair at a time, with consecutive columns within each PWM level.
template <unsigned R1, unsigned G1, unsigned B1, unsigned R2, unsigned G2, unsigned B2>
inline void EncodeFrame(uint32_t* output, const uint8_t* rgb, uint32_t columns, uint32_t rows, const uint8_t* pwm) {
    const auto pairs = rows / 2;
    const auto* lower = rgb + 3 * columns * pairs;
    for (uint32_t row = 0; row < pairs; ++row) {
        for (uint32_t x = 0; x < columns; ++x, rgb += 3, lower += 3) {
            const auto r1 = pwm[rgb[0]], g1 = pwm[rgb[1]], b1 = pwm[rgb[2]];
            const auto r2 = pwm[lower[0]], g2 = pwm[lower[1]], b2 = pwm[lower[2]];
            const uint32_t end = std::max({r1, g1, b1, r2, g2, b2});
            uint32_t level = 0;
            for (; level < end; ++level) {
                output[level * columns + x] =
                    ((level < r1) ? 1U << R1 : 0U) | ((level < g1) ? 1U << G1 : 0U) |
                    ((level < b1) ? 1U << B1 : 0U) | ((level < r2) ? 1U << R2 : 0U) |
                    ((level < g2) ? 1U << G2 : 0U) | ((level < b2) ? 1U << B2 : 0U);
            }
            for (; level < kPwmWidth; ++level) {
                output[level * columns + x] = 0;
            }
        }
        output += columns * kPwmWidth;
    }
}
} // namespace rgbpanel
