/**
 * @file json_config_dmxnode.cpp
 */
/* Copyright (C) 2025-2026 by Arjan van Vught mailto:info@gd32-dmx.org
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
#include <cassert>

#include "dmxnode_nodetype.h"
#ifdef CONFIG_HUB75_PACKED_SCAN
#include "network_iface.h"
#endif
#include "json/dmxnodeparamsconst.h"
#include "json/dmxnodeparams.h"
#include "json/json_helpers.h"
#include "dmxnode_outputtype.h"
#ifdef DMXNODE_OUTPUT_DMX
#include "dmx.h"
#endif // DMXNODE_OUTPUT_DMX

namespace json::config {
uint32_t GetDmxNode(char* buffer, uint32_t length) {
    auto* dmx_node = DmxNodeNodeType::Get();
    assert(dmx_node != nullptr);

    return json::helpers::Serialize(buffer, length, [&](JsonDoc& doc) {
#ifdef OUTPUT_DMX_RGBPANEL
        auto* panel = dmx_node->GetOutput();
        const auto& calibration = panel->GetCalibration();
        doc[DmxNodeParamsConst::kPanelBrightness.name] = static_cast<uint32_t>(calibration.brightness_tenths) / 10U;
        doc[DmxNodeParamsConst::kPanelBrightnessFine.name] = static_cast<uint32_t>(calibration.brightness_tenths);
        doc[DmxNodeParamsConst::kPanelGamma.name] = static_cast<uint32_t>(calibration.gamma_hundredths) / 10U;
        doc[DmxNodeParamsConst::kPanelGammaFine.name] = static_cast<uint32_t>(calibration.gamma_hundredths);
        doc[DmxNodeParamsConst::kPanelRedGain.name] = static_cast<uint32_t>(calibration.gain_tenths[0]) / 10U;
        doc[DmxNodeParamsConst::kPanelRedGainFine.name] = static_cast<uint32_t>(calibration.gain_tenths[0]);
        doc[DmxNodeParamsConst::kPanelGreenGain.name] = static_cast<uint32_t>(calibration.gain_tenths[1]) / 10U;
        doc[DmxNodeParamsConst::kPanelGreenGainFine.name] = static_cast<uint32_t>(calibration.gain_tenths[1]);
        doc[DmxNodeParamsConst::kPanelBlueGain.name] = static_cast<uint32_t>(calibration.gain_tenths[2]) / 10U;
        doc[DmxNodeParamsConst::kPanelBlueGainFine.name] = static_cast<uint32_t>(calibration.gain_tenths[2]);
        if (panel->GetChain() == 2) {
            const auto& second = panel->GetCalibration(1);
            doc["panel_precision"] = static_cast<uint32_t>(panel->IsPrecision());
            doc["panel_wiring"] = static_cast<uint32_t>(panel->GetWiring());
            doc[DmxNodeParamsConst::kIndependent.name] = static_cast<uint32_t>(panel->IsIndependent());
            doc[DmxNodeParamsConst::kPanel2Brightness.name] = static_cast<uint32_t>(second.brightness_tenths) / 10U;
            doc[DmxNodeParamsConst::kPanel2BrightnessFine.name] = static_cast<uint32_t>(second.brightness_tenths);
            doc[DmxNodeParamsConst::kPanel2Gamma.name] = static_cast<uint32_t>(second.gamma_hundredths) / 10U;
            doc[DmxNodeParamsConst::kPanel2GammaFine.name] = static_cast<uint32_t>(second.gamma_hundredths);
            doc[DmxNodeParamsConst::kPanel2RedGain.name] = static_cast<uint32_t>(second.gain_tenths[0]) / 10U;
            doc[DmxNodeParamsConst::kPanel2RedGainFine.name] = static_cast<uint32_t>(second.gain_tenths[0]);
            doc[DmxNodeParamsConst::kPanel2GreenGain.name] = static_cast<uint32_t>(second.gain_tenths[1]) / 10U;
            doc[DmxNodeParamsConst::kPanel2GreenGainFine.name] = static_cast<uint32_t>(second.gain_tenths[1]);
            doc[DmxNodeParamsConst::kPanel2BlueGain.name] = static_cast<uint32_t>(second.gain_tenths[2]) / 10U;
            doc[DmxNodeParamsConst::kPanel2BlueGainFine.name] = static_cast<uint32_t>(second.gain_tenths[2]);
        }
        doc["panel_preview"] = panel->IsPreview();
        doc["panel_pattern"] = panel->GetPattern();
        doc["panel_state"] = panel->GetState();
        doc["panel_refresh_count"] = panel->GetUpdatesCounter();
        doc["panel_frame_count"] = panel->GetShowCounter();
#ifdef CONFIG_HUB75_PACKED_SCAN
        network::iface::Counters counters{};
        network::iface::GetCounters(counters);
        doc["panel_rx_errors"] = counters.rx.err;
        doc["panel_partial"] = panel->GetPartialCounter();
        doc["panel_replaced"] = panel->GetReplacedCounter();
        doc["panel_encode_max_us"] = panel->GetEncodeMaxUs();
#endif
        if (panel->GetChain() == 2) doc["panel_bottom_peak"] = static_cast<uint32_t>(panel->GetPeak(true));
        doc["panel_peak"] = static_cast<uint32_t>(panel->GetPeak());
        doc["failsafe_timeout_ms"] = static_cast<uint32_t>(e131::kNetworkDataLossTimeoutSeconds * 1000);
#endif
        doc[json::DmxNodeParamsConst::kNodeName.name] = dmx_node->GetLongName();
        doc[json::DmxNodeParamsConst::kFailsafe.name] = dmxnode::GetFailsafe(dmx_node->GetFailSafe());
        doc[json::DmxNodeParamsConst::kDisableMergeTimeout.name] = dmx_node->GetDisableMergeTimeout();

        if constexpr (dmxnode::kConfigPortCount != 0) {
#ifdef DMX_MAX_PORTS
            for (uint32_t config_port_index = 0; config_port_index < dmxnode::kConfigPortCount; config_port_index++) {
                const auto kPortIndex = config_port_index + dmxnode::kDmxportOffset;

                if (kPortIndex >= dmxnode::kMaxPorts) {
                    break;
                }

                const auto kPortDirection = dmx_node->PortDirection(kPortIndex);
                uint16_t universe = 0;
                dmx_node->GetUniverse(kPortIndex, universe, kPortDirection);

                doc[json::DmxNodeParamsConst::kLabelPort[config_port_index].name] = dmx_node->GetShortName(kPortIndex);
                doc[json::DmxNodeParamsConst::kUniversePort[config_port_index].name] = static_cast<uint32_t>(universe);
                doc[json::DmxNodeParamsConst::kDirectionPort[config_port_index].name] = dmxnode::PortDirection(kPortDirection);
                doc[json::DmxNodeParamsConst::kMergeModePort[config_port_index].name] = dmxnode::GetMergeMode(dmx_node->GetMergeMode(kPortIndex));
#ifdef OUTPUT_HAVE_STYLESWITCH
                doc[json::DmxNodeParamsConst::kOutputStylePort[config_port_index].name] = dmxnode::GetOutputStyle(dmx_node->GetOutputStyle(kPortIndex));
#endif // OUTPUT_HAVE_STYLESWITCH
            }
#endif // DMX_MAX_PORTS
        }
    });
}

void SetDmxNode(const char* buffer, uint32_t size) {
    ::json::DmxNodeParams dmxnode_params;
    dmxnode_params.Store(std::string_view{buffer, size});
    dmxnode_params.Set();
}
} // namespace json::config
