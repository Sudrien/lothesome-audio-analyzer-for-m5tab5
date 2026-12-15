# Lothesome Audio Analyzer *for M5Tab5 and CardputerZero*

A live audio analyzer for the M5Stack Tab5 and CardputerZero: spectrum
from 20 Hz to the source's Nyquist, a 1/3-octave RTA, a waterfall, and a
sound level meter.

![The analyzer's screen, rendered on a host](docs/mockup.png)

## Building

Rev 2 Tabs (ST7121 panel) only. ESP-IDF 6.1 or later:

```
cd m5tab5
idf.py build flash monitor
```

The analyzer itself is an ELF, run in a feckless box; the .bin is only
the loader. The build makes the ELF in `build/elf/`, embeds it in the
.bin, and copies it to `build/lothesome_analyzer.app.elf`, beside the
.bin. Each release also publishes it alone, for a launcher on the same
[feckless ABI](https://github.com/Sudrien/feckless-libs-for-m5tab5/tree/main/components/feckless_abi)
(feckless-libs' `main`, as pinned in `m5tab5/main/idf_component.yml`).

## Sources

The analyzer uses the first of these it finds, and names it at the top of
the screen:

1. **A USB microphone** on the USB-A port, directly or through a hub.
   The label shows its sample rate when it isn't 48 kHz
   and its dynamic range from its bit depth: 98 dB for 16-bit, 146 dB
   for 24-bit.
2. **A headset on the 3.5 mm jack.** The jack senses a plug, not a
   microphone, so plain headphones give an empty spectrum.
3. **The two built-in microphones.**

The built-in microphones and the jack hear nothing below 80 Hz; that part
of the axis is marked with a red line at -90 dBFS.

**MON**, in the settings, sends the source to headphones on the jack or a USB
headset, at a fixed volume. It is off at power-up; while it is on, MON
shows beside the fps. A USB microphone is passed straight
through to the USB output: its own channels, so a stereo one stays
stereo, at 16 bits.

## Views

The gear, top right, opens the settings, the whole screen: the three
views, **FAST/SLOW**, **MON** and the language -- English, 简体中文,
日本語, Español, Português, Français or Italiano, kept across a power-off
-- and under them the libraries the firmware is built from. Drag the screen up and down to scroll it; tap
**BACK** or the gear to close it, and a view chosen there is drawn. The
graph pauses while the settings are up; the meter keeps measuring.
Under a launcher (Avoidant, or the analyzer installed in a launcher's
slot) the settings' header has **TO LAUNCHER**, which goes back to it.

- **BARS** -- the spectrum, one bar per pixel column. Bass is finer but
  slower to respond: 2.9 Hz resolution over a third of a second at the
  bottom, 47 Hz over 21 ms at the top.
- **1/3 OCT** -- the 31 standard bands, 20 Hz to 20 kHz. Pink noise reads
  flat. **FAST/SLOW** picks 125 ms or 1 s averaging; use Slow for pink
  noise. The one in use shows beside the fps. A grey top band means the
  source's sample rate cuts it short.
- **FALL** -- the last ten seconds as a waterfall, newest at the top.

## The meter

Under the title:

- **LAeq** -- A-weighted average since the last reset
- **LAFmax** -- highest A-weighted Fast (125 ms) reading
- **LCpeak** -- highest C-weighted sample

**Hold a finger on the screen for half a second to reset.** A tap does
not, so a stray touch can't wipe a measurement; changing source does
reset. **CLIP** means the input hit full scale, so the readings are low.

Levels are dB relative to a full-scale sine, not dB SPL. Converting to
SPL needs a calibrated acoustic reference (see the calibration section
of the [original project](https://github.com/Sudrien/m5tab5_spectrum_analyzer)).

## On the CardputerZero

The same analyzer -- BARS, 1/3 OCT, FALL and the meter, from the same
`main/spectrum.h` -- as an app for the M5Stack
[CardputerZero](https://docs.m5stack.com/en/CardputerZero): a USB
microphone, a Bluetooth headset's, the built-in one, or a headset's on
the jack, chosen with a key. Sources, keys, configuration and building
are in [`cardputerzero/README.md`](cardputerzero/README.md).

## Credits

A C port of
[m5tab5_spectrum_analyzer](https://github.com/Sudrien/m5tab5_spectrum_analyzer)
(kept in `original/`), built on
the feckless drivers and graphics handler from
[feckless-libs-for-m5tab5](https://github.com/Sudrien/feckless-libs-for-m5tab5)
and [esp-dsp](https://components.espressif.com/components/espressif/esp-dsp).
How it works: `ARCHITECTURE.md`.

## Development

`make -C m5tab5/test` runs the host tests. `make -C m5tab5/test/render` draws each view
to a `.ppm` on a PC, and the settings, at the top, halfway and at the
end; it needs one
`idf.py build` first, for the font, and cmake.

## Licence

MIT. See `LICENSE`. The firmware also contains ESP-IDF, esp-dsp,
Espressif's LCD, touch and USB components, the feckless libraries and the
Ark Pixel, Galmuri (OFL-1.1) and Arabixel Basic (CC BY 4.0) fonts. The
foot of the settings lists each, at the version the build used, with its
licence.
