/**
 * @file rgbpaneldmx.h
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
/**
 * PoC
 */

#ifndef RGBPANELDMX_H_
#define RGBPANELDMX_H_

#include <cstdint>

#include "dmxnode.h"
#include "rgbpanel.h"

class RgbPanelDmx final : public RgbPanel {
   public:
    static constexpr uint32_t kColumns = 64;
    static constexpr uint32_t kRows = 32;
    static constexpr uint32_t kPixelsPerUniverse = dmxnode::kUniverseSize / 3;
    static constexpr uint32_t kUniverses = (kColumns * kRows + kPixelsPerUniverse - 1) / kPixelsPerUniverse;

    RgbPanelDmx() : RgbPanel(kColumns, kRows) {}

    using RgbPanel::Start;
    using RgbPanel::Stop;
    void Start(uint32_t) { RgbPanel::Start(); }
    void Stop(uint32_t) {} // All ports share the same refresh core.

    template <bool kDoUpdate>
    void SetData(uint32_t port, const uint8_t* data, uint32_t length) {
        Update(port, data, length, kDoUpdate);
    }

    void Sync(uint32_t) {}
    void Sync();
    void OnDataLoss(dmxnode::FailSafe mode);
    void SetBrightness(uint8_t percent);
    uint8_t GetBrightness() const { return brightness_; }
    const char* GetState() const;
    uint8_t GetPeak() const;

    void SetOutputStyle(uint32_t, dmxnode::OutputStyle) {}
    dmxnode::OutputStyle GetOutputStyle(uint32_t) const { return dmxnode::OutputStyle::kDelta; }

   private:
    void Update(uint32_t port, const uint8_t* data, uint32_t length, bool publish);
    enum class State { Waiting, Live, Hold, Blackout, White };
    void Render();
    static constexpr uint32_t kBytes = kColumns * kRows * 3;
    uint8_t pixels_[kBytes]{};
    uint8_t last_[kBytes]{};
    uint8_t output_[kBytes]{};
    uint8_t brightness_{100};
    State state_{State::Waiting};
    bool pending_{false};
};

#endif // RGBPANELDMX_H_
