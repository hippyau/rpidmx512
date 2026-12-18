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

    constexpr uint32_t kBytes = kPixelsPerUniverse * 3;
    const auto offset = port * kBytes;
    const auto count = std::min({length, kBytes, kColumns * kRows * 3 - offset});
    memcpy(pixels_ + offset, data, count - count % 3);

    if (publish && port == kUniverses - 1) {
        Sync();
    }
}

void RgbPanelDmx::Sync() {
    // The refresh core swaps buffers asynchronously. Repaint the whole back
    // buffer so unchanged universes survive successive swaps.
    WaitForSwap();
    const auto* rgb = pixels_;
    for (uint32_t row = 0; row < kRows; ++row) {
        for (uint32_t col = 0; col < kColumns; ++col) {
            SetPixel(col, row, rgb[0], rgb[1], rgb[2]);
            rgb += 3;
        }
    }
    Show();
}

void RgbPanelDmx::Blackout(bool blackout) {
    if (blackout) {
        WaitForSwap();
        Cls();
        Show();
    } else {
        Sync();
    }
}

void RgbPanelDmx::FullOn() {
    memset(pixels_, 255, sizeof(pixels_));
    Sync();
}
