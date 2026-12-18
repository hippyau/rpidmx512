// Host test for the real mapper with an in-memory replacement for the H3 GPIO driver.
#include <array>
#include <cassert>
#include "rgbpaneldmx.h"

namespace {
std::array<uint8_t, 64 * 32 * 3> frame{};
unsigned shows;
bool pending;
}

void RgbPanel::PlatformInit() {}
void RgbPanel::PlatformCleanUp() { delete[] colons_; }
void RgbPanel::WaitForSwap() { pending = false; }
void RgbPanel::Cls() { frame.fill(0); }
void RgbPanel::Show() {
    assert(!pending);
    pending = true;
    ++shows;
}
void RgbPanel::SetPixel(uint32_t, uint32_t, uint8_t, uint8_t, uint8_t) { assert(false); }
void RgbPanel::SetFrame(const uint8_t* rgb) {
    WaitForSwap();
    memcpy(frame.data(), rgb, frame.size());
}

int main() {
    RgbPanelDmx panel;
    static_assert(panel.kUniverses == 13);
    std::array<uint8_t, 512> data{};
    for (unsigned port = 0; port < 13; ++port) {
        for (unsigned i = 0; i < data.size(); ++i) {
            data[i] = static_cast<uint8_t>((port * 510 + i) % 251);
        }
        assert(shows == 0);
        panel.SetData<true>(port, data.data(), data.size());
    }
    assert(shows == 1);
    for (unsigned i = 0; i < frame.size(); ++i) {
        assert(frame[i] == i % 251);
    }

    const uint8_t partial[] = {255, 254, 253, 252};
    panel.SetData<true>(13, partial, 3);
    panel.SetData<true>(12, nullptr, 3);
    panel.SetData<true>(12, partial, 2);
    panel.SetData<false>(12, partial, sizeof(partial));
    panel.Sync(12);
    assert(shows == 1);
    panel.Sync();
    assert(shows == 2);
    assert(frame[6120] == 255 && frame[6121] == 254 && frame[6122] == 253);
    assert(frame[6123] == 6123 % 251 && frame.back() == 6143 % 251);

    const auto saved = frame;
    // A staged frame must not leak through a late sync or into recovery.
    panel.SetData<false>(0, partial, 3);
    panel.OnDataLoss(dmxnode::FailSafe::kHold);
    panel.Sync();
    assert(frame == saved && shows == 2);
    panel.OnDataLoss(dmxnode::FailSafe::kOff);
    panel.Sync();
    assert(panel.GetPeak() == 0 && shows == 3);
    for (auto value : frame) assert(value == 0);
    panel.SetData<true>(12, partial, 3);
    assert(frame == saved);
    common::store::RgbPanel settings{};
    settings.brightness = 5;
    panel.SetCalibration(settings);
    assert(panel.GetCalibration().brightness == 5);
    panel.OnDataLoss(dmxnode::FailSafe::kOn);
    for (auto value : frame) assert(value == 12);
    panel.Sync();
    assert(panel.GetPeak() == 12);
    settings.brightness = 100;
    panel.SetCalibration(settings);
    for (auto value : frame) assert(value == 255);
    panel.SetData<false>(12, partial, 3);
    panel.Sync();
    assert(frame == saved && std::string_view(panel.GetState()) == "live");

    // Calibration must use the last published frame, even during a partial update.
    const uint8_t grey[] = {128, 128, 128};
    panel.SetData<false>(0, grey, 3);
    panel.Sync();
    panel.SetData<false>(0, partial, 3);
    settings.gamma_tenths = 20;
    settings.red_gain = 101;
    settings.green_gain = 51;
    settings.blue_gain = 1;
    panel.SetCalibration(settings);
    assert(frame[0] == 64 && frame[1] == 32 && frame[2] == 0);
    const auto before = shows;
    panel.SetCalibration(settings);
    assert(before == shows);
    panel.OnDataLoss(dmxnode::FailSafe::kHold);
    settings.brightness = 50;
    panel.SetCalibration(settings);
    assert(frame[0] == 32 && frame[1] == 16 && frame[2] == 0);
    panel.OnDataLoss(dmxnode::FailSafe::kOn);
    assert(frame[0] == 127 && frame[1] == 63 && frame[2] == 0);
    panel.OnDataLoss(dmxnode::FailSafe::kOff);
    panel.SetCalibration({});
    assert(panel.GetPeak() == 0);
    panel.SetData<true>(12, partial, 3);
    assert(frame[0] == 128 && frame[1] == 128 && frame[2] == 128);
    memset(&settings, 255, sizeof(settings));
    panel.SetCalibration(settings);
    assert(panel.GetCalibration() == RgbPanelDmx::Calibration{});

    // Preview, revert and save without rendering an identical frame twice.
    assert(!panel.IsPreview());
    settings = {};
    settings.gamma_tenths = 20;
    panel.SetCalibration(settings, true);
    assert(panel.IsPreview() && frame[0] == 64);
    panel.SetCalibration({}, true);
    assert(!panel.IsPreview() && frame[0] == 128);
    panel.SetCalibration(settings, true);
    const auto preview_shows = shows;
    panel.SetCalibration(settings);
    assert(!panel.IsPreview() && shows == preview_shows);
    panel.SetCalibration({}, true);
    assert(panel.IsPreview() && frame[0] == 128);
    panel.SetCalibration(settings, true);
    assert(!panel.IsPreview() && frame[0] == 64);

    assert(rgbpanel::GetType(std::string_view{"hub75!", 5}) == rgbpanel::Types::kHuB75);
    assert(rgbpanel::GetType("HUB75!") == rgbpanel::Types::kUndefined);
}
