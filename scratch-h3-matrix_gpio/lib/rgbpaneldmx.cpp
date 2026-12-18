/**
 * @file rgbpaneldmx.cpp
 *
 */
/* Copyright (C) 2020 by Arjan van Vught mailto:info@orangepi-dmx.nl
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

#include <algorithm>
#include <array>
#include <cstring>

#include "rgbpaneldmx.h"

void RgbPanelDmx::Update(uint32_t port, const uint8_t* data, uint32_t length, bool publish) {
    if (port >= universes_ || data == nullptr || length < 3) {
        return;
    }

    constexpr uint32_t kPortBytes = kPixelsPerUniverse * 3;
    const auto offset = port * kPortBytes;
    const auto count = std::min({length, kPortBytes, bytes_ - offset});
    memcpy(pixels_ + offset, data, count - count % 3);

    static_assert(kDoubleUniverses < 32);
    received_ |= 1U << port;
    if (publish && port == universes_ - 1) {
        Sync();
    }
}

void RgbPanelDmx::Sync() {
    if (!received_) return; // Late sync packets must not cancel failsafe.
    // Partial updates are valid for delta senders. Count them so the
    // full-frame player can distinguish missing universes from overload.
    if (received_ != (1U << universes_) - 1) ++partial_count_;
    received_ = 0;
    memcpy(last_, pixels_, bytes_);
    state_ = State::Live;
    if (pattern_ == Pattern::Off) Render();
}

void RgbPanelDmx::OnDataLoss(dmxnode::FailSafe mode) {
    // Discard any incomplete frame.
    received_ = 0;
    memcpy(pixels_, last_, bytes_);
    if (mode == dmxnode::FailSafe::kHold) {
        state_ = State::Hold;
        return;
    }
    state_ = State::Blackout;
    if (pattern_ == Pattern::Off) Render();
}

namespace {
// Generate the curves at compile time. The bare-metal target does not link libm.
constexpr auto kGamma = [] {
    std::array<std::array<uint8_t, 256>, 21> curves{};
    for (unsigned i = 0; i < curves.size(); ++i) {
        for (unsigned x = 0; x < 256; ++x) {
            curves[i][x] = static_cast<uint8_t>(255 * __builtin_pow(x / 255.0, (10 + i) / 10.0) + 0.5);
        }
    }
    return curves;
}();

// Keep the legacy curve exactly intact for comparison. Round the
// experimental correction only once, directly to a count of PWM slots.
constexpr auto kFineGamma = [] {
    std::array<std::array<uint16_t, 256>, 21> curves{};
    for (unsigned i = 0; i < curves.size(); ++i) {
        for (unsigned x = 0; x < 256; ++x) {
            curves[i][x] = static_cast<uint16_t>(65535 * __builtin_pow(x / 255.0, (10 + i) / 10.0) + 0.5);
        }
    }
    return curves;
}();

uint8_t HalfDutyCode(uint16_t curve, unsigned scale) {
    constexpr auto width = rgbpanel::kPwmWidth;
    constexpr uint64_t divisor = 65535ULL * 500000;
    const auto steps = (static_cast<uint64_t>(curve) * scale * width + divisor / 2) / divisor;
    // Choose the lowest 8-bit code that the existing encoder maps to steps.
    return static_cast<uint8_t>((steps * 255 + width - 1) / width);
}

uint16_t WithDigit(unsigned base, unsigned digit, unsigned maximum) {
    return static_cast<uint16_t>(base * 10 + (digit < 10 && base < maximum ? digit : 0));
}

uint16_t DecodeGain(uint8_t stored, uint8_t digit) {
    return stored >= 1 && stored <= 101 ? WithDigit(stored - 1U, digit, 100) : 1000;
}

template <typename Settings>
RgbPanelDmx::Calibration DecodeCalibration(const Settings& settings, const common::store::PanelDigits& digits) {
    RgbPanelDmx::Calibration next;
    if (settings.brightness >= 1 && settings.brightness <= 100)
        next.brightness_tenths = WithDigit(settings.brightness, digits.brightness, 100);
    if (settings.gamma_tenths >= 10 && settings.gamma_tenths <= 30)
        next.gamma_hundredths = WithDigit(settings.gamma_tenths, digits.gamma_tenths, 30);
    next.gain_tenths[0] = DecodeGain(settings.red_gain, digits.red_gain);
    next.gain_tenths[1] = DecodeGain(settings.green_gain, digits.green_gain);
    next.gain_tenths[2] = DecodeGain(settings.blue_gain, digits.blue_gain);
    return next;
}
} // namespace

void RgbPanelDmx::SetCalibration(const common::store::RgbPanel& settings, bool preview,
                                 const common::store::PanelMatch& match,
                                 const common::store::PanelFractions& fractions) {
    Profiles next;
    next.independent = GetChain() == 2 && match.independent == 1;
    next.panels[0] = DecodeCalibration(settings, fractions.first);
    next.panels[1] = next.independent ? DecodeCalibration(match, fractions.second) : next.panels[0];
    if (!preview) saved_ = next;
    if (next == calibration_) return;

    calibration_ = next;
    RebuildTables();
}

void RgbPanelDmx::SetPrecision(bool enabled) {
    if (enabled == precision_) return;
    precision_ = enabled;
    RebuildTables();
}

void RgbPanelDmx::RebuildTables() {
    // OE is shared by both tiles. Refuse half duty if either needs
    // more than half of full output, instead of clipping highlights.
    if (GetChain() != 2) precision_ = false;
    for (const auto& profile : calibration_.panels) {
        for (auto gain : profile.gain_tenths) {
            if (gain * profile.brightness_tenths > 500000) precision_ = false;
        }
    }
    linear_full_ = true;
    for (unsigned index = 0; index < GetChain(); ++index) {
        const auto& profile = calibration_.panels[index];
        linear_full_ &= profile == Calibration{};
        // Interpolate between adjacent 16-bit curves when setting the LUT.
        // No floating point or extra per-pixel work in the scan loop.
        const unsigned lower = profile.gamma_hundredths / 10U - 10U;
        const unsigned weight = profile.gamma_hundredths % 10U;
        for (unsigned x = 0; x < 256; ++x) {
            unsigned curve = kFineGamma[lower][x];
            if (weight != 0)
                curve = (curve * (10 - weight) + kFineGamma[lower + 1][x] * weight + 5) / 10;
            const unsigned code = weight == 0 ? kGamma[lower][x] : (curve + 128) / 257;
            for (unsigned c = 0; c < 3; ++c) {
                const auto scale = static_cast<unsigned>(profile.gain_tenths[c]) * profile.brightness_tenths;
                lut_[index][c][x] = precision_
                    ? HalfDutyCode(static_cast<uint16_t>(curve), scale)
                    : static_cast<uint8_t>(code * scale / 1000000);
            }
        }
    }
    if (state_ != State::Waiting || pattern_ != Pattern::Off) Render();
}

void RgbPanelDmx::SetPattern(std::string_view name) {
    for (unsigned i = 0; i < static_cast<unsigned>(Pattern::Count); ++i) {
        if (name != kNames[i]) continue;
        const auto pattern = static_cast<Pattern>(i);
        if (pattern == pattern_) return;
        pattern_ = pattern;
        column_ = 0;
        last_step_ = 0;
        Render();
        return;
    }
}

void RgbPanelDmx::RunPattern(uint32_t now) {
    if (pattern_ != Pattern::Sweep) return;
    if (last_step_ == 0) last_step_ = now;
    const auto steps = (now - last_step_) / 25; // One column per frame at 40 fps.
    if (!steps) return;
    last_step_ += steps * 25;
    column_ = (column_ + steps) % kColumns;
    Render();
}

// Draw directly into the display buffer. Keep incoming and held RGB untouched.
void RgbPanelDmx::DrawPattern() {
    auto* dest = output_;
    for (unsigned y = 0; y < height_; ++y) {
        for (unsigned x = 0; x < kColumns; ++x) {
            unsigned mask = 7; // RGB bits, from most to least significant
            uint8_t level = 255;
            switch (pattern_) {
                // Neutral input before the per-panel correction tables.
                case Pattern::Grey25: level = 64; break;
                case Pattern::Grey50: level = 128; break;
                case Pattern::Grey75: level = 191; break;
                case Pattern::Match: {
                    // Equal input on both sides of the seam, including midtones.
                    constexpr uint8_t levels[] = {48, 96, 144, 192, 255, 192, 192, 192};
                    const unsigned band = ((wiring_ & 8U) ? y : x) / 8;
                    level = levels[band];
                    if (band >= 5) mask = 4U >> (band - 5);
                    break;
                }
                case Pattern::Bars: mask = 7 - x / 8; break;
                case Pattern::Ramps:
                    mask = y < 3 * height_ / 4 ? 4U >> (4 * y / height_) : 7;
                    [[fallthrough]];
                case Pattern::Grey: level = static_cast<uint8_t>(x * 255 / (kColumns - 1)); break;
                case Pattern::Grid:
                    if (x == 0 || x == kColumns - 1 || y == 0 || y == height_ - 1) mask = 6;
                    else mask = (x % 8 == 0 || y % 8 == 0) ? 3 : 0;
                    break;
                case Pattern::Checker: mask = ((x ^ y) & 1) ? 0 : 7; break;
                case Pattern::Red: mask = 4; break;
                case Pattern::Green: mask = 2; break;
                case Pattern::Blue: mask = 1; break;
                case Pattern::Sweep: mask = x == column_ ? 7 : 0; break;
                default: mask = 0; break;
            }
            *dest++ = (mask & 4) ? level : 0;
            *dest++ = (mask & 2) ? level : 0;
            *dest++ = (mask & 1) ? level : 0;
        }
    }
}

void RgbPanelDmx::SetWiring(uint8_t wiring) {
    if (GetChain() != 2 || wiring > 15 || wiring == wiring_) return;
    wiring_ = wiring;
    if (state_ != State::Waiting || pattern_ != Pattern::Off) Render();
}

// The first 64 clocks travel to the far panel. The last 64 stay at the input.
// Convert the logical 64x64 image to 128x32 without changing the A-D scan.
void RgbPanelDmx::PackChain() {
    constexpr unsigned stride = kColumns * 3;
    for (unsigned tile = 0; tile < 2; ++tile) {
        const bool rotate = (wiring_ & (2U << tile)) != 0;
        const unsigned slot = tile == (wiring_ & 1U) ? 1 : 0;
        for (unsigned y = 0; y < kRows; ++y) {
            if (wiring_ & 8U) {
                // Portrait tiles, viewed from the front. A clockwise turn
                // maps the physical top row to the tile's rightmost column.
                const unsigned column = tile * kRows + (rotate ? y : kRows - 1 - y);
                auto* dest = scan_ + (2 * y + slot) * stride;
                for (unsigned x = 0; x < kColumns; ++x) {
                    const unsigned row = rotate ? kColumns - 1 - x : x;
                    memcpy(dest + 3 * x, output_ + row * stride + 3 * column, 3);
                }
                continue;
            }
            const auto* src = output_ + (tile * kRows + y) * stride;
            auto* dest = scan_ + (2 * (rotate ? kRows - 1 - y : y) + slot) * stride;
            if (!rotate) {
                memcpy(dest, src, stride);
            } else {
                for (unsigned x = 0; x < kColumns; ++x) {
                    memcpy(dest + 3 * (kColumns - 1 - x), src + 3 * x, 3);
                }
            }
        }
    }
}

void RgbPanelDmx::Render() {
    const uint8_t* source = last_;
    if (pattern_ != Pattern::Off) {
        DrawPattern();
        source = output_;
    } else if (state_ == State::Blackout || state_ == State::Waiting) {
        memset(output_, 0, bytes_);
        source = output_;
    }
    if (linear_full_) {
        if (source != output_) memcpy(output_, source, bytes_);
    } else {
        // The logical image alternates tiles every half-row in portrait
        // or every half-frame when stacked. Profiles follow cable order.
        const unsigned span = !IsIndependent() ? bytes_ : (wiring_ & 8U) ? kRows * 3 : bytes_ / 2;
        unsigned index = IsIndependent() ? wiring_ & 1U : 0;
        for (unsigned start = 0; start < bytes_; start += span, index ^= 1U) {
            const auto& table = lut_[index];
            for (unsigned i = start; i < start + span; i += 3) {
                for (unsigned c = 0; c < 3; ++c) output_[i + c] = table[c][source[i + c]];
            }
        }
    }
    if (GetChain() == 2) {
        PackChain();
        SetFrame(scan_, precision_);
    } else {
        SetFrame(output_);
    }
    Show();
}

const char* RgbPanelDmx::GetState() const {
    switch (state_) {
        case State::Waiting: return "waiting";
        case State::Live: return "live";
        case State::Hold: return "hold";
        case State::Blackout: return "blackout";
    }
    return "unknown";
}

uint8_t RgbPanelDmx::GetPeak(bool bottom_only) const {
    const auto offset = bottom_only && GetChain() == 2 ? bytes_ / 2 : 0U;
    const auto peak = *std::max_element(output_ + offset, output_ + bytes_);
    return precision_ ? peak / 2 : peak;
}
