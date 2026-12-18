#include "board.h"
#include "watchdog.h"
#include "timing.h"
#include "network.h"
#include "displayudf.h"
#include "json/displayudfparams.h"
#include "displayhandler.h"
#include "dmxnodenode.h"
#include "rgbpaneldmx.h"
#include "remoteconfig.h"
#include "flashcodeinstall.h"
#include "configstore.h"
#include "firmware/firmwareversion.h"
#include "software_version.h"

static_assert(dmxnode::kMaxPorts == RgbPanelDmx::kDoubleUniverses);

namespace board {
void RebootHandler() {
    E131Bridge::Get()->Stop();
    RgbPanel::Instance().WaitForSwap();
    RgbPanel::Instance().Stop();
    RgbPanel::Instance().WaitForSwap();
}
} // namespace board

int main() {
    board::Init();
    DisplayUdf display;
    ConfigStore config_store;
    network::Init();
    FirmwareVersion fw(kSoftwareVersion, __DATE__, __TIME__);
    FlashCodeInstall spiflash_install;
    fw.Print();

    DmxNodeNode node;
    common::store::RgbPanel settings;
    config_store.Copy(&settings, &ConfigurationStore::rgb_panel);
    static RgbPanelDmx matrix(settings.chain);
    matrix.SetWiring(settings.wiring);
    common::store::PanelMatch match;
    config_store.Copy(&match, &ConfigurationStore::panel_match);
    common::store::PanelFractions fractions;
    config_store.Copy(&fractions, &ConfigurationStore::panel_fractions);
    matrix.SetCalibration(settings, false, match, fractions);
    matrix.Start();
    matrix.Print();
    node.SetOutput(&matrix);
    node.Print();

    display.SetTitle(matrix.GetChain() == 2 ? "sACN HUB75 64x64" : "sACN HUB75 64x32");
    display.Set(2, displayudf::Labels::kIp);
    display.Set(3, displayudf::Labels::kHostname);
    display.Set(4, displayudf::Labels::kVersion);
    json::DisplayUdfParams display_params;
    display_params.Load();
    display_params.SetAndShow();

    RemoteConfig remote_config(remoteconfig::Output::RGBPANEL, matrix.UniverseCount());
    node.Start();
    watchdog::Init();
    auto last_report = timing::Millis();
    uint32_t refreshes = 0;
    uint32_t frames = 0;
    auto last_scan = matrix.GetUpdatesCounter();
    for (;;) {
        // A healthy main loop alone cannot detect a stopped scan core.
        const auto scan = matrix.GetUpdatesCounter();
        if (scan != last_scan) {
            last_scan = scan;
            watchdog::Feed();
        }
        network::Run();
        node.Run();
        const auto now = timing::Millis();
        matrix.RunPattern(now);
        if (now - last_report >= 1000) {
            const auto updates = matrix.GetUpdatesCounter();
            const auto shows = matrix.GetShowCounter();
            display.Printf(5, "%4u Hz %3u fps", static_cast<unsigned>(updates - refreshes), static_cast<unsigned>(shows - frames));
            refreshes = updates;
            frames = shows;
            last_report = now;
        }
        display.Run();
        board::Run();
    }
}
