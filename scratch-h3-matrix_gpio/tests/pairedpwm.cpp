// Verify every scan word against the original two-pass SetPixel layout.
#include <array>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <random>
#include <vector>

#include "pairedpwm.h"

namespace {
#ifdef TEST_STACK
constexpr unsigned kColumns = 128;
#else
constexpr unsigned kColumns = 64;
#endif
constexpr unsigned kRows = 32, kPairs = kColumns * kRows / 2;
using Frame = std::array<uint8_t, kPairs * 6>;
using Buffer = std::vector<uint32_t>;
std::array<uint8_t, 256> pwm;

void Reference(Buffer& output, const Frame& frame) {
    constexpr unsigned pins[] = {13, 14, 15, 16, 18, 19};
    for (unsigned pixel = 0; pixel < kPairs * 2; ++pixel) {
        const auto half = pixel / kPairs;
        const auto* pin = &pins[half * 3];
        const auto mask = (1U << pin[0]) | (1U << pin[1]) | (1U << pin[2]);
        const auto base = (pixel % kPairs / kColumns) * kColumns * rgbpanel::kPwmWidth + pixel % kColumns;
        for (unsigned level = 0; level < rgbpanel::kPwmWidth; ++level) {
            auto& value = output[base + level * kColumns];
            value &= ~mask;
            for (unsigned channel = 0; channel < 3; ++channel) {
                if (pwm[frame[3 * pixel + channel]] > level) value |= 1U << pin[channel];
            }
        }
    }
}

void Paired(Buffer& output, const Frame& frame) {
    rgbpanel::EncodeFrame<13, 14, 15, 16, 18, 19>(output.data(), frame.data(), kColumns, kRows, pwm.data());
}
} // namespace

int main(int argc, char**) {
    for (unsigned i = 0; i < pwm.size(); ++i) pwm[i] = i * rgbpanel::kPwmWidth / 255;
    for (auto threshold : pwm) {
        unsigned lit = 0;
        for (auto level : rgbpanel::kScanLevels) lit += level < threshold;
        assert(lit == threshold);
    }
    Buffer expected(kPairs * rgbpanel::kPwmWidth);
    Buffer actual(expected.size(), ~0U);
    Frame frame{};
    std::mt19937 random(2026);
    for (unsigned n = 0; n < 20; ++n) {
        if (n < 2) frame.fill(n == 0 ? 255 : 0);
        else for (auto& channel : frame) channel = static_cast<uint8_t>(random());
        Reference(expected, frame);
        Paired(actual, frame);
        assert(actual == expected);
        constexpr uint32_t oe = 1U << 7;
        rgbpanel::EncodeFrame<13, 14, 15, 16, 18, 19>(
            actual.data(), frame.data(), kColumns, kRows, pwm.data(), oe);
        for (unsigned i = 0; i < actual.size(); ++i) {
            const auto blank = (i % kColumns) >= kColumns / 2 ? oe : 0;
            assert(actual[i] == (expected[i] | blank));
        }
    }

    if (argc > 1) {
        for (auto encode : {Reference, Paired}) {
            const auto start = std::chrono::steady_clock::now();
            for (unsigned i = 0; i < 500; ++i) encode(actual, frame);
            const auto elapsed = std::chrono::steady_clock::now() - start;
            printf("%s %.1f us/frame\n", encode == Reference ? "Reference" : "Paired",
                   std::chrono::duration<double, std::micro>(elapsed).count() / 500);
        }
    }
}
