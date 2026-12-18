"""Live HUB75 test. Temporarily changes failsafe and brightness and clears the panel."""
import argparse
import http.client
import json
import socket
import time
import uuid

from animate import SYNC, packets, sync_packet


def run(target):
    def api(path="dmxnode", **settings):
        connection = http.client.HTTPConnection(target, timeout=3)
        try:
            connection.request("POST" if settings else "GET", "/json/config/" + path,
                               json.dumps(settings) if settings else None,
                               {"Content-Type": "application/json"})
            response = connection.getresponse()
            data = response.read()
            if response.status != 200:
                raise RuntimeError((response.status, data))
            if not settings:
                return json.loads(data)
        finally:
            connection.close()

    def check(**expected):
        cfg = api()
        for key, value in expected.items():
            if cfg[key] != value:
                raise RuntimeError((expected, cfg))
        return cfg

    e131 = api("e131")
    if e131["start_universe"] != 1 or e131["reboot_required"]:
        raise RuntimeError("Set the first universe to 1 and apply any pending reboot first")
    original = api()
    if original.get("panel_preview"):
        raise RuntimeError("Save or revert the calibration preview before this test")
    if original["panel_pattern"] != "off":
        raise RuntimeError("Return to sACN before this test")
    if original["panel_state"] == "live" or original["failsafe"] != "hold":
        raise RuntimeError("Stop other senders and select Hold before this test")
    neutral = dict(panel_brightness=5, panel_gamma_tenths=10,
                   panel_red_gain=100, panel_green_gain=100, panel_blue_gain=100)
    calibration = {key: original[key] for key in neutral}
    if "panel_independent" in original:
        neutral["panel_independent"] = 0
        calibration["panel_independent"] = original["panel_independent"]
        calibration.update({k: v for k, v in original.items() if k.startswith("panel2_")})
    if "panel_brightness_tenths" in original:
        calibration = {k: v for k, v in original.items() if k == "panel_independent" or
                       k.endswith(("_brightness_tenths", "_gamma_hundredths", "_gain_tenths"))}
    cid = uuid.uuid4().bytes
    seq = 0
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        sock.connect((target, 5568))

        def frame(red, sync=SYNC, options=0):
            nonlocal seq
            rgb = bytes([red, 0, 0]) * (2048 * e131["panel_count"])
            for packet in packets(rgb, seq, cid, options, sync):
                sock.send(packet)
            time.sleep(0.008)
            if sync and not options:
                sock.send(sync_packet(seq, cid, sync))
            seq += 1
            time.sleep(0.05)

        try:
            api(**neutral)
            check(**neutral)
            frame(128)
            check(panel_state="live", panel_peak=6)
            api(panel_gamma_tenths=20, panel_red_gain=50)
            check(panel_gamma_tenths=20, panel_red_gain=50, panel_peak=1)
            api(panel_red_gain=0)
            check(panel_red_gain=0, panel_peak=0)
            api(panel_gamma_tenths=31, panel_red_gain=101)
            check(panel_gamma_tenths=20, panel_red_gain=0)
            api(**neutral)
            check(**neutral, panel_peak=6)
            api(failsafe="on")
            check(failsafe="hold")
            for mode, state, peak in [("hold", "hold", 8), ("off", "blackout", 0)]:
                api(failsafe=mode)
                check(failsafe=mode, panel_brightness=5)
                frame(160)
                check(panel_state="live", panel_peak=8)
                start = time.monotonic()
                while time.monotonic() - start < 2.7:
                    # Sync without RGB data must neither defer nor cancel failsafe.
                    sock.send(sync_packet(seq, cid, SYNC))
                    seq += 1
                    if time.monotonic() - start < 2.1:
                        check(panel_state="live", panel_peak=8)
                    time.sleep(0.15)
                check(panel_state=state, panel_peak=peak)
                frame(100, sync=0)
                check(panel_state="live", panel_peak=5)
                frame(0, sync=0, options=0x40)
                check(panel_state=state, panel_peak=5 if mode == "hold" else peak)
                print(mode, "timeout, recovery and termination passed", flush=True)
        finally:
            api(failsafe="hold")
            check(failsafe="hold")
            frame(0, sync=0)
            frame(0, sync=0, options=0x40)
            check(panel_peak=0)
            api(**calibration)
            check(failsafe="hold", **calibration, panel_peak=0)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--target", required=True)
    run(parser.parse_args().target)
