# Spectrum sweep (experimental, not flashed)

Tools → Spectrum (`CONFIG_SPECTRUM`) is a receive-only RSSI bar graph centered on the
channel or VFO frequency. It is off for every board except the DM-32UV, where the
board default is on. `python3 tools/build_current.py --without spectrum` leaves it out.

Up/Down selects 16, 32, or 64 points. OK cycles the step through 12.5, 25, 50, 100,
and 250 kHz. The initial choice is 64 points at 25 kHz: 1.575 MHz, one pass in 1.6 s.
The widest step covers 15.75 MHz in the same 1.6 s. Back restores the frequency, mode,
and VFO or channel that was selected on entry.

## Why 40 points per second

A retune of the FD6818, once it is already in FM, is a short bit-banged register
sequence: idle, band words, the two frequency words, bandwidth, and the RX state
(`drivers/rf/fd6818/fd6818.c` `fd6818_set_freq`, `boards/dm32/radio_dm32.c` `rx_tune`).
At 1 µs low and 1 µs high per bit (`docs/spec/hardware-dm32.md` in the RadioFoundry
tree, section 8.1) that bus time is under 1 ms. It is not the limit.

`fd6818_pll_locked()` wants three consecutive reads of register 0x0C bit 9, 1 ms
apart. The normal receive path does not call it. The PLL lock time after a retune
is still an open measurement (hardware-dm32.md 8.5). Zone scan treats an RSSI
reading in the first 25 ms after a retune as belonging to the previous channel
(`RADIO_POLL_MS` in `core/radio/radio_sm.h`, and the zone-scan settle). This sweep
uses that same rule: one accepted reading per status poll, 40 points per second.
Nothing here claims a faster dwell.

The screen redraws at most every 100 ms. The framebuffer is 240×320 with a 4-bit
index per pixel, and only changed rows go out to the panel. Acquisition does not
wait for a full-frame paint.

## What it does to the receiver

The radio task owns the sweep. While it is active the normal status poll and the
10 ms tick return early, so scan, digital modems, APRS, trunking, and the squelch
path do not run on the stepped frequency. The first tune switches the FD6818 to
narrow FM and mutes the speaker. Later steps call `board.radio->rx` only.

PTT, host PTT, and every other request except power-off and standby are dropped.
When the image includes Monitor Scan, the sweep also takes that build's hardware
RX-only gate, which refuses the PA. The gate stays held if restoring the previous
channel fails.

The sweep refuses to start while transmitting, scanning, in hotspot or trunking,
on a broadcast-FM frequency, or on a listen-only band (air-band AM and the
extended NFM range). `tune()` would otherwise rewrite the stored mode on those
bands. A DMR, P25, NXDN, YSF, M17, or D-STAR channel on a normal band is suspended,
measured as FM, and restored on exit.

RSSI is the FD6818 register 0x67 value the firmware already converts with
`dBm = (bits 8:0)/2 - 160`. The bars use a fixed −130 to −40 dBm scale. This is
not a calibrated spectrum analyzer. Adjacent-channel rejection and AGC lag after
a strong carrier are unmeasured.

## Tests

`python3 tools/build_current.py` runs `experimental/spectrum/test.c` on the host
before it fetches the tree. The patched host suite covers the menu
(`uiFlowTest`) and the radio task (`radioFeaturesTest`: step, stored bin, PTT
refused, restore, PTT allowed again). Neither opens a radio.

Do not flash this image to measure the sweep until a signal generator has checked
PLL lock and RSSI settle on the FD6818. The 25 ms dwell is the existing firmware
rule, not a new bench result.

## Measured size

Full DM-32UV image at `1294d99c`, same flags as `tools/build_current.py`,
C-SKY GCC 14.3.0. `CONFIG_SPECTRUM=y` versus `=n`:

| | Flash | RAM |
|---|---:|---:|
| With Spectrum | 859,836 B | 199,256 B |
| Without | 856,264 B | 198,544 B |
| Delta | +3,572 B | +712 B |

RAM free with the feature on is 12,200 B of the 211,456 B region. The static
stack check still passes. These figures are from the host link, not from a radio.
