# Orange Pi Zero HUB75 pixel mapper

This bare-metal H3 firmware drives one 64×32 RGB panel with A–D row addressing.
See the [H3 GPIO assignments](../lib-rgbpanel/src/h3/rgbpanel.cpp#L47).
Core 1 refreshes the panel while the main core receives sACN (E1.31).

## Pixel layout

Send RGB triples in row order, starting at the top left and moving right.
Each universe starts on a red channel. The mapping is fixed at build time.

| Universes | Channels used per universe | Pixels per universe |
| --- | --- | --- |
| 1–12 | 1–510 | 170 |
| 13 | 1–24 | 8 |

For ordinary sACN, send universe 13 last. Its arrival displays the buffered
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

The build produces `orangepi_zero.uImage` and `orangepi_zero.uImage.gz`.
Run `make -C tests` with a host C++23 compiler to check the mapping with an
in-memory panel.

The original project was inspired by
[opi-allwinner-h3-rgb-led-matrix](https://github.com/mrfaptastic/opi-allwinner-h3-rgb-led-matrix).

## Animated hardware test

Run from this directory with Python 3 and Pillow installed. Generate a local
preview or stream directly to the receiver's current IP address.

```sh
python3 tests/animate.py --preview sunset.gif
python3 tests/animate.py --target 192.168.1.142 --loops 3
```

Each 12-second loop starts with red, green and blue horizontal bands and a
white line moving left to right. A sailboat then crosses a sunset. Check for
swapped colors, broken rows and gaps in the moving line. The preview shows
full colors. The sender scales channel values to 35% and sends 25 frames per
second over unicast sACN. It sends black and terminates the streams on normal
exit or Ctrl+C. Stop any other sACN source for these universes before testing.
