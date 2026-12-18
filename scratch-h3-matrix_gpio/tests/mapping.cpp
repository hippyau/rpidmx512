// Host test for the real mapper with an in-memory replacement for the H3 GPIO driver.
#include <array>
#include <cassert>
#include <utility>
#include "rgbpaneldmx.h"

namespace {
std::array<uint8_t, 64 * 32 * 3> frame{};
std::array<uint8_t, 64 * 64 * 3> chain{};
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
    if (GetColumns() == 128) memcpy(chain.data(), rgb, chain.size());
    else memcpy(frame.data(), rgb, frame.size());
}

void TestStack() {
    RgbPanelDmx panel(2);
    assert(panel.GetColumns() == 128 && panel.GetRows() == 32 && panel.UniverseCount() == 25);
    decltype(chain) logical{};
    for (unsigned y = 0; y < 64; ++y) {
        for (unsigned x = 0; x < 64; ++x) {
            unsigned i = (y * 64 + x) * 3;
            logical[i] = x;
            logical[i+1] = y;
            logical[i+2] = 255 - y;
        }
    }
    for (unsigned port = 0; port < 25; ++port) {
        assert(shows == 0);
        panel.SetData<true>(port, logical.data() + port * 510, port == 24 ? 48 : 510);
    }
    assert(shows == 1);
    for (unsigned wiring = 0; wiring < 16; ++wiring) {
        panel.SetWiring(wiring);
        for (unsigned i = 0; i < 4096; ++i) {
            const bool near = i % 128 >= 64;
            const bool bottom = near == bool(wiring & 1);
            const bool rotate = wiring & (bottom ? 4 : 2);
            unsigned local = (i / 128) * 64 + i % 64;
            if (rotate) local = 2047 - local;
            const unsigned source = (wiring & 8)
                ? (local % 64) * 64 + (bottom ? 32 : 0) + 31 - local / 64
                : (bottom ? 2048 : 0) + local;
            assert(memcmp(&chain[i * 3], &logical[source * 3], 3) == 0);
        }
    }
    // Calibration follows the physical connector even when the layout flips.
    const auto uncalibrated = chain;
    common::store::PanelMatch match{};
    match.independent = 255; // erased extension in a pre-upgrade store
    match.red_gain = 1;
    panel.SetCalibration({}, false, match);
    assert(!panel.IsIndependent() && chain == uncalibrated);
    match.independent = 1;
    match.brightness = 50;
    match.gamma_tenths = 20;
    match.green_gain = 51;
    match.blue_gain = 101;
    common::store::RgbPanel first{};
    first.brightness = 75;
    panel.SetCalibration(first, true, match);
    assert(panel.IsIndependent() && panel.IsPreview());
    // Every address on the near and far panels receives the same input.
    // Changing profiles while a solid field is active must use raw grey.
    panel.SetWiring(8);
    for (auto [name, value] : {std::pair{"grey25", 64}, {"grey50", 128}, {"grey75", 191}}) {
        panel.SetPattern(name);
        const auto calibrated = chain;
        panel.SetCalibration({}, true);
        for (auto channel : chain) assert(channel == value);
        const int curved = (value * value + 127) / 255;
        for (unsigned i = 0; i < 4096; ++i) {
            for (int c = 0; c < 3; ++c) {
                assert(calibrated[i * 3 + c] == (i % 128 >= 64 ? value * 75 / 100 : curved * c / 4));
            }
        }
        panel.SetCalibration(first, true, match);
        assert(chain == calibrated);
    }
    panel.SetPattern("match");
    for (unsigned wiring = 0; wiring < 16; ++wiring) {
        panel.SetWiring(wiring);
        const auto calibrated = chain;
        panel.SetCalibration({}, true);
        for (unsigned i = 0; i < 4096; ++i) {
            for (unsigned c = 0; c < 3; ++c) {
                const unsigned raw = chain[3 * i + c];
                const unsigned curved = (raw * raw + 127) / 255;
                const unsigned expected = i % 128 >= 64 ? raw * 75 / 100 : curved * c / 4;
                assert(calibrated[3 * i + c] == expected);
            }
        }
        panel.SetCalibration(first, true, match);
        assert(chain == calibrated);
    }
    panel.SetCalibration(first, false, match);
    assert(panel.IsIndependent() && !panel.IsPreview());
    panel.SetCalibration({}, true);
    assert(panel.IsPreview() && !panel.IsIndependent());
    panel.SetCalibration({});
    panel.SetPattern("off");
    assert(chain == uncalibrated);
    panel.SetWiring(0);
    panel.SetPattern("grid");
    assert(chain[0] == 255 && chain[1] == 255);
    panel.SetPattern("off");
    const auto saved = chain;
    const uint8_t pixel[] = {255, 128, 100};
    panel.SetData<false>(24, pixel, 3);
    assert(chain == saved);
    panel.Sync();
    assert(memcmp(chain.data() + (31 * 128 + 48) * 3, pixel, 3) == 0);
    panel.OnDataLoss(dmxnode::FailSafe::kOff);
    for (auto value : chain) assert(value == 0);
}

