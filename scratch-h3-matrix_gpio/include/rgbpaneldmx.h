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
#include <string_view>

#include "configurationstore.h"
#include "dmxnode.h"
#include "rgbpanel.h"

class RgbPanelDmx final : public RgbPanel {
   public:
    static constexpr uint32_t kColumns = 64;
    static constexpr uint32_t kRows = 32;
    static constexpr uint32_t kPixelsPerUniverse = dmxnode::kUniverseSize / 3;
    static constexpr uint32_t kUniverses = (kColumns * kRows + kPixelsPerUniverse - 1) / kPixelsPerUniverse;

    static constexpr uint32_t kDoubleUniverses = (2 * kColumns * kRows + kPixelsPerUniverse - 1) / kPixelsPerUniverse;
    static constexpr unsigned PanelCount(unsigned chain) { return chain == 2 ? 2 : 1; }
    static constexpr unsigned Universes(unsigned chain) { return chain == 2 ? kDoubleUniverses : kUniverses; }

    explicit RgbPanelDmx(unsigned chain = 1)
        : RgbPanel(kColumns * PanelCount(chain), kRows, PanelCount(chain)),
          height_(kRows * PanelCount(chain)), bytes_(height_ * kColumns * 3), universes_(Universes(chain)) {}
    unsigned UniverseCount() const { return universes_; }
    void SetWiring(uint8_t wiring);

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
    uint32_t GetPartialCounter() const { return partial_count_; }
    void OnDataLoss(dmxnode::FailSafe mode);
    void SetPattern(std::string_view name);
    const char* GetPattern() const { return kNames[static_cast<unsigned>(pattern_)]; }
    void RunPattern(uint32_t now);

    struct Calibration {
        uint16_t brightness_tenths{1000};
        uint16_t gamma_hundredths{100};
        uint16_t gain_tenths[3]{1000, 1000, 1000};
        bool operator==(const Calibration&) const = default;
    };
    void SetCalibration(const common::store::RgbPanel& settings, bool preview = false,
                        const common::store::PanelMatch& match = {},
                        const common::store::PanelFractions& fractions = {});
    bool IsPreview() const { return calibration_ != saved_; }
    const Calibration& GetCalibration(unsigned index = 0) const { return calibration_.panels[index]; }
    void SetPrecision(bool enabled);
    bool IsPrecision() const { return precision_; }
    bool IsIndependent() const { return calibration_.independent; }
    uint8_t GetWiring() const { return wiring_; }
    const char* GetState() const;
    uint8_t GetPeak(bool bottom_only = false) const;

    void SetOutputStyle(uint32_t, dmxnode::OutputStyle) {}
    dmxnode::OutputStyle GetOutputStyle(uint32_t) const { return dmxnode::OutputStyle::kDelta; }

   private:
    void Update(uint32_t port, const uint8_t* data, uint32_t length, bool publish);
    enum class State { Waiting, Live, Hold, Blackout };
    enum class Pattern { Off, Bars, Grey, Ramps, Grid, Checker, Red, Green, Blue, Sweep, Match, Grey25, Grey50, Grey75, Count };
    static constexpr const char* kNames[] = {"off", "bars", "grey", "ramps", "grid", "checker", "red", "green", "blue", "sweep", "match",
                                             "grey25", "grey50", "grey75"};
    static_assert(sizeof(kNames) / sizeof(kNames[0]) == static_cast<unsigned>(Pattern::Count));
    Pattern pattern_{Pattern::Off};
    uint32_t last_step_{0};
    unsigned column_{0};
    void DrawPattern();
    void Render();
    const uint32_t height_, bytes_, universes_;
    uint8_t wiring_{0};
    void PackChain();
    static constexpr uint32_t kBytes = 2 * kColumns * kRows * 3;
    uint8_t scan_[kBytes]{};
    uint8_t pixels_[kBytes]{};
    uint8_t last_[kBytes]{};
    uint8_t output_[kBytes]{};
    struct Profiles {
        Calibration panels[2]{};
        bool independent{false};
        bool operator==(const Profiles&) const = default;
    };
    Profiles calibration_{}, saved_{};
    uint8_t lut_[2][3][256]{};
    void RebuildTables();
    bool precision_{false};
    bool linear_full_{true};
    State state_{State::Waiting};
    uint32_t received_{0};
    uint32_t partial_count_{0};
};

#endif // RGBPANELDMX_H_
