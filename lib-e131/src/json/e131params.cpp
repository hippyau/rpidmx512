/**
 * @file e131params.cpp
 */
/* Copyright (C) 2025-2026 by Arjan van Vught mailto:infogd32-dmx.org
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

#include <cstdint>
#include <string_view>
#include <type_traits>

#include "json/json_parsehelper.h"
#include "e131bridge.h"
#include "json/e131params.h"
#include "json/e131paramsconst.h"
#include "json/json_parser.h"
#include "dmxnode.h"
#include "configstore.h"
#include "dmxnode_outputtype.h"
#ifdef DMXNODE_OUTPUT_DMX
#include "dmx.h"
#endif // DMXNODE_OUTPUT_DMX

namespace json {
#ifdef OUTPUT_DMX_RGBPANEL
namespace {
common::store::RgbPanel settings;
bool invalid;

template <auto Field, uint32_t Low, uint32_t High>
void ParsePanelField(std::string_view value) {
    uint32_t parsed;
    if (value.empty() || value.size() > 5 || value.find_first_not_of("0123456789") != std::string_view::npos ||
        !ParseInRange<uint32_t>(value, Low, High, &parsed)) {
        invalid = true;
        return;
    }
    settings.*Field = static_cast<std::remove_reference_t<decltype(settings.*Field)>>(parsed);
}
} // namespace
#endif

E131Params::E131Params() {
    ConfigStore::Instance().Copy(&store_dmxnode, &ConfigurationStore::dmx_node);
}

void E131Params::SetPriority(std::string_view key, std::string_view value) {
    const auto kSuffix = key.back();
    const auto kIndex = static_cast<uint8_t>(kSuffix - 'a');
    store_dmxnode.priority[kIndex] = ParseValue<uint8_t>(value);
}

void E131Params::Store([[maybe_unused]] std::string_view buffer) {
#ifdef OUTPUT_DMX_RGBPANEL
    using Panel = common::store::RgbPanel;
    static constexpr json::Key keys[] = {
        MakeKey(ParsePanelField<&Panel::start_universe, 1, e131::universe::kMax>, E131ParamsConst::kStartUniverse),
        MakeKey(ParsePanelField<&Panel::chain, 1, 2>, E131ParamsConst::kPanelCount),
        MakeKey(ParsePanelField<&Panel::wiring, 0, 15>, E131ParamsConst::kPanelWiring)
    };
    ConfigStore::Instance().Copy(&settings, &ConfigurationStore::rgb_panel);
    if (settings.start_universe == 0 || settings.start_universe > e131::universe::kMax) settings.start_universe = 1;
    invalid = false;
    ParseJsonWithTable(buffer, keys);
    if (!invalid && settings.start_universe + RgbPanelDmx::Universes(settings.chain) - 1 <= e131::universe::kMax) {
        ConfigStore::Instance().Store(&settings, &ConfigurationStore::rgb_panel);
    }
#elif defined(DMX_MAX_PORTS)
    ParseJsonWithTable(buffer, kE131PriorityKeys);
    ConfigStore::Instance().Store(&store_dmxnode, &ConfigurationStore::dmx_node);
#endif // DMX_MAX_PORTS
}

void E131Params::Set() {
#ifdef OUTPUT_DMX_RGBPANEL
    auto* bridge = E131Bridge::Get();
    ConfigStore::Instance().Copy(&settings, &ConfigurationStore::rgb_panel);
    const auto count = RgbPanelDmx::Universes(settings.chain);
    if (auto* panel = bridge->GetOutput()) {
        // Keep the old range intact until the scan buffers are rebuilt at boot.
        if (panel->UniverseCount() != count) return;
        panel->SetWiring(settings.wiring);
    }
    auto start = settings.start_universe;
    if (!start || start + count - 1 > e131::universe::kMax) start = e131::universe::kDefault;
    for (uint32_t port = 0; port < count; ++port) {
        bridge->SetUniverse(port, dmxnode::Direction::kOutput, static_cast<uint16_t>(start + port));
    }
#endif
    if constexpr (dmxnode::kConfigPortCount != 0) {
        auto& e131bridge = *E131Bridge::Get();

        for (uint32_t config_port_index = 0; config_port_index < dmxnode::kConfigPortCount; config_port_index++) {
            const auto kPortIndex = config_port_index + dmxnode::kDmxportOffset;

            if (kPortIndex >= dmxnode::kMaxPorts) {
                break;
            }
            e131bridge.SetPriority(kPortIndex, store_dmxnode.priority[config_port_index]);
        }

#ifdef DEBUG_E131BRIDGE
        Dump();
#endif // DEBUG_E131BRIDGE
    }
}

void E131Params::Dump() {
    if constexpr (dmxnode::kConfigPortCount != 0) {
        printf("%s::%s \'%s\':\n", __FILE__, __FUNCTION__, json::E131ParamsConst::kFileName);
#ifdef DMX_MAX_PORTS
        for (uint32_t port_index = 0; port_index < dmxnode::kConfigPortCount; port_index++) {
            printf("%s=%u\n", json::E131ParamsConst::kPriorityPort[port_index].name, static_cast<unsigned>(store_dmxnode.priority[port_index]));
        }
#endif // DMX_MAX_PORTS
    }

    auto& e131bridge = *E131Bridge::Get();
    e131bridge.Print();
} // namespace json
} // namespace json
