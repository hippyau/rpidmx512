# Orange Pi Zero HUB75 pixel mapper

This bare-metal H3 firmware drives one 64×32 panel or two matching 64×32
HUB75 panels forming a 64×64 square. Both use A–D row addressing.
See the [H3 GPIO assignments](../lib-rgbpanel/src/h3/rgbpanel.cpp#L47).
Core 1 refreshes the panel while the main core receives sACN (E1.31).

## Pixel layout

Send RGB triples in row order, starting at the top left and moving right.
Each universe starts on a red channel. The default starting universe is 1.
Open `http://<board-ip>/config` and choose **sACN E1.31 → Display**.
The default is **64 × 32 · Single**. To add a second panel, connect the
first panel’s HUB75 OUT to the second panel’s IN and select **Two stacked**
for landscape panels or **Side by side** for portrait panels. Under **First
connected**, select the panel wired directly to the Orange Pi. Choose each
panel’s physical rotation as viewed from the front. Save, then reboot when
changing panel count. Wiring changes apply on Save with two active panels.
The grid should have a yellow outer border and no yellow at the centre seam.
If a portrait panel has yellow along the seam, reverse its rotation. Use **DMX Node →
Test pattern → RGB + grey ramps** to check orientation. The red band belongs
at the top, grey at the bottom, with all four bands increasing left to right.

| Canvas | Start range | Full universes (510 slots each) | Last universe |
| --- | --- | --- | --- |
| 64×32 | 1–63987 | 12 | 24 slots (8 pixels) |
| 64×64 | 1–63975 | 24 | 48 slots (16 pixels) |

Send one continuous row-major image. In stacked mode, the 13th universe
contains the last eight pixels of the top panel followed by 162 pixels of
the bottom panel. Both panels share failsafe and default to the same calibration. The driver
shifts 128 columns on each row pair in either dual layout, roughly halving the
scan refresh rate. The physical row addressing stays at 16 pairs.

POST `{"panel_count":2,"panel_wiring":0,"start_universe":1}` as JSON to
`/json/config/e131` for two upright panels with the top connected first.
For `panel_wiring`, add 1 for bottom first, 2 to rotate the top panel,
and 4 to rotate the bottom panel. In portrait mode start with 8 (left first,
both clockwise), add 1 for right first, 2 for counterclockwise left and
4 for counterclockwise right. For example, right first with both panels
clockwise uses 9 and right first with both counterclockwise uses 15.
POST `{"panel_count":1}` and reboot to
return to a single panel. GET the same endpoint to check the saved values.
`active_start_universe` and `universe_count` report the running range.
While `reboot_required` is true, the previous range remains active.

For ordinary sACN, finish each frame with the highest universe in the range.
Its arrival displays the buffered
frame. For synchronized sACN, the synchronization packet displays the frame.
Missing pixels retain their previous values. The panel starts blank.
The optional status display shows the IP address, refresh rate and frame rate.

## Build

Install the Arm GNU bare-metal toolchain with newlib-nano and U-Boot tools
(`mkimage`). Run these commands from this directory. Clean first when
switching projects because H3 libraries share build directories.

```sh
make -f Makefile.H3 clean
make -f Makefile.H3 -j8
```

For remote updates use `orangepi_zero.uImage.gz`. The uncompressed HTTP
build exceeds the 136 KiB firmware limit.
Run `make -C tests` with a host C++23 compiler to check the mapping with an
in-memory panel.

The original project was inspired by
[opi-allwinner-h3-rgb-led-matrix](https://github.com/mrfaptastic/opi-allwinner-h3-rgb-led-matrix).

## Animated hardware test

The command-line animation examples target a single panel. Run from this directory with Python 3 and Pillow installed. Generate a local
preview or stream directly to the receiver's current IP address.

```sh
python3 tests/animate.py --preview sunset.gif
python3 tests/animate.py --target 192.168.1.142 --loops 3
```

For two portrait panels on universes 1–25, turn off the built-in pattern and
run `python3 tests/animate.py --identify both --target 192.168.1.142`.
Expect a red 1 on the left and a green 2 on the right, both with white
arrows pointing up and blue bars below. Use `--identify left` or
`--identify right` to leave the other half black.

Each 12-second loop starts with red, green and blue horizontal bands and a
white line moving left to right. A sailboat then crosses a sunset. Check for
swapped colors, broken rows and gaps in the moving line. The preview shows
full colors. The sender scales channel values to 35% and sends 25 frames per
second over unicast sACN. It sends black and terminates the streams on normal
exit or Ctrl+C. Stop any other sACN source for these universes before testing.

## Timing diagnostics

The sender unicasts all 13 data universes, then multicasts one E1.31 sync packet
to 239.255.249.255 (sync address 63999) on the same interface. Both use UDP
port 5568 and the same source CID. Allow this group through the switch.
Use `--sync-delay-ms 8` to test delivery order. Use `--no-sync` to compare
ordinary sACN after allowing the previous stream to time out.

```sh
python3 tests/animate.py --timing --target 192.168.1.142 --loops 20
python3 tests/animate.py --alignment --target 192.168.1.142 --loops 5
python3 -B tests/test_animate.py
```

Both diagnostics run at 40 frames per second. The timing sweep moves one
column per frame. The pink markers on rows 0 and 31 should line up. The lower
marker occupies universe 13. The alignment pattern sends identical rows and
cycles through four two-second phases, holding still, moving right, holding
still and moving left. Look for a step between rows 15 and 16 during motion
and check whether it persists during the stationary phases. The sender reports
local scheduling overruns. It cannot count frames actually displayed.
Use the live panel for timing because GIF delays have 10 ms resolution.

The Orange Pi Zero H2+/H3 build uses the Cortex-A7 NEON unit on core 0
to encode eight upper/lower pixel pairs at once. Each scan entry holds
PA7 through PA19 in a 16-bit word. Core 1 expands it during the two GPIO
writes for each column. The dual-panel scan buffers occupy 1,008 KiB
in total. One is being scanned, one is available for encoding, and the
third holds the newest pending frame or is spare. A newer submission can
replace a pending frame without blocking network processing.

The watchdog is fed when the refresh counter advances. CPU exceptions
arm the watchdog before writing diagnostics to the serial console.
Invalid Ethernet receive lengths return the descriptor to DMA so
the receiver can process the next packet.

`make -C tests test-neon` uses arm-none-eabi-g++ and qemu-arm to compare
the packed Cortex-A7 path against the original driver for both widths
and duty modes. Emulation verifies output words only. Measure physical
refresh rate and timing on a board.
`make -C tests` also compares every PWM word against a two-pass reference.
Run `build_h3/tests/pairedpwm.elf --bench` for a host-only comparison.

The refresh core scans all 16 row pairs for each of the 84 PWM levels, then
swaps buffers after all levels have been shown. The threshold order spreads
short pulses through the refresh. This reduces the interval between lighting
rows 15 and 16 at a given level from 1,260 row slots to 15. It does not
change the number of pulses for a given color value or the input frame rate.

### Motion width tests

Keep the network stream at 40 fps and the sync delay fixed for both tests.

```sh
python3 tests/animate.py --ramp --target 192.168.1.142 --sync-delay-ms 8
python3 tests/animate.py --cadence --target 192.168.1.142 --sync-delay-ms 8 --loops 4
```

The 42-second ramp shows a single white column. The cyan number gives its
speed in pixels per second. Each stage lasts three seconds at 0, 10, 20, 40,
80, 120 and 0, first going right and then left. Compare the moving line with
the fixed white marks above and below. At 40 fps the three fastest steps move
one, two and three columns per frame. Try tracking the line and then looking
at the fixed marks. Check both stationary holds for a persistent second edge.

The cadence test moves two lines at 40 pixels per second. The cyan lane
advances one pixel every 25 ms. The amber lane advances two pixels every
50 ms. The lanes exchange positions every four seconds. If a difference
follows the color marker, it tracks the update rate. If it stays on one
half, investigate that part of the panel. Both lines are one column wide
in every transmitted frame. The test does not change the GPIO scan rate.

### Desktop video player

Run `./player` from this directory. You can also queue files on launch with
`./player "/path/to/movie.mp4" another.mkv`. Playback starts on **Play**.
The queue and controls reset when the window closes.

- Use **Add files** (Ctrl+O) or drop files onto the preview. Double-click
  a track to start it. Drag to reorder, use Delete to remove a selection,
  and enable **Repeat** to loop the queue.
- Space toggles pause. Ctrl+Left and Ctrl+Right change tracks.
  Click or drag the timeline to seek. Volume and mute affect local audio.
- On startup the player reads the receiver’s active size and starting universe.
  Use **Detect** after changing the receiver address or rebooting the board.
  If detection fails, select the panel and first universe manually. Turn off
  **Send to panel** for local playback or to edit the destination while playing.
  **Panel level** scales transmitted RGB values only. The preview shows
  the panel as viewed from the front before brightness adjustment.
- Choose **Landscape** (64×32), **Portrait CW** or **Portrait CCW** (32×64)
  under **Panel**. Choose the direction you turned the physical panel as
  viewed from the front. The player rotates the transmitted pixels to match
  the existing 64×32 wiring and 13 universes. For a pair of panels choose
  **64 × 64 dual** to send one square frame on 25 universes. The receiver
  handles chain order and tile rotations. The idle preview labels the detected
  panels in connection order. For two portrait panels with the left connected
  first, look for **64 × 64 · Left → Right**. Click **Detect** after a wiring
  change. The guides disappear during playback and are never transmitted.
- Click **Crop** to show the original video next to the output. Drag a
  rectangle to select the area to keep. Drag inside it to move it, or
  adjust the percentage trimmed from each edge. Close the editor with
  **Crop** to keep the selection. Double-click the source or use **Reset**
  to remove the crop.
- Cropping happens before **Aspect** and zoom. Changes apply immediately
  during playback or pause and carry across the queue. Each session starts
  with **H fit** and no cropping.

| Aspect | Framing |
| --- | --- |
| Default | Preserve proportions and center-crop to fill the panel |
| H fit | Match the displayed width, cropping or padding vertically |
| V fit | Match the displayed height, cropping or padding horizontally |
| Scale | Stretch to the selected orientation at 100% and zoom around the center from 25% to 300% |

- Pause keeps the last frame alive. Stop, disconnect and exit send black
  followed by stream termination, so the configured failsafe takes effect.

GStreamer streams the file using one clock for local audio and video.
The sender retains only the latest frame, limits video to 40 fps and
starts sending RGB 8 ms early to allow for the sACN sync delay.
During seeks, the player keeps the last good frame if the decoder returns
a corrupt buffer or an empty YUV surface that would display as green.

On Debian or Ubuntu the desktop dependencies are available with

```sh
sudo apt install python3-pyqt5 libqt5svg5 python3-pil python3-gi python3-gst-1.0 \
  gir1.2-gst-plugins-base-1.0 gstreamer1.0-plugins-base gstreamer1.0-plugins-good gstreamer1.0-plugins-bad \
  gstreamer1.0-libav gstreamer1.0-pulseaudio
```

### Silent command-line video playback

With FFmpeg, ffprobe and Pillow installed, play a one-minute excerpt with:

```sh
python3 -B tests/play_video.py "/path/to/movie.mp4" --target 192.168.1.142 --start 25 --seconds 60
```

The command-line player detects the active layout and start universe over HTTP.
Use `--panels 2 --universe 1` for manual 64×64 playback. Without detection
or overrides it uses one panel and universe 1. The player decodes the selected
interval into memory before streaming. It center-crops to the panel aspect
ratio, uses the video's average frame rate up to 40 fps,
and unicasts RGB video and sync packets directly to the board at 35% brightness
with an 8 ms sync delay. Audio stays
off. The panel clears at the end or on Ctrl+C.

## Panel settings and loss of signal

Open `/config` and use **DMX Node** for panel calibration and failsafe.

**Experimental half-duty PWM** is available for two panels. POST
`{"panel_precision":1}` to `/json/action/pattern` to enable it or send
`{"panel_precision":0}` to return to normal. Read `panel_precision`
from `/json/config/dmxnode` to confirm the active mode. Reboot restores
normal mode. The setting is independent of saved calibration.

Both tiles share OE. The driver blanks the second half of every row shift
and uses up to twice as many PWM pulses. It rounds the 16-bit gamma result
after applying brightness and gain. One pulse is now approximately half as
long. If brightness multiplied by any gain exceeds 50% of full scale
(e.g. 100% brightness and 51% red gain), the driver returns to normal
to avoid clipping. Re-enable manually after reducing the levels.
For comparison, use 25%, 50% and 75% grey with the same saved profiles.
The ramp runs from dark to bright across the whole display, so compare
the two halves using the solid fields or matching bands instead.

For a full-screen comparison, select **50% grey (midtones)** in **Test
pattern**. Look for a brightness step or a tint at the seam. Check **75%
grey (highlights)** for brightness and colour balance and **25% grey
(shadows)** for low-level differences. These are fixed RGB input values
of 128, 191 and 64 respectively, before gamma, gain and brightness.

For two panels, select **Panel matching (grey + RGB)**. Equal grey steps
and primary colours run across the seam. Turn on **Adjust separately** to
edit each physical panel. Panel 1 is connected to the controller and panel
2 is downstream. Settings follow those connectors through wiring changes.
Match the brightest grey with brightness and RGB gains, then use gamma to
match the middle greys. Higher gamma darkens midtones. **Copy panel 1**
resets the second profile to the first. **Save** with separate adjustment
off makes both panels share the first profile. **Return to sACN** ends the test.

For example, POST `{"panel_independent":1,"panel2_gamma_hundredths":211}`
to `/json/action/panel` to preview a second gamma of 2.11. The second
panel uses the same keys as the first with `panel2_` in place of `panel_`.
Use `{"panel_independent":0}` to link the profiles again. POST to
`/json/config/dmxnode` to save instead. The test pattern name is `match`.

Drag a slider or enter a number to preview changes immediately. Preview uses
RAM and persists across page reloads. **Revert** restores the saved calibration
without changing the other form fields. **Save** stores the DMX Node settings
across reboots. Only the calibration controls preview live.
The player scales RGB values before sending. Set its panel level to 100%
when calibrating gamma and use the receiver brightness to limit the output.

| Control | Range | Default | JSON field |
| --- | --- | --- | --- |
| Panel brightness | 1–100% in 0.1% steps | 100% | `panel_brightness_tenths` (10–1000) |
| Gamma | 1.00–3.00 in 0.01 steps | 1.00 (linear) | `panel_gamma_hundredths` (100–300) |
| Red, green, blue gain | 0–100% in 0.1% steps | 100% | `panel_red_gain_tenths`, `panel_green_gain_tenths`, `panel_blue_gain_tenths` (0–1000) |

The receiver interpolates between adjacent 16-bit gamma curves. Nearby
settings can give the same PWM count for a particular input shade.
Older clients can still use `panel_brightness`, `panel_gamma_tenths` and
`panel_red_gain`, `panel_green_gain`, `panel_blue_gain`. These fields
omit the last digit on read and clear it on write. Send only one version
of each setting. Include the entire desired calibration in each preview
because the receiver starts each preview from saved values.

Gamma above 1.0 darkens midtones. Each channel passes through the gamma
curve before gain and brightness are applied. The firmware keeps the original
RGB frame so edits also work in Hold.
Send partial JSON updates to `/json/config/dmxnode`, for example
`{"panel_gamma_tenths":18,"panel_green_gain":90}`. Invalid fields are ignored.

For live preview, POST the desired calibration to `/json/action/panel`.
Each preview starts from saved settings, so send all adjustments together.
POST `{}` to revert. GET `/json/config/dmxnode` reports the active values and
`panel_preview` indicates whether they differ from saved calibration.

The node name is optional. **Status display (OLED)** controls
the separate text display.

| Failsafe | Result on loss of the single sACN source |
| --- | --- |
| Hold last frame | Keep the last published frame |
| Blackout | Turn off every pixel |

Older saved full-on settings now select Blackout. The panel starts blank. Failsafe applies after 2.5 seconds without accepted
RGB data, or immediately on stream termination. The timer covers the panel
as a whole. Losing a single universe while others continue does not trigger
it. Sync packets alone cannot keep the stream alive. The next published
frame resumes normal output. The merge timeout setting applies to multiple
sources and is separate from this timer.

### Built-in test patterns

Choose **Test pattern** in **DMX Node** to override the display immediately,
even without a sender. Colour bars, greyscale and RGB ramps, an 8-pixel grid,
a one-pixel checkerboard, solid red, green and blue, and a 40 fps moving line
use the same live calibration as video. The source and its failsafe continue
in the background. **Return to sACN** displays the latest published frame
or the current failsafe output. Patterns stay active until switched off or
rebooted. Saving calibration never saves the pattern.

POST `{"panel_pattern":"bars"}` to `/json/action/pattern`. Valid names are
`off`, `bars`, `grey`, `ramps`, `grid`, `checker`, `red`, `green`, `blue`,
`sweep`, `match`, `grey25`, `grey50` and `grey75`. GET `/json/config/dmxnode` reports `panel_pattern` separately from
the underlying sACN state.

Use **Refresh** under **Panel output** to see the state and highest channel
value sent to the panel driver. These are also returned by
`GET /json/config/dmxnode` as `panel_state` and `panel_peak`. Stacked mode
also reports `panel_bottom_peak`. Sample `panel_refresh_count` and
`panel_frame_count` twice to measure scan and publication rates. These
counters describe driver output, independent of physical panel connections. The normal animation and video senders
send black before terminating, so Hold will keep black in that case.

The following read-only measurements accumulate from boot.

| Field | Meaning |
| --- | --- |
| `panel_encode_max_us` | Longest PWM encode in microseconds, excluding calibration and mapping |
| `panel_replaced` | Submitted frames replaced before the next scan boundary |
| `panel_partial` | Publications with fewer than all configured universes since the previous publication |
| `panel_rx_errors` | Ethernet receive descriptors rejected for invalid length |

Partial updates remain supported. A delta sender can increase the partial
count intentionally. A missing sync can also combine data from multiple
frames without increasing this count. Compare changes in the counters over
the same playback interval with the same sender.

For a live test, stop other senders, select Hold and set the start universe to 1.
Run `python3 -B tests/failsafe.py --target 192.168.1.142`. It temporarily sets
brightness to 5%, tests calibration, both failsafe modes and recovery, then clears
the panel and restores Hold and the previous calibration.
