<p align="center">
  <img src="./screenshot/lothesome-bars.png" alt="The spectrum, in the desktop simulator, on a made-up chord" width="320" />
  <img src="./screenshot/lothesome-oct.png" alt="The 1/3 octaves on pink noise, Slow" width="320" />
</p>

# Lothesome Audio Analyzer *for CardputerZero*

The Tab5 analyzer on the M5Stack CardputerZero: the spectrum from 20 Hz
to the source's Nyquist, the 31 standard 1/3-octave bands, the last ten
seconds as a waterfall, and a sound level meter.

*The screenshots are the desktop simulator on made-up signals
(`LOTHESOME_SIGNAL`) or ALSA's silent null devices, not a microphone.
Every one is under [Screenshots](#screenshots).*

It is built on [CardputerZero/template](https://github.com/CardputerZero/template),
by way of [Errant Moving Map](https://github.com/Sudrien/errant-moving-map)'s
app on it: LVGL 9.5, drawn by LVGL's fbdev driver straight into
`/dev/fb0` on the device, the same app in an SDL simulator on a PC, the
template's nav bar, help popup and Debian/APPLaunch packaging, and the
CardputerZero Store's title line. The arithmetic is the Tab5 firmware's own, from `../m5tab5`,
built unchanged: `main/spectrum.h` and `main/monoring.h`, which
`make -C m5tab5/test` checks.

**It runs on a CardputerZero**, with the Host/Slave warning, and a USB
microphone unplugged giving way to the next (0062). Not yet checked on
one: the jack's microphone as 0064 chooses it.

## What it does

- **BARS** -- one bar per pixel column, 298 of them, 20 Hz to Nyquist,
  on the Tab5's five FFT stages: 2.9 Hz bins at the bottom, 47 Hz at the
  top.
- **1/3 OCT** -- the 31 bands, 20 Hz to 20 kHz, power in each, Fast
  (125 ms) or Slow (1 s). Pink noise reads flat. A band past the
  source's Nyquist is grey.
- **FALL** -- the bars as a strip, and under it ten seconds of waterfall,
  newest at the top.
- **The meter** -- LAeq, LAFmax and LCpeak since the last reset, and the
  time since it, on key 7's page; CLIP, over the source line, when the
  input reaches full scale.
- **The meter page** (7) -- LAeq large, LAFmax, LCpeak and the time
  under it, then what is being listened to: the source, its rate and
  channels, the FFT's resolution, the Host/Slave switch.
- **Settings** (8) -- the view, Fast/Slow, the language, and a meter
  reset. Everything there is kept across restarts.
- The Tab5's seven languages -- English, 简体中文, 日本語, Español,
  Português, Français, Italiano -- `LANG`'s as the app was started, or
  one chosen in the settings, as the Tab5 chooses it.

Levels are dB relative to a full-scale sine, not dB SPL, as on the Tab5.

Not yet: MON (monitoring on headphones).

Nothing is greyed as deaf, as the Tab5 greys under 80 Hz: the built-in
microphone, LinkMems's LMA3729T381-OY3S, is flat to 20 Hz -- its
datasheet's limits are +1/-2 dB at 20 Hz and +/-1 dB from 50 Hz to
1 kHz. Its error is at the top: it rises from about 2 kHz, +2 to +8 dB
at 10 kHz, and the datasheet stops there, so read the built-in
microphone's top octave as high, and anything over 10 kHz as
unspecified.

## Sources

The analyzer uses the first of these it finds, names it on the line
under the title, and key 6 says which kind it is -- and, with more than
one, takes the next:

1. **uac -- a USB microphone** (a USB Audio Class device), on the USB-A
   port or the right USB-C one: a USB-C headset dongle counts. The
   **Host/Slave switch** on the left side must be at **Host**: at Slave
   the board's USB hub is cut off, and the line says *USB off: switch to
   Host*.
2. **bt -- a Bluetooth headset's microphone**, through BlueZ: a
   PulseAudio or PipeWire source, or bluez-alsa's.
3. **mic -- the jack's microphone**, through the ES8389, while
   something is in the 3.5 mm jack. As on the Tab5, the jack senses a
   plug, not a microphone, so plain headphones give an empty spectrum;
   key 6 has the built-in one.
4. **built-in -- the board's MEMS microphone**, through the ES8389.

Built-in and mic are one codec: key 6 sets its `PGAL Select` to `Line
1P` or `Line 2P`, sets it back if anything else moves it (the log
says so), and puts it back as found when the app exits. Only
the codec's left channel is used; its right is on a grounded input.
Setting it needs the `audio` group, and seeing the jack the `input`
group (`sudo usermod -aG audio,input $USER`, then log in again).

Inputs are looked for every two seconds, and at once when a sound card
comes or goes, so plugging one in, pairing one, or taking one away is
picked up: an unplugged USB microphone gives way in a fraction of a
second, one plugged in after a second, while udev sets it up. A choice made with key 6 holds
until that input goes away. An input that gives nothing for a second
and a half is opened again, or, if that fails, given up for the next.

Each source's own sample rate is used; the line shows it when it is not
48 kHz. A stereo source other than the codec is averaged to mono, as
the Tab5's array is. *no sound from ...* means the source has delivered
nothing for two seconds; it is opened again, or another taken, soon
after.

## Keys

Along the bottom, each key's word sits over it, in the screen's
language, the same five on every page; the page's own key is lit.

| Key | |
| --- | --- |
| 4 | The view: BARS, 1/3 OCT, FALL. The word says which is shown; a press shows the next. From another page, back to the analyzer |
| 5 | Fast or Slow, the 1/3 octaves' time weighting. The word says which it is |
| 6 | The input in use: uac, bt, mic or built-in. With more than one, a press takes the next; with one, the word is dimmed |
| 7 | LAeq: the meter page, and from it back |
| 8 | Settings, and from them back |
| Hold Enter 3 s | Reset the meter, on the analyzer and the meter page. A press alone does not, so a stray key can't wipe a measurement |
| Hold ESC 3 s | Exit, from the analyzer. From another page ESC goes back to it |
| F X, Fn + arrows | Scroll the meter page; choose a setting, Enter changes it |
| HELP | The keys, on screen |
| PrtSc | Screenshot to `~/Pictures/Screenshots` |

## Configuration

`/etc/lothesome-analyzer.conf` on the device, `config/lothesome-analyzer.conf`
here (the same file); the app writes what the keys change to
`~/.config/lothesome-analyzer/lothesome-analyzer.conf`, read over it.

```ini
[application]
# auto (LANG's), or en, zh-CN, ja, es, pt, fr, it
language=auto

[analyzer]
# bars, oct or fall: the view at start
view=bars
# the 1/3 octaves Slow (1 s) rather than Fast (125 ms)
slow=no

[audio]
# HP_DET, the jack's plug detection (CM0 GPIO 17), and its level with a
# plug in -- only if no driver reports the jack (on the board one does,
# "ES8389-Audio Headphones", and holds the GPIO)
jack_gpio=17
jack_level=high
```

How the jack is read is in the log at start: on the board, the driver's
switch, `/dev/input/event*` named "ES8389-Audio Headphones" (reading it
needs the `input` group). `libgpiod` 2's `gpioget -c gpiochip0 17`
cannot read GPIO 17 there: the driver holds it as "Headphone
detection".

In the simulator:

- `LOTHESOME_SIGNAL=` a made-up source in place of the devices:
  `sine:1000`, `sine:1000@-6` (dBFS), `pink`, `white`, `sweep`, `chord`,
  `silence` (`src/engine/test_signal.h`). Without it the simulator
  listens to the PC's default microphone.
- `LOTHESOME_JACK=in` or `out` stands in for the jack.
- `LOTHESOME_USB_SYSFS=<dir>` reads the Host/Slave switch from a made-up
  `/sys/bus/usb/devices` (a PC has no such switch, so it is not looked
  for otherwise).
- `LOTHESOME_CONFIG=<file>` reads and writes that config instead of the
  repository's.
- `LOTHESOME_KEYS` types keys, one every 400 ms from a second after start
  (`\n` Enter, `\N` Enter held, `\e` ESC, `\h` HELP, `\u` `\d` up and
  down, `\w` a pause).
- `LOTHESOME_SCREENSHOT_AFTER_MS=<ms>` takes a screenshot that long after
  start and quits.

`LANG=ja_JP.UTF-8 ./lothesome_analyzer` shows a language, unless the
config has chosen one. The simulator
draws text in the device's font, Noto Sans CJK, where the desktop has it
(`sudo apt install fonts-noto-cjk`).

### Translations

The words are marked in the source as the Tab5's are (`_("...")`,
`N_("...")`; see `src/i18n/tr.h`), kept in `i18n/<language>.yml`, and
compiled into `src/i18n/i18n_tab.c` by the Tab5's own tool (0053). From
the top of the repository:

```shell
T="--src cardputerzero/src --yml cardputerzero/i18n --out cardputerzero/src/i18n/i18n_tab.c"
python3 m5tab5/tools/i18n.py $T extract   # new strings into the YAML, as ~
python3 m5tab5/tools/i18n.py $T compile   # the YAML into the table
```

`ctest` fails while the YAML or the table is behind the source. A nav
word has about 54 px; check a new one in every language.

## Screenshots

Every view and state, from `tools/screenshots.sh`, which runs the
simulator once per picture with a made-up signal, or ALSA null devices
named as the board's inputs, and keys typed by `LOTHESOME_KEYS`. Run it
after a desktop build to make them again.

| | |
| --- | --- |
| <img src="./screenshot/lothesome-bars.png" alt="BARS on a chord" width="320" /><br>BARS on a chord | <img src="./screenshot/lothesome-oct.png" alt="1/3 OCT on pink noise, Slow" width="320" /><br>1/3 OCT on pink noise, Slow |
| <img src="./screenshot/lothesome-fall.png" alt="FALL on a sweep" width="320" /><br>FALL on a sweep | <img src="./screenshot/lothesome-view-key.png" alt="4: the next view" width="320" /><br>4: the next view |
| <img src="./screenshot/lothesome-input-uac.png" alt="6: a USB microphone in use" width="320" /><br>6: a USB microphone in use | <img src="./screenshot/lothesome-input-bt.png" alt="6 pressed: a Bluetooth headset" width="320" /><br>6 pressed: a Bluetooth headset |
| <img src="./screenshot/lothesome-input-builtin.png" alt="6 again: the built-in microphone" width="320" /><br>6 again: the built-in microphone | <img src="./screenshot/lothesome-input-mic.png" alt="6 again, a headset in the jack: its microphone" width="320" /><br>6 again, a headset in the jack: its microphone |
| <img src="./screenshot/lothesome-meter.png" alt="7: the meter page" width="320" /><br>7: the meter page | <img src="./screenshot/lothesome-settings.png" alt="8: the settings" width="320" /><br>8: the settings |
| <img src="./screenshot/lothesome-settings-lang.png" alt="A language chosen there" width="320" /><br>A language chosen there | <img src="./screenshot/lothesome-reset.png" alt="Enter held: the meter reset" width="320" /><br>Enter held: the meter reset |
| <img src="./screenshot/lothesome-usb-off.png" alt="The Host/Slave switch at Slave" width="320" /><br>The Host/Slave switch at Slave | <img src="./screenshot/lothesome-help.png" alt="HELP" width="320" /><br>HELP |
| <img src="./screenshot/lothesome-help-meter.png" alt="HELP on the meter page" width="320" /><br>HELP on the meter page | <img src="./screenshot/lothesome-help-settings.png" alt="HELP in the settings" width="320" /><br>HELP in the settings |
| <img src="./screenshot/lothesome-ja.png" alt="Japanese" width="320" /><br>Japanese | <img src="./screenshot/lothesome-fr.png" alt="The settings in French" width="320" /><br>The settings in French |

## Building

As the template: see its README for the host packages. From this
directory:

```shell
cmake --preset linux-x86-64                 # or darwin-arm64, ...
cmake --build --preset linux-x86-64-dbg
ctest --test-dir build/linux-x86-64 -C Debug  # the engine, the USB switch, the translations
LOTHESOME_SIGNAL=chord ./build/linux-x86-64/Debug/lothesome_analyzer
tools/unplug-test.sh                          # a USB microphone pulled out (needs libasound2-dev)

cmake --workflow --preset cp0-cross-package   # dist/lothesome-analyzer_0.1.0_arm64.deb
REMOTE_USER=<user> REMOTE_HOST=<device-ip> ./deploy.sh
```

The cross build downloads the template's BSP sysroot on first configure.
The analyzer's sources come from `../m5tab5` (`LOTHESOME_TAB5_DIR`), so
build it inside this repository.

Or let GitHub build it: `.github/workflows/cardputerzero.yml` runs on a
`v*` tag, testing and packaging the app and adding the `.deb` to that
tag's release beside the Tab5 firmware -- Errant Moving Map's workflow,
renamed. The package's version is the tag's.

`czdev publish` (m5stack/CardputerZero-AppBuilder), from this
directory, takes the `.deb` and the `store` section of
`app-builder.json`, read then, so a change to the listing needs no new
package. Before uploading it runs the store's own policy, CardputerZero/packages'
`.github/scripts/store_meta_policy.py`: among others, `summary` at most
80 characters, 1 or 2 categories from its list, a 4-character share code
unique in the store, at most six 320 x 170 screenshots. The template's
validator does not check these. The first release of an app is merged by
a person, after a video of it running on a device in the pull request.

## Licence

MIT. The template is M5Stack's, MIT (`LICENSE`); its fonts are under
their own licences (`assets/fonts/LICENSE.txt`). The title line's art --
the clock's and battery's tabs, the Ethernet mark -- is the CardputerZero
Store's, M5Stack's, MIT (`src/view/widgets/store_assets/`). The package carries
LVGL's and miniaudio's licences, which are built in.