int main(int argc, char**) {
    if (argc > 1) {
        TestStack();
        return 0;
    }
    RgbPanelDmx panel;
    static_assert(panel.kUniverses == 13);
    using namespace std::string_view_literals;
    panel.SetPattern("ramps");
    assert(frame[189] == 255 && frame[190] == 0 && frame[191] == 0);
    assert(frame[8 * 192 + 190] == 255 && frame[16 * 192 + 191] == 255);
    panel.SetPattern("grey");
    assert(frame[0] == 0 && frame[96] == 129 && frame[191] == 255);
    panel.SetPattern("grid");
    assert(frame[0] == 255 && frame[2] == 0 && frame[195] == 0);
    panel.SetPattern("checker");
    assert(frame[0] == 255 && frame[3] == 0 && frame[192] == 0 && frame[195] == 255);
    panel.SetPattern("sweep");
    panel.RunPattern(100);
    panel.RunPattern(125);
    for (unsigned y = 0; y < 32; ++y) {
        assert(frame[y * 192] == 0 && frame[y * 192 + 3] == 255);
    }
    panel.SetPattern("off");
    assert(panel.GetPeak() == 0 && panel.GetState() == "waiting"sv);
    shows = 0;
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
    assert(panel.GetState() == "blackout"sv);
    panel.Sync();
    assert(panel.GetPeak() == 0);
    settings.brightness = 100;
    panel.SetCalibration(settings);
    assert(panel.GetPeak() == 0);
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
    panel.SetPattern("bars");
    assert(frame[0] == 127 && frame[1] == 63 && frame[2] == 0);
    panel.SetPattern("bad");
    assert(panel.GetPattern() == "bars"sv);
    panel.SetPattern("red");
    assert(frame[0] == 127 && frame[1] == 0 && frame[2] == 0);
    panel.SetPattern("green");
    assert(frame[0] == 0 && frame[1] == 63 && frame[2] == 0);
    panel.SetPattern("blue");
    assert(panel.GetPeak() == 0);
    panel.SetCalibration({});
    assert(frame[2] == 255);
    const auto pattern_shows = shows;
    panel.SetData<false>(0, partial, 3);
    panel.Sync();
    assert(shows == pattern_shows && frame[2] == 255);
    panel.SetPattern("off");
    assert(frame[0] == 255 && frame[1] == 254 && frame[2] == 253);
    panel.SetPattern("red");
    panel.SetData<false>(0, grey, 3);
    panel.Sync();
    panel.OnDataLoss(dmxnode::FailSafe::kHold);
    panel.SetPattern("off");
    assert(frame[0] == 128 && panel.GetState() == "hold"sv);
    panel.SetPattern("green");
    panel.OnDataLoss(dmxnode::FailSafe::kOff);
    assert(frame[1] == 255);
    panel.SetPattern("off");
    assert(panel.GetPeak() == 0);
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
