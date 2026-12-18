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
void RgbPanel::SetPixel(uint32_t col, uint32_t row, uint8_t r, uint8_t g, uint8_t b) {
    assert(!pending && col < 64 && row < 32);
    const auto i = (row * 64 + col) * 3;
    frame[i] = r;
    frame[i + 1] = g;
    frame[i + 2] = b;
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
    panel.Blackout(true);
    for (auto value : frame) assert(value == 0);
    panel.Blackout(false);
    assert(frame == saved);
    panel.FullOn();
    for (auto value : frame) assert(value == 255);

    assert(rgbpanel::GetType(std::string_view{"hub75!", 5}) == rgbpanel::Types::kHuB75);
    assert(rgbpanel::GetType("HUB75!") == rgbpanel::Types::kUndefined);
}
