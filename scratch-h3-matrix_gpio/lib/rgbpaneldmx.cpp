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
    if (port >= kUniverses || data == nullptr || length < 3) {
        return;
    }

    constexpr uint32_t kPortBytes = kPixelsPerUniverse * 3;
    const auto offset = port * kPortBytes;
    const auto count = std::min({length, kPortBytes, kBytes - offset});
    memcpy(pixels_ + offset, data, count - count % 3);

    pending_ = true;
    if (publish && port == kUniverses - 1) {
        Sync();
    }
}

void RgbPanelDmx::Sync() {
    if (!pending_) return; // Late sync packets must not cancel failsafe.
    pending_ = false;
    memcpy(last_, pixels_, kBytes);
    state_ = State::Live;
    if (pattern_ == Pattern::Off) Render();
}

void RgbPanelDmx::OnDataLoss(dmxnode::FailSafe mode) {
    // Discard any incomplete frame.
    pending_ = false;
    memcpy(pixels_, last_, kBytes);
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

uint8_t DecodeGain(uint8_t stored) {
    return stored >= 1 && stored <= 101 ? stored - 1 : 100;
}
} // namespace

void RgbPanelDmx::SetCalibration(const common::store::RgbPanel& settings, bool preview) {
    Calibration next;
    if (settings.brightness >= 1 && settings.brightness <= 100) next.brightness = settings.brightness;
    if (settings.gamma_tenths >= 10 && settings.gamma_tenths <= 30) next.gamma_tenths = settings.gamma_tenths;
    next.gain[0] = DecodeGain(settings.red_gain);
    next.gain[1] = DecodeGain(settings.green_gain);
    next.gain[2] = DecodeGain(settings.blue_gain);
    if (!preview) saved_ = next;
    if (next == calibration_) return;

    calibration_ = next;
    linear_full_ = next == Calibration{};
    const auto& curve = kGamma[next.gamma_tenths - 10];
    for (unsigned c = 0; c < 3; ++c) {
        for (unsigned x = 0; x < 256; ++x) {
            lut_[c][x] = static_cast<uint8_t>(curve[x] * next.gain[c] * next.brightness / 10000);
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
    for (unsigned y = 0; y < kRows; ++y) {
        for (unsigned x = 0; x < kColumns; ++x) {
            unsigned mask = 7; // RGB bits, from most to least significant
            uint8_t level = 255;
            switch (pattern_) {
                case Pattern::Bars: mask = 7 - x / 8; break;
                case Pattern::Ramps:
                    mask = y < 24 ? 4U >> (y / 8) : 7;
                    [[fallthrough]];
                case Pattern::Grey: level = static_cast<uint8_t>(x * 255 / (kColumns - 1)); break;
                case Pattern::Grid:
                    if (x == 0 || x == kColumns - 1 || y == 0 || y == kRows - 1) mask = 6;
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

void RgbPanelDmx::Render() {
    const uint8_t* source = last_;
    if (pattern_ != Pattern::Off) {
        DrawPattern();
        source = output_;
    } else if (state_ == State::Blackout || state_ == State::Waiting) {
        memset(output_, 0, kBytes);
        source = output_;
    }
    if (linear_full_) {
        if (source != output_) memcpy(output_, source, kBytes);
    } else {
        for (uint32_t i = 0; i < kBytes; i += 3) {
            for (unsigned c = 0; c < 3; ++c) {
                output_[i + c] = lut_[c][source[i + c]];
            }
        }
    }
    SetFrame(output_);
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

uint8_t RgbPanelDmx::GetPeak() const {
    return *std::max_element(output_, output_ + kBytes);
}
