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
    Render();
}

void RgbPanelDmx::OnDataLoss(dmxnode::FailSafe mode) {
    // Discard any incomplete frame. Never merge failsafe white into live RGB.
    pending_ = false;
    memcpy(pixels_, last_, kBytes);
    if (mode == dmxnode::FailSafe::kHold) {
        state_ = State::Hold;
        return;
    }
    state_ = mode == dmxnode::FailSafe::kOn ? State::White : State::Blackout;
    Render();
}

void RgbPanelDmx::SetBrightness(uint8_t percent) {
    if (percent == 0 || percent > 100 || brightness_ == percent) return;
    brightness_ = percent;
    if (state_ != State::Waiting) Render();
}

void RgbPanelDmx::Render() {
    if (state_ == State::White || state_ == State::Blackout) {
        memset(output_, state_ == State::White ? 255 * brightness_ / 100 : 0, kBytes);
    } else if (brightness_ == 100) {
        memcpy(output_, last_, kBytes);
    } else {
        for (uint32_t i = 0; i < kBytes; ++i) {
            output_[i] = static_cast<uint8_t>(last_[i] * brightness_ / 100);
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
        case State::White: return "white";
    }
    return "unknown";
}

uint8_t RgbPanelDmx::GetPeak() const {
    return *std::max_element(output_, output_ + kBytes);
}
