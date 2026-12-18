/**
 * @file dmxnodeparams.cpp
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
#include <utility>

#include "json/dmxnodeparams.h"
#include "json/dmxnodeparamsconst.h"
#include "common/utils/utils_bitfield.h"
#include "json/json_parser.h"
#include "json/json_parsehelper.h"
#include "dmxnode.h"
#include "dmxnode_nodetype.h"
#include "dmxnode_debug.h"
#include "configstore.h"
#include "configurationstore.h"
#include "common/utils/utils_flags.h"
#include "dmxnode_outputtype.h"
#include "dmxnode_nodetype.h"
#ifdef DMXNODE_OUTPUT_DMX
#include "dmx.h"
#endif // DMXNODE_OUTPUT_DMX
#include "common/utils/utils_string.h"

using common::store::dmxnode::Flags;

namespace json {
DmxNodeParams::DmxNodeParams() {
    ConfigStore::Instance().Copy(&store_dmxnode, &ConfigurationStore::dmx_node);
}

void DmxNodeParams::SetNodeName(std::string_view value) {
    common::CopyString(store_dmxnode.node_name, value);
}

#ifdef OUTPUT_DMX_RGBPANEL
namespace {
// The JSON parser uses synchronous function callbacks. Parse into a copy
// so a live preview cannot schedule a config-store erase or write.
common::store::RgbPanel panel_settings;
common::store::PanelMatch panel_match;

common::store::PanelFractions fractions;

template <auto& Settings, auto Field, auto& Digits, auto Digit, uint32_t Low, uint32_t High,
          unsigned Offset, unsigned Factor>
void SetPanelValue(std::string_view value) {
    if (value.empty() || value.size() > 4 || value.find_first_not_of("0123456789") != std::string_view::npos) return;
    uint32_t parsed;
    if (ParseInRange<uint32_t>(value, Low * Factor, High * Factor, &parsed)) {
        Settings.*Field = static_cast<uint8_t>(parsed / Factor + Offset);
        Digits.*Digit = static_cast<uint8_t>(parsed % Factor);
    }
}

void ParsePanel(std::string_view buffer) {
    using Settings = common::store::RgbPanel;
    using Match = common::store::PanelMatch;
    using Digits = common::store::PanelDigits;
    static constexpr Key keys[] = {
        MakeKey([](std::string_view value) {
            if (value == "0" || value == "1") panel_match.independent = value == "1";
        }, DmxNodeParamsConst::kIndependent),
        MakeKey(SetPanelValue<panel_settings, &Settings::brightness, fractions.first, &Digits::brightness, 1, 100, 0, 1>,
                DmxNodeParamsConst::kPanelBrightness),
        MakeKey(SetPanelValue<panel_settings, &Settings::brightness, fractions.first, &Digits::brightness, 1, 100, 0, 10>,
                DmxNodeParamsConst::kPanelBrightnessFine),
        MakeKey(SetPanelValue<panel_settings, &Settings::gamma_tenths, fractions.first, &Digits::gamma_tenths, 10, 30, 0, 1>,
                DmxNodeParamsConst::kPanelGamma),
        MakeKey(SetPanelValue<panel_settings, &Settings::gamma_tenths, fractions.first, &Digits::gamma_tenths, 10, 30, 0, 10>,
                DmxNodeParamsConst::kPanelGammaFine),
        MakeKey(SetPanelValue<panel_settings, &Settings::red_gain, fractions.first, &Digits::red_gain, 0, 100, 1, 1>,
                DmxNodeParamsConst::kPanelRedGain),
        MakeKey(SetPanelValue<panel_settings, &Settings::red_gain, fractions.first, &Digits::red_gain, 0, 100, 1, 10>,
                DmxNodeParamsConst::kPanelRedGainFine),
        MakeKey(SetPanelValue<panel_settings, &Settings::green_gain, fractions.first, &Digits::green_gain, 0, 100, 1, 1>,
                DmxNodeParamsConst::kPanelGreenGain),
        MakeKey(SetPanelValue<panel_settings, &Settings::green_gain, fractions.first, &Digits::green_gain, 0, 100, 1, 10>,
                DmxNodeParamsConst::kPanelGreenGainFine),
        MakeKey(SetPanelValue<panel_settings, &Settings::blue_gain, fractions.first, &Digits::blue_gain, 0, 100, 1, 1>,
                DmxNodeParamsConst::kPanelBlueGain),
        MakeKey(SetPanelValue<panel_settings, &Settings::blue_gain, fractions.first, &Digits::blue_gain, 0, 100, 1, 10>,
                DmxNodeParamsConst::kPanelBlueGainFine),
        MakeKey(SetPanelValue<panel_match, &Match::brightness, fractions.second, &Digits::brightness, 1, 100, 0, 1>,
                DmxNodeParamsConst::kPanel2Brightness),
        MakeKey(SetPanelValue<panel_match, &Match::brightness, fractions.second, &Digits::brightness, 1, 100, 0, 10>,
                DmxNodeParamsConst::kPanel2BrightnessFine),
        MakeKey(SetPanelValue<panel_match, &Match::gamma_tenths, fractions.second, &Digits::gamma_tenths, 10, 30, 0, 1>,
                DmxNodeParamsConst::kPanel2Gamma),
        MakeKey(SetPanelValue<panel_match, &Match::gamma_tenths, fractions.second, &Digits::gamma_tenths, 10, 30, 0, 10>,
                DmxNodeParamsConst::kPanel2GammaFine),
        MakeKey(SetPanelValue<panel_match, &Match::red_gain, fractions.second, &Digits::red_gain, 0, 100, 1, 1>,
                DmxNodeParamsConst::kPanel2RedGain),
        MakeKey(SetPanelValue<panel_match, &Match::red_gain, fractions.second, &Digits::red_gain, 0, 100, 1, 10>,
                DmxNodeParamsConst::kPanel2RedGainFine),
        MakeKey(SetPanelValue<panel_match, &Match::green_gain, fractions.second, &Digits::green_gain, 0, 100, 1, 1>,
                DmxNodeParamsConst::kPanel2GreenGain),
        MakeKey(SetPanelValue<panel_match, &Match::green_gain, fractions.second, &Digits::green_gain, 0, 100, 1, 10>,
                DmxNodeParamsConst::kPanel2GreenGainFine),
        MakeKey(SetPanelValue<panel_match, &Match::blue_gain, fractions.second, &Digits::blue_gain, 0, 100, 1, 1>,
                DmxNodeParamsConst::kPanel2BlueGain),
        MakeKey(SetPanelValue<panel_match, &Match::blue_gain, fractions.second, &Digits::blue_gain, 0, 100, 1, 10>,
                DmxNodeParamsConst::kPanel2BlueGainFine),
    };
    ConfigStore::Instance().Copy(&fractions, &ConfigurationStore::panel_fractions);
    ConfigStore::Instance().Copy(&panel_settings, &ConfigurationStore::rgb_panel);
    ConfigStore::Instance().Copy(&panel_match, &ConfigurationStore::panel_match);
    if (panel_match.independent != 1) {
        fractions.second = fractions.first;
        panel_match = {0, panel_settings.brightness, panel_settings.gamma_tenths,
                       panel_settings.red_gain, panel_settings.green_gain, panel_settings.blue_gain, {}};
    }
    ParseJsonWithTable(buffer, keys);
}
} // namespace

namespace action {
void SetPanelPattern(const char* buffer, uint32_t size) {
    static constexpr auto key = MakeKey("panel_pattern");
    static constexpr auto precision = MakeKey("panel_precision");
    static constexpr Key keys[] = {
        MakeKey([](std::string_view name) {
            if (auto* panel = DmxNodeNodeType::Get()->GetOutput()) panel->SetPattern(name);
        }, key),
        MakeKey([](std::string_view value) {
            if (value != "0" && value != "1") return;
            if (auto* panel = DmxNodeNodeType::Get()->GetOutput()) panel->SetPrecision(value == "1");
        }, precision)
    };
    ParseJsonWithTable({buffer, size}, keys);
}

void PreviewPanel(const char* buffer, uint32_t size) {
    ParsePanel({buffer, size});
    if (auto* panel = DmxNodeNodeType::Get()->GetOutput()) {
        panel->SetCalibration(panel_settings, true, panel_match, fractions);
    }
}
} // namespace action
#endif

void DmxNodeParams::SetFailsafe(std::string_view value) {
#ifdef OUTPUT_DMX_RGBPANEL
    if (value != dmxnode::failsafe::kHold && value != dmxnode::failsafe::kOff) return;
#endif
    store_dmxnode.fail_safe = std::to_underlying(dmxnode::GetFailsafe(value));
}

void DmxNodeParams::SetDisableMergeTimeout(std::string_view value) {
    if (value.empty()) {
        return;
    }

    store_dmxnode.flags = common::SetFlagValue(store_dmxnode.flags, Flags::Flag::kDisableMergeTimeout, value.front() == 't');
}

void DmxNodeParams::SetLabelPort(std::string_view key, std::string_view value) {
    const auto kSuffix = key.back();
    const auto kIndex = static_cast<uint8_t>(kSuffix - 'a');

    common::CopyString(store_dmxnode.port_name[kIndex], value);
}

void DmxNodeParams::SetUniversePort(std::string_view key, std::string_view value) {
    const auto kSuffix = key.back();
    const auto kIndex = static_cast<uint8_t>(kSuffix - 'a');
    store_dmxnode.universe[kIndex] = ParseValue<uint16_t>(value);
}

void DmxNodeParams::SetDirectionPort(std::string_view key, std::string_view value) {
    const auto kSuffix = key.back();
    const auto kIndex = static_cast<uint8_t>(kSuffix - 'a');

    auto direction = store_dmxnode.direction;
    common::Set2BitField<dmxnode::Direction>(kIndex, dmxnode::PortDirection(value), direction);
    store_dmxnode.direction = direction;
}

void DmxNodeParams::SetMergeModePort(std::string_view key, std::string_view value) {
    const auto kSuffix = key.back();
    const auto kIndex = static_cast<uint8_t>(kSuffix - 'a');

    auto merge_mode = store_dmxnode.merge_mode;
    common::Set2BitField<dmxnode::MergeMode>(kIndex, dmxnode::GetMergeMode(value), merge_mode);
    store_dmxnode.merge_mode = merge_mode;
}

void DmxNodeParams::SetOutputStylePort(std::string_view key, std::string_view value) {
    const auto kSuffix = key.back();
    const auto kIndex = static_cast<uint8_t>(kSuffix - 'a');
    const auto kOutputStyle = dmxnode::GetOutputStyle(value);

    if (kOutputStyle != dmxnode::OutputStyle::kDelta) {
        store_dmxnode.output_style |= static_cast<uint8_t>(1U << kIndex);
    } else {
        store_dmxnode.output_style &= static_cast<uint8_t>(~(1U << kIndex));
    }
}

void DmxNodeParams::Store(std::string_view buffer) {
#ifdef OUTPUT_DMX_RGBPANEL
    ParsePanel(buffer);
    ConfigStore::Instance().Store(&panel_settings, &ConfigurationStore::rgb_panel);
    ConfigStore::Instance().Store(&panel_match, &ConfigurationStore::panel_match);
    ConfigStore::Instance().Store(&fractions, &ConfigurationStore::panel_fractions);
#endif
    ParseJsonWithTable(buffer, kDmxNodeKeys);
    ConfigStore::Instance().Store(&store_dmxnode, &ConfigurationStore::dmx_node);
}

void DmxNodeParams::Set() {
    DMXNODE_DEBUG_ENTRY();

    auto* dmx_node = DmxNodeNodeType::Get();
    assert(dmx_node != nullptr);

    dmx_node->SetLongName(reinterpret_cast<char*>(store_dmxnode.node_name));
    auto failsafe = static_cast<dmxnode::FailSafe>(store_dmxnode.fail_safe);
#ifdef OUTPUT_DMX_RGBPANEL
    // Treat the former full-on setting as blackout on upgrade.
    if (failsafe == dmxnode::FailSafe::kOn) failsafe = dmxnode::FailSafe::kOff;
    if (failsafe != dmxnode::FailSafe::kOff) {
        failsafe = dmxnode::FailSafe::kHold;
    }
    // The output is attached after the node loads its initial configuration.
    if (auto* panel = dmx_node->GetOutput()) {
        common::store::RgbPanel settings;
        ConfigStore::Instance().Copy(&settings, &ConfigurationStore::rgb_panel);
        common::store::PanelMatch match;
        ConfigStore::Instance().Copy(&match, &ConfigurationStore::panel_match);
        ConfigStore::Instance().Copy(&fractions, &ConfigurationStore::panel_fractions);
        panel->SetCalibration(settings, false, match, fractions);
    }
#endif
    dmx_node->SetFailSafe(failsafe);
    dmx_node->SetDisableMergeTimeout(common::IsFlagSet(store_dmxnode.flags, Flags::Flag::kDisableMergeTimeout));

    if constexpr (dmxnode::kConfigPortCount != 0) {
        for (uint32_t config_port_index = 0; config_port_index < dmxnode::kConfigPortCount; config_port_index++) {
            const auto kPortIndex = config_port_index + dmxnode::kDmxportOffset;

            if (kPortIndex >= dmxnode::kMaxPorts) {
                break;
            }

            dmx_node->SetShortName(kPortIndex, reinterpret_cast<char*>(store_dmxnode.port_name[config_port_index]));
            dmx_node->SetUniverse(kPortIndex, store_dmxnode.universe[config_port_index]);
            const auto kPortDirection = common::Get2BitField<dmxnode::Direction>(config_port_index, store_dmxnode.direction);
            dmx_node->SetDirection(kPortIndex, kPortDirection);
            const auto kPortMergeMode = common::Get2BitField<dmxnode::MergeMode>(config_port_index, store_dmxnode.merge_mode);
            dmx_node->SetMergeMode(kPortIndex, kPortMergeMode);
#ifdef OUTPUT_HAVE_STYLESWITCH
            const auto kOutputStyle = GetOutputStyleSet(1U << config_port_index);
            dmx_node->SetOutputStyle(kPortIndex, kOutputStyle);
#endif // OUTPUT_HAVE_STYLESWITCH
        }
    }

#ifdef DEBUG_DMXNODE
    Dump();
#endif // DEBUG_DMXNODE
    DMXNODE_DEBUG_EXIT();
}

void DmxNodeParams::Dump() {
    printf("%s::%s \'%s\':\n", __FILE__, __FUNCTION__, json::DmxNodeParamsConst::kFileName);
    printf(" %s=%s\n", json::DmxNodeParamsConst::kNodeName.name, store_dmxnode.node_name);
    const auto kFailsafeString = dmxnode::GetFailsafe(static_cast<dmxnode::FailSafe>(store_dmxnode.fail_safe));
    printf(" %s=%.*s [%u]\n",
           json::DmxNodeParamsConst::kFailsafe.name,                         //
           static_cast<int>(kFailsafeString.size()), kFailsafeString.data(), //
           store_dmxnode.fail_safe                                           //
    );
    printf(" %s=%u\n", json::DmxNodeParamsConst::kDisableMergeTimeout.name, static_cast<unsigned>(common::IsFlagSet(store_dmxnode.flags, Flags::Flag::kDisableMergeTimeout)));

    if constexpr (dmxnode::kConfigPortCount != 0) {
#ifdef DMX_MAX_PORTS
        for (uint32_t port_index = 0; port_index < dmxnode::kConfigPortCount; port_index++) {
            printf(" %s=%s\n", json::DmxNodeParamsConst::kLabelPort[port_index].name, reinterpret_cast<char*>(store_dmxnode.port_name[port_index]));
            printf(" %s=%u\n", json::DmxNodeParamsConst::kUniversePort[port_index].name, store_dmxnode.universe[port_index]);

            const auto kDirection = common::Get2BitField<dmxnode::Direction>(port_index, store_dmxnode.direction);
            const auto kDirectionString = dmxnode::PortDirection(kDirection);
            printf(" %s=%.*s\n",
                   json::DmxNodeParamsConst::kDirectionPort[port_index].name,         //
                   static_cast<int>(kDirectionString.size()), kDirectionString.data() //
            );

            const auto kMergeMode = common::Get2BitField<dmxnode::MergeMode>(port_index, store_dmxnode.merge_mode);
            const auto kMergeModeString = dmxnode::GetMergeMode(kMergeMode);
            printf(" %s=%.*s\n",
                   json::DmxNodeParamsConst::kMergeModePort[port_index].name,         //
                   static_cast<int>(kMergeModeString.size()), kMergeModeString.data() //
            );

            const auto kOutputStyle = GetOutputStyleSet(1U << port_index);
            const auto kOutputStyleString = dmxnode::GetOutputStyle(kOutputStyle);
            printf(" %s=%.*s\n",
                   DmxNodeParamsConst::kOutputStylePort[port_index].name,                 //
                   static_cast<int>(kOutputStyleString.size()), kOutputStyleString.data() //
            );
        }
#endif // DMX_MAX_PORTS
    }

    auto& dmx_node = *DmxNodeNodeType::Get();
    dmx_node.Print();
}
} // namespace json