# Architecture

What the code is and why it is that way. `CLAUDE.md` has the rules for
changing it.

## The program

The overview, as the code is now; the entries below say how it got so.
(The four steps this section had at first, 64 bars from one FFT in one
task, are 0001's sketch.)

**On the Tab5** the analyzer is an ELF, `main/analyzer.c` built in
`elf/`, run in a box (RISC-V user mode, the `umode` entries at the end)
on core 1. `main/standalone.c`, the .bin's `app_main()`, only brings the
board up on core 0 and loads it; a launcher on the same feckless ABI
can load the published ELF instead. Two tasks:

1. **Capture**, on core 0 above the drawing (`capture_task()`): 120
   frames at a time from the first source there is -- a USB microphone,
   a headset on the jack, else the two array microphones -- to mono at
   24-bit scale. `feed()` writes them to stage 0's ring, halves them
   four times into stages 1 to 4 (0032), and runs the sound level meter
   on every sample (0014), publishing its readings. MON sends the same
   chunk to headphones (0030), or a USB microphone's own frames back out
   to USB (0034).
2. **Drawing**, in a loop: `capture()` waits for 256 fresh samples
   (`FRAME_HOP`) and takes the newest 1024; `fft()` runs each of the
   five stages' windows through esp-dsp; `render()` gives each pixel
   column of BARS its bins from the stage fine enough for it (2.9 Hz at
   the bottom, 47 Hz at the top), or each of 1/3 OCT's 31 bands its
   power, through the ballistics, and repaints only the rows that
   changed; `waterfall_push()` adds FALL's rows by the clock; and the
   columns touched are blitted. The settings (0051) are a screen over
   it; while they are up the graph is not drawn, but the meter goes on.

`main/spectrum.h` is all of the arithmetic and none of the hardware,
host-tested by `test/`; `main/analyzer.c` is the reverse.

**On the CardputerZero** (`cardputerzero/`, 0054 on) the same
`spectrum.h` and `monoring.h` run unchanged on Linux, in an LVGL app on
CardputerZero/template: `src/engine/analyzer_engine.c` drives them step
for step as `analyzer.c` does; `src/render/analyzer_draw.c` draws the
graph whole each frame into an image; `src/platform/audio_capture.cpp`
is the capture, through miniaudio -- a USB microphone, a Bluetooth
headset's, or the ES8389 codec's built-in or jack microphone, key 6
choosing among them (0060 to 0062). The rest -- the title line, the nav
bar's keys, the meter and settings pages, the translations -- is the
template's MVVM, by way of Errant Moving Map's app.

## Numbering

The patches are a series from 0001. Each one's number and subject is a
heading below, and the next patch takes the next number.

### 0001 -- original/Tab5_SpectrumAnalyzer.ino, verbatim

The Arduino sketch, as the reference every later patch is read against.

### 0002 -- the port

From the sketch to ESP-IDF, on feckless-drivers v0.2.0,
feckless-graphics-handler v0.1.0 and esp-dsp. What changed, and what
could not stay the same:

**The samples are 24-bit scale.** M5Unified handed the sketch 16-bit
samples. feckless-drivers' capture hands back int32 at 24-bit scale --
16 bits shifted up, for the built-in pair -- so full scale is 2^23 and
`SPECTRUM_SAMPLE_FULL_SCALE` says so. The resolution is the same.
`test/spectrumtest.c` checks that a full-scale, bin-centred sine at that
scale reads 0 dBFS within 0.1 dB, and -20, -40 and -80 likewise.

**Mono is the average of the two microphones.** The sketch asked
M5Unified for mono and did not say how it got it. Averaging two mics a
short distance apart cancels a little at the frequencies where their
paths differ by half a wavelength; one channel alone is the alternative
if that shows.

**Capture keeps playback running.** The ES7210 and the ES8388 share an
I2S port, and capture re-clocks the playback channel rather than
opening a second one (feckless-drivers' `audio_out.h`). So the analyzer
calls `audio_out_init()` at 48 kHz and never writes to it.

**The FFT is esp-dsp's, the window is ours.** esp-dsp has Hann,
Blackman and others, but no Hamming, and the sketch's 0.54 coherent
gain is Hamming's. `s_window` is computed once at boot.
`dsps_fft2r_fc32()` is unnormalised, as arduinoFFT was, so the
full-scale magnitude formula is unchanged.

**Drawing goes into a shadow buffer, then to the glass.** M5GFX wrote
rows to the panel directly. gfx draws into a PSRAM shadow and
`gfx_blit()` copies bands of rows to the panel. The delta rendering is
the sketch's: a row's colour depends on its height, never on a bar's
level, so a growing bar paints only its new rows. The blit is of the
row range all bars together touched, full width.

**Landscape costs a transpose.** The panel is portrait. In landscape a
logical row is a panel column, so each blit is gathered through a
transpose (feckless-graphics-handler's `gfx.h`). Busy music touches most
of the graph's height every frame, which makes that transpose most of a
1280 x 600 region per frame. This is the first number to look at in the
log's `draw` figure if the framerate is under the capture ceiling.

**Rotation is a guess.** The sketch's `setRotation(3)` put it the right
way up against the case printing. `ANALYZER_ROTATION` is
`GFX_ROT_270`, which may or may not be the same landscape: if it boots
upside down, it is `GFX_ROT_90`.

**Text is Ark12.** M5GFX's 6x8 font at size n was 8n pixels; Ark12 is
12 pixels a scale step, so the title is 36 px where it was 32, and
every label is 24 px where they were 16 or 24.

### Not verified on a board

Nothing here has been built against ESP-IDF in the session that wrote
it; `analyzer.c` compiled on the host against stub headers only. The
things most likely to need a second look:

- **esp-dsp on silicon v1.3.** `dsps_fft2r_fc32()` selects its P4
  assembly when `CONFIG_DSP_OPTIMIZED`. If the FFT faults or returns
  garbage, `CONFIG_DSP_ANSI=y` in `sdkconfig.defaults` (then
  `rm sdkconfig`) takes the plain-C path and settles which it is.
- **The rotation**, above.
- **`draw` time in landscape**, above.

### 0003 -- capture in a task of its own, into a ring

The first board run of 0002 answered the three open questions. esp-dsp's
P4 FFT runs on silicon v1.3, 0.5 ms a frame. `GFX_ROT_270` is an
acceptable way up. And draw is 25-44 ms a frame, about 28 fps against a
47 fps capture ceiling: the landscape transpose, as predicted.

The same log showed a second problem: "capture 4 ms". Reading 1024 frames
at 48 kHz cannot take 4 ms unless most of them were already waiting --
and the only thing they wait in is the I2S DMA, 8 x 120 frames, 20 ms.
During a 30 ms draw it wrapped. So each window was whatever survived in
the DMA spliced to what came after: a discontinuity inside every FFT,
which smears a tone's energy into its neighbours. It did not make the
display lag -- the DMA is too small to fall behind by more than 20 ms --
it made it wrong.

A capture task now reads one DMA buffer (120 frames) at a time, for as
long as the program runs, averages to mono and appends to `monoring.h`'s
4096-sample ring. It is pinned to core 1 at priority 5, so no draw on
core 0 can hold it up. The drawing loop copies out the newest 1024
samples once at least 256 new ones have arrived (FRAME_HOP, 5.3 ms) and
draws them. The window is always contiguous and always current; frames
overlap when drawing is fast; the framerate is now set by drawing alone.

The log's "capture" figure now means the wait for FRAME_HOP new samples,
not the read, so it reads near zero while drawing is the slow part.

`monoring.h` is one writer, one reader, no lock: the writer publishes
its count with a release store after the samples, the reader acquires
it. spectrumtest checks the copy across the ring's wrap and the count's.

Expected on the board: framerate unchanged (still draw-bound, ~28),
"capture" near zero, and a pure tone narrower than before. The
landscape draw cost is the next patch's business.

### 0004 -- the axis starts at 80 Hz

`SPECTRUM_LOG_MIN_HZ` is 80, not the sketch's 50: on the board the array
microphones only start differentiating frequencies at about 80 Hz, so
the bars below it spent a sixth of the width on nothing resolvable. The
64 bars now span 80 Hz to 24 kHz, about 9.3% each instead of 10%, and
the first frequency label is 80 rather than 50. No other number moved.

### 0005 -- the boot banner

The first line app_main() prints, as the player's does:

    W (...) analyzer: === Lothesome Audio Analyzer === <version>, IDF <ver>, built <date> <time>

Everything above it in a log is the ROM, the bootloader and IDF's own
startup; everything below is this program, so it is the line to start
copying from. The version is `git describe` of the tree that was built,
with -dirty when it had changes, which is what matches a log to the
source a backtrace has to be decoded against. ESP_LOGW so it survives a
build with the info level turned down.

The player also lists, under its banner, any sdkconfig.defaults key the
build's sdkconfig disagrees with (its cmake/defaults_check.cmake). Not
here yet.

### 0006 -- landscape drawn onto the panel's own rows

With capture off the critical path (0003), draw was nearly all of
every frame: 17-23 ms in a quiet room, at GFX_ROT_270. That angle keeps
gfx's shadow buffer in landscape rows and sends each blit through a
gather-transpose, because a band of landscape rows is a band of panel
columns (feckless-graphics-handler's gfx.h calls it the expensive
angle).

So gfx stays at GFX_ROT_0 now, its shadow in the panel's own order, and
`landmap.h` says where each landscape pixel lands. The mapping is the
inverse of gfx's 270 gather -- px = ly, py = 1279 - lx -- so the picture
on the glass is the one 0002 showed, the way up already accepted on
the board. spectrumtest checks it against that gather for every pixel.

What it buys: a bar, being a run of landscape columns, is a run of
panel ROWS. Its changed landscape rows are one contiguous span of each
of them, so repaint_rows() works the colours out once and memcpy()s
them into each of the bar's 16 panel rows, and the blit of the frame's
dirty columns is a plain, contiguous band of panel rows. No transpose
anywhere.

What it costs: gfx's text calls draw upright on the panel, so this
file draws its own text from the Ark12 glyphs (land_text()), turned.
ASCII only, which is all the analyzer writes; no right-to-left, no
fullwidth, no ellipsis. gfx_fill_rect() still does the filling, through
land_fill().

The dirty range is now a range of landscape columns rather than rows:
the leftmost to the rightmost bar that changed. With every bar moving,
that is the graph's width, 1150 or so panel rows of 720 -- the same
pixel count the transposed blit moved, but copied straight.

Checked on the host by including analyzer.c in a harness with gfx
stubbed onto a plain 720 x 1280 buffer, drawing the static layout, forty
frames of a synthetic spectrum and the fps line, and reading the buffer
back through landmap.h: the landscape picture comes out whole and the
right way round. Not on a board yet. The figure to compare is the log's
"draw", against 0005's 17-18 ms in a quiet room -- and against a run
with music playing, which neither has had.

### 0007 -- a headset on the 3.5 mm jack

feckless-drivers' capture has had the jack's microphone since the
player's 5206: `AUDIO_CAPTURE_HEADSET`, the ES7210's fourth channel,
which only reaches the P4 in TDM -- the same TDM capture the array uses,
so the switch is an end and a begin, not a reconfiguration of the port.
The capture probe lines in every board log so far have shown that slot
(3) live.

The capture task now owns the source. Every 250 ms it asks
`audio_out_headphones()`; when the answer changes it ends the capture
and begins the other one, and publishes the choice. The drawing loop
names it on screen, between the title and the fps, whenever it changes.

Two things differ between the sources, and both are dealt with in the
task so spectrum.h does not change:

- **Channels.** The array is stereo and averaged to mono; the jack is
  mono already, one int32 per frame.
- **Scale.** The array arrives at 24-bit scale, the jack as 16-bit
  values. The jack's samples are multiplied by 256 on the way into the
  ring, so SPECTRUM_SAMPLE_FULL_SCALE (2^23) is the full scale of both
  and dBFS means the same thing whichever is showing.

The jack senses a plug, not a microphone. Plain headphones switch it to
the jack and show an empty spectrum labelled "headset jack", which is
what is there. If the headset capture is refused, the task goes back to
the array and says so in the log.

For a few milliseconds after a switch the 1024-sample window holds the
end of one source and the start of the other. That is one or two frames
of a seam, once per plug.

### 0008 -- a USB microphone

A UAC microphone on the USB-A port, through feckless-drivers' uac.c:
`uac_mic_open()`, `uac_mic_read()`, `uac_mic_gone()`, the path the
player's recorder uses (its 5207). app_main() brings the port up --
usbhost_init(), uac_init() before the port starts, as usbhost.h
requires, then usbhost_start() -- and a failure there leaves the
built-in mics and the jack working.

The capture task prefers USB over the jack over the array. When a mic
is announced it opens it, and only then ends the ES7210 capture; when
the mic is reported gone it closes it and begins the ES7210 again. A
mic the driver refuses (no 16-bit PCM alternate, say) is not retried
until uac_generation() says something was plugged or unplugged.

**The sample rate is the mic's.** uac.c takes 48 kHz if offered, else
44.1, else the highest. spectrum.h gained spectrum_band_at() and
spectrum_freq_x_at(), which take the rate; the bars span 80 Hz to that
rate's Nyquist, and frequency labels above it are not drawn.
spectrum_band() and spectrum_freq_x() are the 48 kHz case, and
spectrumtest checks that they still are, and that the bands stay in
order and reach Nyquist at 16, 22.05, 32, 44.1 and 48 kHz.

When the source changes and the rate with it, the drawing loop rebuilds
the bands and repaints the graph (layout_for_rate()), and every bar
starts again from the floor. The capture task writes the rate and the
label before the source, so the loop never sees a new source with the
old rate.

The window is still 1024 samples, so at a lower rate it is longer --
64 ms at 16 kHz -- and the bins are narrower: 15.6 Hz instead of 46.9.
FRAME_HOP is still 256 samples, which at 16 kHz is 16 ms, so a 16 kHz
mic redraws at no more than about 62 fps.

Samples are 16-bit, one or two channels; two are averaged, and both are
scaled by 256 to the 24-bit full scale, as the jack's are (0007).

The label is "USB <product>", with the rate added when it is not 48 kHz.

The registry's usb_host_uac, not the player's vendored copy with its
descriptor-parser fix (5026), is what this builds against. A headset
that the player handles and this does not is the first thing to
suspect that for.

### 0009 -- a picture in the README

`docs/mockup.png` is the screen as `analyzer.c` draws it, made off the
board: analyzer.c included into a host harness with gfx reduced to a
plain 720 x 1280 buffer and every ESP-IDF and driver call stubbed, the
static layout and the source label drawn, forty frames of a synthetic
spectrum rendered, and the buffer read back through landmap.h into a
1280 x 720 image. The same harness is how 0006's mapping was checked.

So it shows the firmware's layout, text and colours exactly, and a
spectrum that was never measured. The README says so under it. The
harness is not committed: it leans on the player's texttest stubs and
on stub headers written for the occasion, and is more scaffolding than
it is worth keeping. A photo of the board is the better picture, when
there is one.

### 0010 -- the right headset slot, and the program's own name

The first board run with a headset found two things.

**The headset was a slot of silence, and the array half the array.**
Not a wrong slot number here: the capture channel is an I2S slave on
clocks already running, and when it is enabled it can start anywhere in
the four-slot frame. The probe showed slot 0's silence at position 0 on
boot, then at 1 after the USB mic came out, then at 3 after the jack
went in. feckless-drivers v0.3.0 finds that silent slot at each capture
begin and takes every slot relative to it (its patch 0005); this patch
asks for v0.3.0. The cost is about 150 ms after each source switch
before samples arrive, which the drawing loop already waits out.

**The title said "Tab5 Spectrum Analyzer"**, the sketch's. It is
"Lothesome Audio Analyzer" now, and docs/mockup.png is redrawn with it.

And one cosmetic: USB product strings come space-padded ("C-Media USB
Headphone Set  "), so the label and the log line trim them.

### 0011 -- the libraries' new names

feckless-drivers and feckless-graphics-handler are -for-m5tab5 now,
not -for-tab5 (the TODO in b714150). The two git: URLs in
main/idf_component.yml, and the names in README.md and CLAUDE.md,
follow. Component names and tags are unchanged.

### 0012 -- a bar per pixel column

The 64 bars become 1170, one per column of the graph, with no gap
between them. `spectrum_band_n()` takes the bar count, since the count
is the graph's width; `spectrum_band_at()` keeps `SPECTRUM_BARS` for the
tests.

A wide bar is now the largest of its bins, not their mean. With 64 bars
the top bar averaged ~170 bins, so a tone there read some 45 dB under the
same tone in a one-bin bar; the largest reads a tone at its level
anywhere. Noise reads a little higher where a column spans several bins.

The display now shows everything the FFT resolves, and no more: a bin is
46.9 Hz, so below about 9.6 kHz a column is narrower than a bin and is
interpolated between two. The low end's resolution is
`SPECTRUM_FFT_SIZE`'s to give, not the display's.

### 0013 -- down to 20 Hz, on a bass FFT of its own

The axis starts at 20 Hz. A bin of the main FFT is 46.9 Hz, so the
capture task also low-passes each chunk and keeps every 16th sample
(`spectrum_decim()`, a 511-tap Blackman-windowed sinc, only the outputs
computed), into a second ring. Each frame runs the same 1024-point FFT
on that ring's newest window: 3 kHz, 2.9 Hz bins, 341 ms. A band wholly
under 1.2 kHz -- 0.8 of the decimated Nyquist -- reads it
(`spectrum_band_t.bass`).

The filter is flat to 0.05 dB below the split, and what would fold back
below it is at least 70 dB down; a bin-centred tone through it reads its
dBFS on the bass FFT within 0.1 dB. `test/spectrumtest.c` checks all
three. The bass is slower than the treble by its window, which is the
price of the resolution, not a defect.

Each source has a floor, `k_source_floor_hz`: 80 Hz for the array (0004)
and the jack, 20 Hz for USB. Below it the graph is filled grey and its
columns are not drawn, so a deaf region does not read as silence. A
source change now always rebuilds the layout, since the floor can move
without the rate.

### 0014 -- LAeq, LAFmax, LCpeak

A sound level meter in `spectrum.h`, fed by the capture task with every
mono chunk, beside the decimator: on the samples, because LCpeak needs
every one and Fast and Leq are defined on the weighted signal (IEC
61672-1), and an FFT window neither sees every sample nor weights them
evenly.

A and C weighting are biquads from the standard's analog poles by the
bilinear transform, each pole prewarped, the cascade set to 0 dB at
1 kHz: C is two, A three. `test/spectrumtest.c` holds both to class 1 at
44.1 and 48 kHz and to 0.1 dB up to 1 kHz, and runs sines through the
float filters for LAeq, LAFmax, LCpeak, Fast's 34.7 dB/s fall and Leq's
energy average. The transform's bend near Nyquist is the weak point:
+0.85 dB at 8 kHz and -3 dB at 16 kHz at 48 kHz, within class 1 but not
much inside it. A higher-order fit would do better.

Levels are dB re a full-scale sine (AES17), so a full-scale sine reads 0
on all three and agrees with the bars; LAeq sums in double, which stays
exact for days. A sample at 0.999 of full scale sets CLIP.

The capture task is the meter's only writer: it publishes the readings
after each chunk and does a reset the drawing loop asks for. The drawing
loop redraws the line four times a second, and reads touch (feckless-
drivers' `touch.h`, already in v0.3.0) at 20 Hz. A reset is a press held
half a second, not a tap: the player found this panel reporting presses
nobody made (feckless-drivers' `touch.c`, 0503). A source change
re-initialises the meter, since a reading across two gains means
neither.

The graph's top moves from 70 to 104 to make room for the line.

### 0015 -- the waterfall

A second view: the bars as a 140 px strip, and under them a waterfall
of the last 10.5 s, newest at the top, one column per bar column so the
two share the frequency axis. Each column's level is the frame's
unsmoothed one -- the ballistics are for the bars -- through a 256-entry
table of `spectrum_heat_rgb()`, an inferno-like map whose lightness
rises the whole way, so it reads without colour vision.

Rows are time: `spectrum_wf_rows()` owes 40 a second by the clock and
carries the fraction, so a slow frame paints several identical rows and
the time labels stay true at any framerate. `test/spectrumtest.c` checks
both the map and the row count at 7 to 120 fps.

Scrolling is a `memmove` along each panel row: a landscape column is a
panel row (0006), and the waterfall is a contiguous run of it, so one
row down is 1090 moves of 844 bytes in the shadow. A ring was weighed
and dropped. `gfx_blit()` sends whole panel rows and the DPI driver
takes a source exactly as wide as the rectangle, so a ring would have to
be unrolled into the shadow in order every frame -- the same bytes. And
the bars already dirty nearly every column each frame, so the waterfall
adds no blit, only the move.

The graph ends 90 px from the right in waterfall mode, for a colour key
labelled every 30 dB; the strip's dB ticks go to 30 dB steps too. The
two mode buttons take the top right, so the source label stops short of
them and the fps moves under them. Touch is turned to 270 to match
`landmap.h`; a press that lands on a button chooses that mode and
cannot also reset the meter, whose half-second hold still works
anywhere else.

### 0016 -- one-third octaves

A third view, between the bars and the waterfall: the 31 bands of IEC
61260-1, base ten, 20 Hz to 20 kHz, drawn as evenly spaced bars with the
octave centres labelled.

A band is the POWER in it, not the largest bin (0012's rule for the
bars): every bin it covers, weighted by how much of that bin's width is
inside the band, scaled by Parseval to dB re a full-scale sine like the
meter. That is what makes pink noise flat. `test/spectrumtest.c` checks
the centres, a tone's level in a band of the main FFT, and that white
noise rises exactly 1 dB a band within each FFT. Bands wholly under the
1.2 kHz split read the bass FFT, so 1 kHz is a bass band and 1.25 kHz
the first of the main one.

Each band's mean square is time-weighted Fast or Slow (IEC 61672,
125 ms or 1 s) in place of the bars' cosmetic attack and release; the
peak marker holds and sinks as the bars' does. A FAST/SLOW button under
the mode buttons switches it, and the averages carry across the switch.

The mode buttons are three of 112 px, BARS / 1/3 OCT / FALL: "1/3 OCT"
is 98 px of Ark12 at label scale. A band whose top edge is past the
source's Nyquist is drawn grey: the 20 kHz band at 44.1 kHz. A band
whose centre is under the source's floor is greyed like the columns.

`render()`'s bar painting moved into `paint_bar()`, shared by the
columns and the bands, and `repaint_rows()` takes the grey.

### 0017 -- label buffers GCC can bound

0015's time labels and 0016's dB ticks wrote `%d` into 8-byte buffers.
Neither loop has a bound GCC can see -- the time loop ends on a pixel
test, and 0016 made the tick step a runtime value -- so an `-O2` build
inlines `draw_static()` into `layout_for()` and fails on
`-Werror=format-truncation`. The host test never builds analyzer.c, so
nothing here caught it. Both buffers are 16 bytes, room for any int.

### 0018 -- test/render, the screen on a PC

`main/analyzer.c` included whole into `test/render/render.c`, against
`test/render/stub/` for ESP-IDF, FreeRTOS, esp-dsp and the feckless
libraries: a real 720 x 1280 shadow buffer, a plain radix-2 FFT in
esp-dsp's place, and no-ops for the rest. The harness does app_main()'s
setup and drives the frame the way its loop does -- feed(), capture(),
fft(), render(), waterfall_push() -- at 45 fps on ten seconds of room
noise, hum, chords, a sweep and a clap, then reads the buffer back
through `landmap.h` and writes the landscape picture as a PPM. Each view
at 48 kHz for a USB microphone, 1/3 octave at 44.1 kHz, and each view
for the built-in microphones.

It is how the screen was first seen before flashing, and it found
0019's bug the first time it ran. Not in CI: the Ark12 font comes from
feckless-graphics-handler, which is in `managed_components` only after
an `idf.py build`; `ARK12=` points it elsewhere.

### 0019 -- the 20 Hz band, heard

0016 greyed a 1/3-octave band when its centre was under the source's
floor. The 20 Hz band is centred on 19.95 Hz, so with a USB microphone,
whose floor is 20 Hz, the band it can hear was greyed. Now a band is
greyed when its TOP EDGE is at or under the floor: 20 Hz is live on USB,
and on the built-in microphones (80 Hz) 63 Hz is grey and 80 Hz live.
Found by test/render (0018).

### 0020 -- what a source cannot hear, outlined

0013's dark grey fill for the part of the axis under a source's floor
read as a fault on screen: an unlabelled near-black block. Now it is an
empty outline from the baseline to -80 dBFS (`DEAF_DBFS`), in the base
line's grey: a bar with nothing in it. In the 1/3-octave view each deaf
band gets its own, in its slot; in the bars and the waterfall's strip,
where the columns are a pixel wide, one box spans the deaf columns. The
waterfall under the strip keeps the dark fill, having no level axis for
a box to stand on. Seen in test/render's `*-builtin.ppm`.

### 0021 -- touch where fingers land, and draw in parts

From the first log off the board. Touch's rotation (0015) was right --
every press inside a button did what it should -- but most presses
missed: they landed 1 to 80 px BELOW the button aimed at, and the mode
buttons are a 36 px strip. The hit zones are now larger than what is
drawn: the mode buttons take y 0..66 from 10 px left of them to the
screen's edge, nearest button wins; FAST/SLOW takes y 66..150 and 10 px
either side. Nothing else on the screen takes a tap. Of that log's 21
presses, 20 now land on the button they were aimed at; the 21st was
118 px down, inside the graph.

FAST/SLOW logs its change, which it did not, so a toggle that worked
looked like one that had not.

FALL drew in 35 ms against BARS' 18. The log's `draw` is now split
into `bars` (render()), `fall` (waterfall_push()) and `blit`, to say
whether the difference is the scroll's memmove, the cache writeback of
what it dirtied (paid inside the blit), or both, before choosing a fix.

### 0022 -- the waterfall as a ring, copied by the PPA

On the board 0021 split FALL's 35 ms frame into bars 4.3, fall 16.2 and
blit 14.9: the memmove scroll was all of the difference, 920 KB moved
by the CPU through PSRAM each frame, whatever the number of new rows.

The history is now a ring in PSRAM, laid out as the screen's panel
rows: ring row r is graph column s_graph_w-1-r, each row s_wf_h px of
time. A frame writes the newest pixel of each row at s_wf_pos, which
steps backwards, and the PPA (`esp_driver_ppa`, scale-rotate-mirror at
scale 1, blocking) copies the ring into the shadow as two blocks,
[pos, h) and [0, pos), unrolling it newest-first. The bytes are the
same; the mover is not.

Two hazards, from the driver's source rather than its header:

- It invalidates the output's panel rows -- whole rows, aligned
  outward -- before the copy. Those rows also hold the strip's bars,
  painted by the CPU this frame. So the rows and one either side are
  written back (`esp_cache_msync` C2M) first, or this frame's bars
  would be thrown away.
- It wants the output buffer cache-line aligned, and the shadow is
  gfx's `heap_caps_malloc()`. Without 128-byte alignment -- the P4's
  largest line; IDF 5.5's query for it is private -- or without a PPA,
  or on the first failed copy, the waterfall scrolls by 0015's memmove
  and the log says why. feckless-graphics-handler gets a patch to
  allocate the shadow aligned.

test/render's stub has a software PPA with the driver's checks, and
renders FALL both ways for a USB microphone and for the built-in ones:
the ring and the memmove agree to the pixel. What it cannot check is
the cache: that is for the board.

`main/CMakeLists.txt` requires `esp_driver_ppa` and `esp_mm`; both are
IDF's own, so `dependencies.lock` does not move.

### 0023 -- one PPA copy, and where its time goes

On the board 0022's PPA ring ran -- `waterfall: PPA ring` -- and drew
correctly, but `fall` was 19.9 ms against the memmove's 10.7 for the
same source: slower. Each frame made two copies, and each copy has the
driver write back its input and invalidate its output's whole panel
rows, on top of 0022's own write-back: some 6 MB of cache-maintenance
range a frame, beside the copy itself.

The ring is mirrored now: rows of 2 * s_wf_h, each new pixel written
at pos and pos + h, so the newest-first window [pos, pos + h) is always
one block and one call. That halves the driver's cache work and costs
1.1 MB more PSRAM. test/render still matches the memmove to the pixel.

`fall` in the log now carries `[wb .. ppa ..]`: the shadow write-back
before the copy, and the copy call with the driver's own cache work.
Which of the two dominates decides what comes next.

### 0024 -- the PPA ring, taken out

0023 on the board, FALL with a USB microphone: `fall` 33.6 ms, of it
`ppa` 26.4 and `wb` 0.0; 15 fps, against the memmove's 16.2 ms and
22 fps. And `lcd.dsi: can't fetch data from external memory fast
enough, underrun happens`: while the PPA copies, the panel's own scan
out of PSRAM misses its deadline.

So the write-back 0022 was careful about cost nothing and drew right,
and the scale-rotate-mirror engine is simply slow at a plain copy --
about 35 MB/s against the CPU's 115 -- and takes PSRAM bandwidth the
DPI scan-out needs. The ring's own writes were dear too, some 7 ms: a
pixel per column is a cache line per column, fetched to be written.

This reverts 0022 and 0023 in the code, back to 0015's memmove, and
keeps their entries here as the record of why. 0021's split timing
stays. feckless-graphics-handler's 128-byte aligned shadow is harmless
and stays wherever it was applied.

### 0025 -- the waterfall's scroll in batches of four

The memmove costs 16 ms (USB) whether it moves the picture one row or
four: it is the size of the picture that costs, not the distance. So the
rows a frame owes (`spectrum_wf_rows()`, still 40 a second by the clock)
are queued, each with its own frame's colours, and the picture moves
once per four of them, by four, newest at the top. A quarter of the
memmoves for the same rows: no row is dropped or repeated, the time
labels stay true, and the newest row reaches the screen up to three
frames late. The picture steps 4 px at a time, about ten times a second.

The queue holds 16 rows, which a frame clamped at 0.25 s (10 rows)
cannot overrun. It is emptied on every layout, with the row clock.

### 0026 -- the waterfall's row queue, in PSRAM

0025 on the board: FALL at about 35 fps with a USB microphone, `fall`
averaging 4.6 ms, against 22.6 fps and 16.2 ms before. 4 px steps are
acceptable to look at.

But 0025's queue was a 40 KB static, and a static lands in internal
RAM: the capture's log of DMA-capable internal memory fell from 267295
free (largest 172032) to 226283 (largest 106496), exactly the queue's
size, and that is the memory the I2S and USB DMA buffers come from. It
is allocated from PSRAM on first use now, like the other large
buffers. CLAUDE.md's rule keeps big buffers off task stacks; this is the
other half -- off internal RAM, when they are this big and not DMA's.

### 0027 -- the Snowball at 48 kHz

The board's log had, for each of the Snowball's alternate settings,
`uac-host: ... Frequency Number 5 exceed the maximum 4`. Its descriptor
(`lsusb -v -d 074d:0005`) lists 8000, 11025, 22050, 44100 and 48000 Hz;
usb_host_uac keeps the first `CONFIG_UAC_FREQ_NUM_MAX` (default 4), so
48 kHz -- what feckless-drivers' uac.c asks for first -- was never
offered, and the microphone ran at 44.1. `sdkconfig.defaults` sets it to
8. It needs `rm sdkconfig` before the next build, as every change to
the defaults does.

### 0028 -- 24-bit USB microphones

feckless-drivers v0.4.0 has `uac_mic_open_bits()`: a microphone at up
to 24 bits -- 24 in a 3- or 4-byte subframe, or 32 in 4 read at its top
24 -- preferred over 16 at the same rate, with the width it started
said back. `uac_mic_open()` is the same at 16, so the player, which
records what it reads, is unchanged.

The capture task asks for 24. A 24-bit microphone's values arrive at
the 24-bit full scale `spectrum.h` measures against and go in as they
are; a 16-bit one's still go up by 256. The source label adds
", 24-bit" when it is, and the log line says the width either way.

The test device is a Synaptics/Conexant USB-C headset adapter
(0572:1b08), which offers the same input at 16 bits (alt 1) and 24
(alt 2), both at 44.1 and 48 kHz: one tone should read the same dBFS at
either width, with a lower floor at 24. The unpacking itself is
host-tested in feckless-drivers' test/micpcmtest.c.

`main/idf_component.yml` moves feckless-drivers to v0.4.0, so the next
build re-resolves `dependencies.lock`: read its diff before committing
it.

### 0029 -- USB devices with big descriptors

The first try of 0028 with the Synaptics adapter never reached the
audio driver: `ENUM: Configuration descriptor larger than control
transfer max length`. Its configuration descriptor is 365 bytes
(`wTotalLength 0x016d`), and IDF's USB host reads it into a buffer of
`CONFIG_USB_HOST_CONTROL_TRANSFER_MAX_SIZE`, 256 by default; the
Snowball's 177 bytes had fit. `sdkconfig.defaults` sets 1024: one such
buffer per attached device. Like every change to the defaults, it needs
`rm sdkconfig` before the next build.

### 0030 -- monitoring

MON, left of FAST/SLOW and in every view, off at every boot: what a
headset's microphone hears, back in its own headphones, at a fixed
`MON_VOLUME` (40 %, `audio_out_set_volume()`, which sets both the codec
and a USB device).

- The jack: feckless-drivers v0.5.0's `audio_out_monitor_write()`, the
  one write a capture lets through, and only for a headset capture with
  the route on the headphones. The jack's capture and its playback run
  off the same clocks (5209), so nothing drifts.
- USB: the same device's output, `uac_present()`, started at the
  microphone's rate in stereo; a refused start is logged once per
  attach and not retried.
- Never the built-in microphones and never the speaker: they would
  feed back. With such a source MON is drawn dim and does nothing until
  the source changes.

The capture task converts each chunk, mono at 24-bit scale, to 16-bit
stereo and hands it over without blocking: either output drops a block
it has no room for, so the analysis never waits on the headphones.
Latency is the outputs' buffering, a few tens of milliseconds.

5106's note in audio_out.c says 16-bit audio written to the capture's
re-clocked TX "would reach the DAC as noise"; it was written about the
duplex pair 5209 replaced. If the jack's monitoring is noise, that note
still holds and the TX needs 32-bit samples for it.

### 0031 -- room for a USB headset's output

0030's USB monitoring was refused on the board: `HCD DWC: EP MPS (768)
exceeds supported limit (512)`. The adapter's output endpoints are 768
bytes at 16 bits and 576 at 24, sized for its 96 kHz modes, and IDF's
default FIFO split on the P4's high-speed core (hcd_dwc.c,
`_calculate_fifo_from_bias()`, 1024-line depth) gives periodic TX 128
lines, 512 bytes. `CONFIG_USB_HOST_HW_BUFFER_BIAS_PERIODIC_OUT` gives RX
130 lines (520 bytes: the Snowball's IN endpoint is 192, the adapter's
288), control and bulk 64, and periodic TX the rest. Needs `rm sdkconfig`.

### 0032 -- five stages, a factor of two apart

0013's bass path was one decimation by 16: two FFTs, 48 and 3 kHz, and
the seam at 1.2 kHz showed -- the noise floor stepped 12 dB (each bin a
sixteenth as wide holds a sixteenth of the noise, and the bars show the
largest bin) and the time smear sixteen-fold, a hard edge down the
waterfall. Now the capture is halved four times, each by a 95-tap
Blackman half-band (`spectrum_hb()`), into stages at 48, 24, 12, 6 and
3 kHz, and a band reads the slowest stage whose usable range, 0.8 of
its Nyquist, holds it whole: seams at 9.6, 4.8, 2.4 and 1.2 kHz, 3 dB
and a doubling each. The bottom stage is 0013's bass exactly as far as
the screen can tell: 2.9 Hz bins, 341 ms.

`test/spectrumtest.c` holds each cascade of 1 to 4 halvings flat to its
split within 0.05 dB and every alias that would fold onto it 70 dB
down, reads a bin-centred tone at -20 dBFS through each within 0.1 dB,
and checks the seams' places, that bars never return to a slower stage,
and that white noise steps 3.01 dB a seam in the 1/3-octave power.

In `analyzer.c` the four new rings are in PSRAM (0026's lesson); the
old bass ring, FFT buffer and magnitudes, 26 KB of internal RAM, are
gone, and one FFT buffer serves all five stages in turn. Each frame runs
five FFTs instead of two, about 1.5 ms more, and the capture task's
filtering is some 4 M multiply-adds a second. No crossfade at the
seams, by choice. What stays at each seam is physics: a slower stage
sees further back, so a sweep's line jogs a little later at each.

### 0033 — deaf line, USB dynamic range

Below the built-in microphones' 80 Hz floor the spectrum no longer draws a grey
bar pinned to -80 dBFS; it draws nothing, with a 3 px red line along -90 so the
gap reads as "not measured" rather than "quiet". The waterfall still greys
that strip. A USB source's label now ends in its theoretical dynamic range,
6.02 x bits + 1.76 dB (98 dB at 16-bit, 146 dB at 24-bit), after the rate when
it isn't 48 kHz; the product name is trimmed to fit before the mode buttons.

### 0034 -- USB in to USB out, passed through

0030's MON already sent a USB microphone to a USB output, but by way of
the analysis: monitor() was handed `s_chunk`, the mono fold of the
microphone at 24-bit scale in float, and divided it back down to 16-bit
mono on both sides. So a stereo microphone was heard in mono, and a
24-bit one went through float twice to reach the 16 bits the output
takes.

monitor() now gets the capture's `s_frames` as well, and for a USB
source sends those: the microphone's own channels at its own width, as
uac_mic_read() returned them. `spectrum_passthrough()` (spectrum.h,
host-tested) turns them into interleaved 16-bit stereo -- a stereo
microphone's left and right kept apart, a mono one's sample on both
sides -- and `spectrum_pcm16()` takes a 24-bit value to 16 by rounding
half away from zero and holding the int16 range, so 24-bit full scale
does not wrap. Nothing is mixed or re-levelled on the way.

What did not change: the jack's monitoring, which has no raw path to
pass and stays as 0030 wrote it; MON_VOLUME, a fixed 40 % on both
outputs, which is a limit on how loud a headset can be made by tapping
one button; the output's start, refusal and once-per-plug retry; and
the analysis, which still takes all 24 bits from `s_chunk`.

What it cannot do: 24 bits out. feckless-drivers' uac_write() takes
16-bit PCM only (uac.h), so a 24-bit microphone is heard at 16. That
would be a change to that library -- a 24-bit uac_stream_start() and
the alternate choice behind it -- not to this program.

The microphone and the output can be one device (a USB headset) or,
behind a hub, two; uac.c opens one of each either way, and nothing here
depends on which. Both run at the microphone's rate: the output is
started at s_rate, and a device that cannot take it is refused once per
plug as before.

`test/spectrumtest.c`: 16-bit values unchanged at both rails; 24-bit
rounding at the half step either side of zero; full scale held at
+-32767/-32768; v and -v always opposite; stereo order kept; mono
copied to both sides. analyzer.c is not host-built. Not built with
ESP-IDF here. No sdkconfig.defaults or idf_component.yml change. On the
board: a stereo USB microphone's left and right audible apart in the
headset with MON on, and the same `monitor: USB output at N Hz` line.

### 0035 -- CI: build provenance for the released binaries

The release workflow attests both binaries with
actions/attest-build-provenance, as defeatist's 8005 does: a
Sigstore-signed statement that a file with this SHA-256 came out of
this workflow, at this commit. It is stored against the repository,
not in the file, so the standalone and app images are unchanged and
flash, or install under M5Launcher, as before. It is not ESP32 Secure
Boot, which would burn eFuses and lock the Tab5 to one key.

It lets the web flasher (another-webflasher-for-m5tab5), or anyone with
a copy, tell a build of this repository from a file with the same name:

    gh attestation verify lothesome_<tag>_audio_analyzer_for_m5tab5_standalone.bin \
        --repo Sudrien/lothesome-audio-analyzer

Every run attests, a manual one without a release included. The job
gains `id-token: write` and `attestations: write`. Releases before this
have no attestation. Not yet run on CI.

### 0036 -- the gear, its menu, and the licences page

Asked for: a licences page, as defeatist's BUILD tab and the moving
map's settings have, with the view switches behind a gear and the
licences below them.

**The gear.** Top right, where the three view buttons began (0015,
0016), a 42 px square at their y; FAST/SLOW and MON, which sat under
them (0016, 0030), are gone from the graph's screen too. Its press zone
is 0021's: 30 px to its left and down to y 66, where fingers land. What
is on still shows: in 1/3 OCT the weighting, FAST or SLOW, and MON while
monitoring (white when it plays, dim when the source cannot be heard),
as tags left of the fps. The source label may now run to the gear.

**The menu** hangs under the gear, 360 px wide, four rows of 64 -- a
fingertip, by 0021's measurements: BARS, 1/3 OCT and FALL, the chosen one
lit; FAST and SLOW, dim outside the 1/3-octave view but still changed
by a press, for when it is chosen; MON, which says "no headset" when the
source cannot be monitored; LICENCES. A view change repaints under it
and the menu stays, so FAST/SLOW can follow. The gear again, or a press
anywhere off the panel, closes it.

**The graph pauses while the menu or the page is open.** render() and
waterfall_push() would draw over them every frame, and neither knows
about anything on top. Capture, the stages, the FFT and the meter carry
on -- an LAeq is not interrupted by opening a menu -- but the meter line
and the fps are not drawn until it closes. Closing repaints the graph
from the floor, as a change of view always has. A source change while
either is open repaints and draws it again on top. Every press while
either is open is theirs, so none counts toward the meter's
hold-to-reset.

**The licences page** is the whole screen: the title, the repository,
and what libversions.h lists in three measured columns at 34 px a line,
17 to a page, paged by UP and DOWN in the footer when there are more.
Any press but UP or DOWN closes it, back to the graph; there is no
outside to tap. `cmake/libversions.cmake` is unprofitable-mahjong's copy
of defeatist's (5283, 5284), run after `project()`: this repository at
its commit, every component in the lock with the licence read from its
copy in managed_components/, ESP-IDF, and the Ark Pixel font through
feckless-graphics-handler. Nothing is vendored or fetched at build time
here, so that is the list: 12 entries from the current lock.

**Geometry in menu.h**, header-only like landmap.h, so the hit tests run
on the host: test/menutest.c, 42 checks, wired into `make -C test`.
test/render draws two more pictures, the menu over 1/3 OCT and over
BARS, and the licences page, after `cmake -P cmake/libversions.cmake`
into its own libversions/; docs/mockup.png is its bars-builtin picture
again, with the gear. analyzer.c compiled in test/render with -Wall
-Wextra -Werror, and with the unused-function and unused-variable
warnings back on, no new ones. In that run the components read "licence
not found", as there is no managed_components/ without a build; a real
build reads their copies. Not built with ESP-IDF, and not on the board.

### 0037 -- the analyzer as an ELF, the libraries as its ABI

**analyzer.c is now built into an ELF for esp_elf** (Espressif's
elf_loader), published with each release, so a launcher can run the
analyzer without having it compiled in. `elf/` is that build: its main
is `../main`, `project_elf()` links it position-independent, and every
call into a library is left undefined -- 86 symbols, 34 KB.

**`components/lothesome_abi` is the other side**: the feckless
libraries, usb_host_uac, esp-dsp and elf_loader, pinned in its manifest
(moved there from main's, unchanged), and a table naming every symbol
the ELF needs, which esp_elf resolves them against. The table is
generated from `exports.txt`, and that file is the ABI. The build reads
the ELF's undefined symbols and fails on any `exports.txt` lacks
(`cmake/abicheck.cmake`), so a change to what analyzer.c calls cannot
reach a release without changing the list. A launcher adds the
component by git with `path: components/lothesome_abi` at the release's
tag. esp-dsp is on the host side because its assembly is not written to
be position-independent.

**The .bin runs the same ELF.** One directory, two builds: in `elf/`,
main is analyzer.c; at the top level it is standalone.c, which builds
`elf/`, checks it, embeds it and loads it through lothesome_abi, as a
launcher would. analyzer.c is not linked into the .bin at all, so what
is flashed and what is published cannot differ.

**The ELF's sdkconfig is the .bin's**, copied whole on each build:
struct layouts and inlines in the headers depend on it. Only
`partitions.csv` is made absolute, since `elf/` has none.

**It runs from PSRAM.** esp_elf loads there (`ELF_LOADER_LOAD_PSRAM`);
internal SRAM is not executable with the P4's PMP split, and the DMA
needs it more. Memory protection is off, as in elf_loader's PSRAM
examples. The statics in analyzer.c -- the capture and FFT buffers --
are in the ELF's .bss, so in PSRAM as well, where before they were
internal. None is a DMA buffer: i2s_channel_read() and _write() and the
UAC driver copy to and from their own.

Built with ESP-IDF 5.5.1, with the component manager off and the
dependencies fetched from their repositories by hand (the registry was
not reachable): the ELF passes the check and is the 34,296 bytes
between `_binary_lothesome_analyzer_app_elf_start` and `_end` in the
.bin, which grew from 905 KB to 1,048 KB. The export list is from that
build; an IDF 6.1 build may name different symbols for the same calls,
and if it does the check says which. Not on the board: the speed of
the FFT and the draw from PSRAM is the thing to watch.

### 0038 -- __issignalingf, for IDF 6.1

An IDF 6.1 build (GCC 15.2) failed the check of 0037 on one symbol the
5.5 build did not need: `__issignalingf`, a helper newlib's libm calls
in its newer float functions. It is the host's libm's, so it goes in
`exports.txt`. 5.5 builds now report it as exported and unused, which
is only reported; the ELF is the same either way.

### 0039 -- the feckless ABI, from feckless-abi-for-m5tab5

0037's ABI was lothesome's own: whatever analyzer.c called. A launcher
cannot follow a list per app, so the ABI is now
feckless-abi-for-m5tab5's, the same for every app. It covers both
libraries' whole public API at their tags, plus a fixed set from IDF,
libc, libm and libgcc: version 1, 299 names. `components/lothesome_abi`
and `cmake/abicheck.cmake` are gone. The feckless pins live in that
repository, and main's manifest names its tag.

**esp-dsp is in the ELF now**, through `ELF_COMPONENTS`, not in the ABI.
Its P4 assembly links position-independent after all. The ELF grew from
34 KB to 50 KB and imports 85 symbols: none from esp-dsp, and one new,
`feckless_abi_v1`.

**analyzer.c calls `feckless_abi_require()`** first in app_main(). That
reference ties the ELF to ABI v1. On a launcher of another version,
esp_elf_relocate() fails and names the symbol, before any of the
analyzer runs. `feckless_abi_elf()` replaces `project_elf()` in `elf/`
and checks the ELF as it links it. It fails on a symbol outside the
ABI, or without the call: a build with the call commented out stopped
with "does not refer to feckless_abi_v1".

The .bin is still standalone.c and the embedded ELF, now loaded with
`feckless_abi_run()`. It grew to 1,118 KB, because the host's table names
every symbol in the ABI and so links all of both libraries, not only
what the analyzer calls.

Built as 0037 was (IDF 5.5.1, component manager off), with
feckless-abi-for-m5tab5 from a local copy: v0.1.0 is not tagged yet,
and this patch's manifest needs it. Not on the board.

### 0040 -- feckless ABI v0.2.0: the analyzer under Duplicitous

feckless-abi v0.2.0 is still ABI version 1. Its libraries
(feckless-drivers v0.5.10, feckless-graphics-handler v0.2.8) let an app
initialise a board that is already up: Duplicitous runs this ELF from
its menu with no restart, on the panel, touch and USB port it was
using. Nothing in app_main() changes. tab5io_init(), lcd_init(),
gfx_init(), touch_init() and usbhost_init() return ESP_OK and reset
what a first call would, and uac_init() registers late, so the port's
power is cycled and a USB microphone already in it is seen. The comment
above that says so.

The ABI component now also checks this build's configuration against
what a launcher must share; this one passes, with no warnings.

Built as 0039 was, and Duplicitous's 0023 with it; not on a Tab5.

### 0041 -- feckless ABI v0.2.1

0040's v0.2.0 named feckless-graphics-handler v0.2.8, tagged without
the change that lets lcd_init() and gfx_init() run a second time. Under
Duplicitous the analyzer's lcd_init() would have failed its
ESP_ERROR_CHECK and restarted the Tab5. v0.2.1 names v0.2.9, which has
it. The standalone .bin calls each init once and was not affected. Not
built.

### 0042 -- feckless ABI v0.2.2

On a Tab5 under Duplicitous, this ELF was found and refused:
`E ELF: Can't find common feckless_abi_v1`. feckless-abi's table
registered the version symbol under the name "FECKLESS_ABI_SYMBOL", so
no app could load -- this .bin's own embedded copy neither. v0.2.2
registers it as feckless_abi_v1. Built with v0.2.2 from a local copy
(IDF 5.5.1, component manager off): the .bin now holds that name and
not the other. Not on a Tab5.

### 0043 -- feckless ABI v0.2.3

On a Tab5 under Duplicitous, after 0042, the ELF was refused:
`Can't find common dsps_fft2r_fc32_arp4_`. That ELF had no esp-dsp in
it, and so could not have passed the ABI check; the check ran after the
link and left a failed ELF in build/elf/, where it was copied from.
feckless-abi v0.2.3 deletes an ELF that fails the check. Built with
ESP-IDF 6.1 (component manager off): with esp-dsp kept out, the build
fails naming the four dsps_ symbols and leaves no ELF; as it is, the
ELF is 50,756 bytes and its 86 symbols are all in the ABI. Not on a
Tab5.

### 0044 -- the firmware in m5tab5/

As Duplicitous has it: the project -- CMakeLists.txt, `main/`, `elf/`,
`cmake/`, `test/`, `dependencies.lock`, `partitions.csv` and
`sdkconfig.defaults` -- moved, unchanged, into `m5tab5/`. Their paths to
each other are relative (`../main`, `../../cmake`), so none changed.
The workflow's run steps start in `m5tab5/` (`defaults:
working-directory`), and its uses: steps' paths start with `m5tab5/`;
the release files are named as before. `.gitignore` follows the two
test binaries; its other patterns match at any depth. `original/` and
`docs/` stay at the top, and CLAUDE.md says paths in it are relative to
`m5tab5/`. Earlier entries keep the paths they had.

A checkout's own `build/`, `sdkconfig` and `managed_components/` at the
top are stale after this: delete them, and build in `m5tab5/`. Built
there with ESP-IDF 6.1 (component manager off), and `make -C
m5tab5/test` passes. Not on a Tab5.

### 0045 -- feckless ABI v0.2.4: -Bsymbolic

0043 was wrong about the cause. On a Tab5 under Duplicitous 0026, a good
build of this ELF -- esp-dsp linked in, the check passed -- was refused
on `Can't find common dsps_fft2r_fc32_arp4_`. esp-dsp's assembly defines
that entry point global with default visibility; in a shared object the
FFT reached it through the PLT by name, and elf_loader 2.0.0 looks every
named relocation up in the launcher's table, even one the ELF defines.
feckless-abi v0.2.4 links with -Bsymbolic, so the ELF binds its own
symbols to itself, and its check reads the relocations too. The ELF's
named relocations are now its 86 imports and nothing else.

Built in m5tab5/ with ESP-IDF 6.1, component manager off: 50,760 bytes,
86 symbols, all in the ABI. Not on a Tab5.

### 0046 -- the ELF's own description

*0045 on a Tab5*: the analyzer ran from the card under Duplicitous, at
40 fps. Its `===` line gave Duplicitous's version and build time: under
a launcher esp_app_get_description() was the launcher's. feckless-abi
v0.2.5 links esp_app_format into the ELF, so the call is the ELF's own;
and `elf/` now builds with the .bin's PROJECT_VER, passed in by
main/CMakeLists.txt, so a release's ELF says the release's tag where
before it would have said git describe. Built with ESP-IDF 6.1
(component manager off) and a version.txt of v9.9.9-test: the ELF holds
"v9.9.9-test" and "lothesome_analyzer", and imports 85 symbols,
esp_app_get_description no longer one. Not on a Tab5.

### 0047 -- the feckless libraries from feckless-libs-for-m5tab5 v0.2.0

The four feckless repositories became components of one,
feckless-libs-for-m5tab5, released together under one tag. The manifest
names feckless_abi, feckless_drivers and feckless_graphics_handler
there, each by `path:`, all at v0.2.0, in place of feckless-abi v0.2.5,
which pinned the other two itself; feckless_abi fails the build if they
are at another tag than its own. v0.2.0 is those tags' code unchanged,
so the ELF is still ABI v1 and runs on Duplicitous as before. The
README, CLAUDE.md, elf/CMakeLists.txt's and the workflow's comments name
the new repository. Built with ESP-IDF release/v6.1 (9a97f6c) and the
component manager off, against feckless-libs v0.2.0 (2edea9f): the ELF
checked against the ABI, `feckless_abi: 85 symbols, all in
feckless_abi_v1`, as 0046's; the .bin 0x108d70 bytes.
`dependencies.lock` not updated. Not on a Tab5.

### 0048 -- feckless-libs v0.3.0, and usb_host_uac from it

The manifest's three feckless components move to v0.3.0, and
usb_host_uac joins them: until v0.2.0 the drivers pinned the
registry's 1.5.0; since v0.3.0 the project names feckless-libs' copy,
the same 1.5.0 with the Tab5's fixes -- a stream stopped only once, its
rings in PSRAM and freed as made -- which is what the USB microphones
go through. The drivers warn at configure time about any other. No
storage section: the ELF still takes from the core list only.
Built with ESP-IDF release/v6.1 and the component manager off, against
feckless-libs v0.3.0: no warnings, `feckless_abi: 85 symbols, all in
feckless_abi_v1`, the .bin 0x109110 bytes. `dependencies.lock` not
updated. Not on a Tab5.

### 0049 -- Avoidant, as the launcher is called now

Duplicitous, the launcher this analyzer's ELF runs under, is Avoidant
(avoidant-launcher-for-m5tab5, its 0032). CLAUDE.md and a comment in
the workflow said the old name; the entries above keep it. Nothing
changes for the ELF: Avoidant runs ABI v1 as Duplicitous did.

### 0050 -- feckless-libs v0.8.7, and the licences from feckless_libversions

The licences page's list is written by feckless-libs' feckless_libversions
(its 8012-8014), which the Tab5 projects share now, in place of
`cmake/libversions.cmake`, which goes. `elf/CMakeLists.txt` calls
`feckless_libversions()` after `feckless_abi_elf()`; it reads what the old
file read -- the lock, the Ark Pixel commit, this repository's -- and
adds the other two fonts the graphics handler compiles in, Galmuri and
Arabixel Basic, whose licences travel with the firmware too. Its rows are
a struct (`libv_t`) rather than three strings, so `draw_licences()` reads
them through `lic_cell()`. main requires `feckless_libversions` in the
ELF build: a header, nothing linked.

Every feckless pin moves from v0.3.0 to v0.8.7, with
`feckless_libversions` added. Between the two, feckless_abi,
feckless_drivers, feckless_graphics_handler and usb_host_uac changed no
header, and the ABI is v1 still: the ELF runs on any v1 launcher, as
before. The font gained Greek and IPA (feckless-libs' 8015); nothing here
draws them. **This changes `main/idf_component.yml`**: the lock
re-resolves on the next build, and its diff is to be read before it is
committed. v0.8.7 must be tagged first.

`test/render` runs feckless_libversions' generator on its own (`LIBV`,
from managed_components/ by default), and gains `stub/feckless_abi.h`:
analyzer.c has included `feckless_abi.h` since 0039, and the render had
not built since. *Checked:* `test/` (menutest, spectrumtest) passes;
`test/render`, built against feckless-libs' 8012-8015 sources, draws every
view and the licences page from the generated list, looked at. Not built
with ESP-IDF, not on a Tab5.

### 0051 -- the settings, the whole screen and scrolled, sized for the panel

The menu under the gear and the licences page it opened (0036) are one
settings screen: the whole screen, a header -- BACK, "Settings", the gear
lit -- over a part that scrolls: the view (BARS, 1/3 OCT, FALL), the
1/3-octave weighting (FAST, SLOW; dim and still settable outside that
view), MON, each a label over a row of buttons, and under them the
libraries, as 0050 had them on the licences page, with the repository.
A finger that moves 16 px or more (`SET_SLOP`) up or down drags it; one
that lifts without moving is a tap where it went down -- so a tap acts on
the lift, where 0036's acted on the press. The press on the gear that
opens the settings is let go before anything on them counts. A view
chosen is drawn when the settings close, by BACK or the gear (`settings
closed` in the log; `settings scrolled to <n> of <max> px` after a drag).
The scrollbar at the right edge says where the screen is; it is not a
handle.

*Sized for the panel.* The Tab5's is 5" at 720 x 1280, about 294 px an
inch; 0036's 42 px gear and 56 px rows were under 5 mm. The gear is 80 px
(6.9 mm), its press zone the whole 104 px band above the graph and 60 px
further left; the settings' buttons are 280 x 96 px (8.3 mm tall) with 36
px labels (`BTN_SCALE`), and each press zone takes the 28 px under its
button too (0021's lesson). With the gear wider, the fps and the tags move
left of it (`FPS_X`), CLIP moves to the tags' line, and the meter's line
stops short of the gear. `menu.h` has the geometry, host-tested;
`draw_settings()` the drawing; app_main()'s loop the touch.

*Checked:* `test/` -- menutest rewritten for the gear and the settings
(46 checks: the gear's size and zone, BACK and the gear closing, every
button at and under its edges scrolled and not, the gaps, the scroll's
ends with 21 libraries) and spectrumtest -- passes. `test/render` (with
0050's stub) draws the graph's screen and the settings at the top, in 1/3
OCT and in BARS, halfway and at the end, at `-Wall -Wextra -Werror`;
looked at. Not built with ESP-IDF, not on a Tab5.

### 0052 -- the way back to the launcher

The settings' header has **TO LAUNCHER** between the title and the gear,
drawn only where `feckless_launcher_present()` says a launcher is above.
A tap calls `feckless_launcher_exit()`. In the boxed ELF both are the
box's (feckless-libs 9023): present is the launcher's own answer from its
partition table -- true under Avoidant, false for this firmware's .bin
flashed alone, true for it installed in a launcher's slot -- and exit ends
the analyzer asking for the launcher (`FECKLESS_BOX_WISH_LAUNCHER`).
Avoidant's menu comes back of itself; `standalone.c` reads the wish after
the analyzer ends and calls its own `feckless_launcher_exit()`, which picks
the factory slot and restarts.

`menu.h` gains `SET_HIT_EXIT` and `set_exit_hit()`, its place clear of the
title, BACK and the gear's reach (`test/menutest.c` checks it); the
render's stub says a launcher is there, so the picture has the button.
`feckless_launcher` joins the manifest, the ELF's components and both
builds' requirements; every feckless pin moves to v0.13.0, the first with
9023.

*Checked:* `test/menutest.c` (51 checks); analyzer.c and standalone.c
compiled with ESP-IDF 6.1.1's compiler and component flags against
feckless-libs 9023's headers. *Not checked:* `idf.py build` (the registry
is not reachable here, and v0.13.0 is not tagged yet); a board.

### 0053 -- i18n.py for another program's strings

`tools/i18n.py` takes `--src` (repeatable), `--yml` and `--out`, so a
program other than the firmware -- the CardputerZero app, 0054 -- keeps
its own strings in the same seven languages, through the same
`main/i18n.h` and `main/i18n.c`. A source tree is walked for .c, .h,
.cpp and .hpp; its YAML header names the command that compiles it.
Errant Moving Map's 0069, the same lines.

Without the options it is what it was: main/ alone, and `extract` and
`compile` leave every file of the firmware byte for byte, which is how
it was checked, with `make -C test`.

### 0054 -- a CardputerZero app

`cardputerzero/`: the analyzer on M5Stack's CardputerZero (Raspberry Pi
CM0, aarch64 Linux, 320 x 170, a 46-key keyboard), as an app on
CardputerZero/template -- by way of Errant Moving Map's app on it (its
0065 to 0083), whose template-derived parts are taken whole: the CMake
presets and BSP cross build, LVGL 9.5 on `/dev/fb0` (an SDL simulator on
a PC), the title bar, the nav bar's words centred over keys 4 to 8, the
help popup, the toasts, ESC held 3 s to exit, the configuration read from
/etc and then the user's copy over it (its 0073), the Tab5's i18n with
LANG choosing the language (its 0069), the scriptable simulator, and the
tag-versioned package workflow. Nothing in `m5tab5/` changes but 0053's.

**The arithmetic is the Tab5's, unchanged.** `src/engine/analyzer_engine.c`
drives `main/spectrum.h` and `main/monoring.h` as `analyzer.c` does,
step for step and named so: `feed()` (stage 0's ring, the four halvings,
the meter, the readings published), `capture()` (a window once
`FRAME_HOP` new samples have come), `fft()` on every stage, `render()`'s
ballistics, `render_oct()`'s Fast/Slow weighting and peak, and
`waterfall_push()`'s rows by the clock. The FFT is esp-dsp's arithmetic
-- unnormalised radix-2, in order -- as test/render's stub has it, with
its twiddles kept. One writer, one reader, as monoring.h asks: the
capture side calls `ae_feed()`, the drawing side `ae_frame()`, and
`ae_begin()` (a new source's rate: rings, stages and meter from nothing)
only with the capture stopped.

**The drawing is redrawn whole.** `src/render/analyzer_draw.c` paints
the graph into an RGB565 buffer every frame -- the Tab5's delta painting
and landscape mapping save nothing at 320 x 78 -- with the same row
colours (`spectrum_row_rg()`), the same 30 dB grid, the inferno map for
the waterfall, and Errant's 5 x 7 font for the dB and frequency labels.
The bars are the graph's width, 298 columns; the 1/3 octaves 9 px slots;
the waterfall a quarter-height strip of bars over ten seconds of rows.
The screen shows it in an lv_image under two lines of text: the source,
and the meter (`LAeq -28.5  LAFmax -27.5  LCpeak -14.5  0:00:03`, dashes
before anything is measured), CLIP in red beside it.

**Capture is miniaudio** (0.11.25, FetchContent), whose ALSA backend is
opened by dlopen, so the BSP needs no libasound to link and the package
depends on `libasound2t64 | libasound2`. A worker looks every 2 s: a USB
capture device -- "USB" in ALSA's name for it, or a `usbid` under its
`/proc/asound/card*` -- is taken over the default, and one that goes
gives way to the default again. A USB device that refuses to open is not
tried again until it has gone from the list, as the Tab5 waits for
`uac_generation()`. Each device runs at its own rate, mono f32 (miniaudio
averages two channels), scaled to the 24-bit full scale as the Tab5's
16-bit sources are.

**The Host/Slave switch** (`src/platform/usb_switch.cpp`): at Host the
CM0's USB goes to the board's hub, so a hub on a root port -- `N-M` in
`/sys/bus/usb/devices`, no dot, no colon, `bDeviceClass` 09 -- means
Host; none means a USB microphone cannot be heard, and the source line
says *USB off: switch to Host*. No bus at all says nothing. Looked at
every 2 s on the device; on a PC only with `LOTHESOME_USB_SYSFS`.

**Keys**: 4 BARS, 5 1/3 OCT, 6 FALL (the view shown lit, a new
`IconButton::set_lit()`), 7 Fast/Slow, 8 day/night; Enter held 3 s
resets the meter -- a hold, as the Tab5's half-second touch, and the
linux_input long press the template already has for ESC. The view,
Fast/Slow and the theme are written to the user's config as they change.

**Not done**: MON, and greying a source's deaf region: the Tab5's 80 Hz
is its array's, measured; this board's MEMS microphone has not been.

Identity per the template: `lothesome_analyzer` (CMake, app-builder.json),
`lothesome-analyzer` (the Debian package and its config), Lothesome on
the screen, and a new icon. `app-builder.json` declares microphone and
additional_hardware (a USB microphone); its categories and share code
are left as the template's placeholders, the publisher's to choose.
26 strings in the six other languages, nine of them Errant's own
translations; the help popup, the nav words and the source line with
the switch's warning looked at in the simulator in all seven, and the
few that did not fit shortened.

*Checked:* `ctest` -- `tools/lothesome_check.c` (a 1 kHz sine at -20 dBFS
reads -20.0 on LAeq, LAFmax and LCpeak, the 1 kHz band and the tallest
bar; a reset, CLIP, pink noise flat within 1.7 dB from 50 Hz to 16 kHz
on Slow, 44.1 kHz's partial band and axis, a sweep's waterfall; also
built with -Werror and the address and undefined sanitizers),
`tools/usb_switch_check.cpp` on made-up sysfs trees, and the i18n table
up to date; the simulator on each signal, view, theme, key and language
(`tools/screenshots.sh`, the README's pictures); `cmake --workflow
--preset cp0-cross-package` with ubuntu-24.04's aarch64 GCC 13.3 and
cmake 4.5.1 makes `lothesome-analyzer_0.1.0_arm64.deb`, which passes
the template's validator. *Not checked:* a CardputerZero -- the ES8389's
capture as ALSA's default, a USB microphone through the hub, the switch's
sysfs as the board has it -- or a real microphone at all. This was built
where there is no sound card: the miniaudio path has run against ALSA's
null plugin, as the default and as a device described as USB (taken over
the default and named), which delivers silence with no clock. The
workflow has not run on GitHub.

### 0055 -- the CardputerZero's keys: the view, fast, theme, LAeq, settings

The five nav keys, the same on every page, the page's own lit:

- **4** goes round BARS, 1/3 OCT and FALL, and its word is the view
  shown. It was three keys, one a view (0054); one key does it as the
  Tab5's three buttons did, and frees two. From another page it is the
  way back to the analyzer.
- **5** Fast or Slow, **6** day or night, as in 0054.
- **7, LAeq**: a page of the meter's readings -- LAeq at 26 px, LAFmax,
  LCpeak and the time under it -- and of what is being listened to: the
  source line, its rate and channels, the FFT's bins at the bottom and
  the top (`spectrum_stage_hz_per_bin()` of the slowest stage and of
  stage 0: 2.9 and 46.9 Hz at 48 kHz), the Host/Slave switch as last
  read, and that the levels are re a full-scale sine. F and X scroll it;
  Enter held still resets. The graph stops while it is up, as the Tab5's
  does under its settings; the meter, on the capture thread, does not.
- **8, settings**: Errant's settings page with the analyzer's rows --
  the view, the 1/3-octave weighting, the theme, the language, and a
  meter reset for whoever has not found Enter held. F and X choose,
  Enter changes. The language is the Tab5's settings row: LANG's
  ("system"), or one of the seven, written to the config as
  `language=` and applied at once -- the screen manager builds the page
  again, and the help popup takes its words when shown, not when built.

7 and 8 on their own page, or ESC on either, go back to the analyzer;
ESC held 3 s exits from the analyzer only. The title bar shows up and
down carets where F and X do something. Each page has its own help.

25 new strings in the six other languages; the Tab5's translations for
Language and View, Errant's for Change, Choose, Scroll, SETTINGS and
settings. The rest are mine, as 0054's were.

*Checked:* ctest; the simulator on every page, key and HELP, a language
chosen in the settings (English to 简体中文, the page redrawn in it), and
French; `tools/screenshots.sh` makes all seventeen pictures. The
cp0-cross package passes the template's validator. *Not checked:* a
CardputerZero.

### 0056 -- the analyzer without the meter's line; 6 says the theme it is

The analyzer's second line, the meter's readings, is gone: they are key
7's page (0055), and the graph has the 16 px -- 94 px rather than 78, so
the waterfall's ten seconds are 61 rows rather than 49. CLIP moves to the right of the
source line, and is on key 7's page as it was. `set_meter()` is
`set_clip()`, the line's subject gone with it.

Key 6's word is the theme shown, *night* or *day*, as 4's is the view
and 5's the weighting; it said what it would switch to.

*Checked:* the simulator, `tools/screenshots.sh` again; ctest. *Not
checked:* a CardputerZero.

### 0058 -- the Store's title line; day on paper

**The title line is the Store's.** The CardputerZero Store draws its top
bar with the launcher's cp0_lvgl `UIAppTopBar` (CardputerZero/launcher,
`ext_components/cp0_lvgl/src/ui_app_page.cpp`, ca86b12); the template's
was its own, 30 px, in the theme's colours with Phosphor icons. Now, as
the Store's: 20 px, black in both themes, 5 px in from each side and 4
between; the title in the Store's gold (#CCAA00), 14 px, taking the
room the rest leaves, with the page's arrows after it in the same gold;
Ethernet's mark and Wi-Fi's four bars (6 to 15 px, green from 1, 30, 60
and 80 %, else grey), each only when connected; the clock and the
battery on the Store's own tabs, 40 and 36 px, white text, "--" with no
battery, pale yellow while charging, blinking under 3 %. The tabs' and
the mark's images are the launcher's, MIT, copied unchanged into
`src/view/widgets/store_assets/`. The Store's battery also runs a wave
across its tab while charging; this does not.

The 10 px given back go to the content: the graph is 104 px rather than
94, and the waterfall 68 rows for its ten seconds rather than 61.

**Day is paper, not white.** The light palette's background is #E6E2D8,
warm light grey, the bars and buttons a step and two darker, the border
and the disabled text to match; the graph's background is the same, its
grid a step darker.

**The waterfall by day is on the paper too.** By night it is the Tab5's
inferno, black for quiet. By day the same map the other way up -- quiet
pale yellow, through orange and red, the loudest deep purple -- with the
quietest twentieth fading in from the background, so silence is the
page and not a black block.

*Checked:* ctest; the simulator in both themes on every page
(`tools/screenshots.sh`), and FALL by day. *Not checked:* a
CardputerZero -- the clock, battery and Wi-Fi there, which the desktop
fakes.

### 0059 -- night only; the clock's and battery's tabs dimmed

**Day is gone.** The app is night only, as the Store and Updoit are: key
6 has no word and does nothing, the settings have no theme row, the help
says 5 for Fast or Slow alone, and `dark_mode=` is no longer written. An
older config's `dark_mode=` line is still read without error, and
ignored. 0058's paper and its waterfall by day go with it: the graph's
palette is the one, `ad_palette(void)`, and the waterfall is the Tab5's
inferno. The template's light colours stay in ui_const.h, unused, for
its theme code.

**The tabs are dimmer.** The clock's and battery's tabs are the Store's
art (0058), and beside the analyzer's black they read bright: drawn at
55 % over the black bar now, about as bright as the gold title. Updoit
draws the same art at full strength, as the Store does, so these are
darker than theirs.

*Checked:* ctest; the simulator on every page (`tools/screenshots.sh`,
the day pictures gone), and a config with `dark_mode=no` starting at
night. *Not checked:* a CardputerZero.

### 0060 -- key 6, the input: uac, bt, mic, built-in

Key 6, empty since 0059, says the input in use and, with more than one,
takes the next. The inputs are the default capture device, each USB
card, and each Bluetooth headset's microphone, looked for every 2 s as
before; with nothing chosen it is USB first, then Bluetooth, then the
default, as the Tab5 prefers USB. A choice holds until its input goes
away, and then the order applies again. With one input the word is
dimmed and the key does nothing.

- **uac**, a USB Audio Class card: one entry a card, its first capture
  device, as ALSA lists a card several times. Found from a board's
  dmesg: a Synaptics USB-C dongle (0572:1b08) names itself "Hi-Res
  Audio", with no "USB" in it, and miniaudio's simplified ALSA ids are
  `:1,0`, not `hw:1,0`, so 0054's `/proc/asound/cardN/usbid` fallback
  never parsed a card. `card_of()` reads `:N`, `hw:N`, `plughw:N` and
  `CARD=id` (as `/proc/asound/<id>`, a link to the card), and the
  usbid test now works for all of them. The same dmesg has the dongle
  at `1-1.2`, behind the hub at `1-1`: the shape 0054's Host/Slave
  check looks for.
- **bt**, a Bluetooth headset: an id with `bluez` (a pulse or PipeWire
  source) or `bluealsa` (bluez-alsa's PCM), or "Bluetooth" in the name.
  A headset's microphone is usually 16 kHz: the axis ends at its
  Nyquist, 8 kHz. Pulse's monitors -- a sink's output offered as an input -- are
  left out.
- **mic** or **built-in**, the default -- the ES8389 -- by the jack
  (`src/platform/jack.cpp`): a driver's jack switch if an input device
  reports one (SW_MICROPHONE_INSERT, else SW_HEADPHONE_INSERT, by
  EVIOCGSW), else HP_DET, CM0 GPIO 17 (docs.m5stack.com), read through
  the GPIO character device, `[audio] jack_level=` its level with a
  plug in (high unless set). The docs give neither its polarity nor how
  the codec's input follows a plug; the word is what the jack says, not
  what the codec does. The source line says *headset mic* or *built-in
  mic*.

`LOTHESOME_JACK=in|out` stands in for the jack in the simulator.
`tools/screenshots.sh` puts three inputs on ALSA's null device (the
default, a USB card named as the dongle, a bluealsa headset) for key
6's pictures.

*Checked:* ctest; the simulator on the null devices, key 6 going USB to
Bluetooth to the default and round, and the jack in and out by
`LOTHESOME_JACK`. *Not checked:* a CardputerZero -- the dongle as ALSA
names it there, a Bluetooth headset, the jack's switch or GPIO and its
polarity.

### 0061 -- the codec's two microphones, and its left channel only

From a board (`amixer -c 1`, `/proc/bus/input/devices`, `gpioinfo`) and
the schematic, V0.6.1, page 9:

- The ES8389 is card 1, "ES8389-Audio"; card 0 is HDMI, with no capture,
  so ALSA's "default" is not the codec. It is now found by its name.
- Its left ADC's `PGAL Select` was `Line 1P`, LIN1 -- ES_MIC1, the
  LMA3729 MEMS microphone (U29) -- and its right's `PGAR Select` `Line
  1N`, ES_MIC1 N, which R142 and R143 tie to ground. The jack's
  microphone is ES_MIC2, on LIN2, through the CTIA/OMTP switch (U32).
  Nothing in hardware moves the codec to the jack's microphone.
- HP_DET, GPIO 17, has a 20K pull-up (R164) to the jack's detect
  contact, which rests on the right channel's 2.2K to ground (R171): low
  with the jack empty, high with a plug in, which also turns Q7 on and
  holds the speaker amplifier's enable low. A driver holds the GPIO
  ("Headphone detection") and reports it as an input device, "ES8389-
  Audio Headphones", SW_HEADPHONE_INSERT, which 0060's Jack reads first;
  so the GPIO fallback is for other boards.

So:

- **Built-in and mic are both the codec**, and key 6 makes them real
  inputs: `PGAL Select` set to `Line 1P` or `Line 2P`
  (`src/platform/alsa_ctl.cpp`, libasound's control calls by dlopen, the
  item looked up by its name), then the device opened again. The value
  found is put back when the capture ends. *mic* is offered while the
  jack reports a plug, and only by key 6: with nothing chosen it is USB,
  then Bluetooth, then built-in, as headphones without a microphone
  would be silence. A plug pulled while it is chosen gives the choice
  up.
- **The codec's left channel alone.** It is opened in stereo and the
  left taken; 0054 to 0060 took miniaudio's average of both, the right
  on the grounded input, and so read the built-in microphone about 6 dB
  low (inferred, not measured). Other devices are still averaged to
  mono, as the Tab5's array.
- Without a codec (a PC), the default device, as before.

`tools/screenshots.sh` adds a null card named as the codec, and a
picture of each of key 6's four words.

*Checked:* ctest; the simulator on null devices, key 6 from USB to
Bluetooth to built-in to mic (`LOTHESOME_JACK=in`) and round, the codec
opened in stereo. *Not checked:* a CardputerZero -- the control's write,
the jack's microphone through LIN2, the 6 dB, and that putting PGAL back
leaves other apps as they were.

### 0062 -- a USB microphone unplugged: no more hang

Pulling a USB microphone out while it was in use left the app stuck on
it, and stuck again on exit. Reproduced off the board with a fake ALSA
card (`tools/unplug/fakeusb.c`) that, once "unplugged", does what the
kernel does for a disconnected card (`snd_disconnect_poll`): poll returns
at once with POLLERR|POLLNVAL, reads give -ENODEV. A stack trace showed:

- miniaudio's capture thread in `ma_device_wait__alsa`, which loops on
  poll() until POLLIN, and on POLLERR alone only logs -- so it spins,
  and the device stays "started";
- the worker, having seen the card leave the device list, in
  `ma_device_uninit`, which since 0.11.x no longer stops the device
  first (the `#if 0` in it, "no longer explicitly stopping") and only
  joins that thread. It never returns. Unchanged in 0.11.26.

So `Impl::close()` calls `ma_device_stop()` before `ma_device_uninit()`:
stopping writes the device's wakeup eventfd, which the poll loop does
check, and the thread leaves.

And a stall check: an open device whose frame count has not moved for
1.5 s (`kStall`, chosen) is taken as stopped, so opened again, or, if
that is refused, given up for the next input -- for a card that is dead
but still listed, which the device list alone would not catch. Between
the unplug and the worker's next look (up to `kPoll`, 2 s) miniaudio's
thread still spins one core.

`tools/unplug-test.sh` runs both cases: the card gone from the list, and
still in it. Against 0061 it fails ("hung, still running after
SIGTERM"); with this, both move to the codec and the app exits.

*Checked:* that test; key 6 round all four inputs with the fake card
live; ctest. *Not checked:* a CardputerZero, a real dongle unplugged --
and PulseAudio or PipeWire, whose backend in miniaudio is another path.

### 0063 -- the documents brought up to date

- `ARCHITECTURE.md`'s overview, "The program", was still 0001's: one
  task, one FFT, 64 bars. Now the Tab5 as it is -- the ELF in a box on
  core 1, the capture task on core 0, five stages, a bar a pixel column
  -- and the CardputerZero's app beside it.
- `CLAUDE.md`: the `umode` branch is in main (u-lothesome-0001 to 0013),
  so its own numbering and branch rules go; new patches take main's
  numbers and their entries go before its heading. The CardputerZero's
  rules gain what 0054 to 0062 learnt: an entry's checked and not
  checked, screenshots committed only when changed for a reason (the
  clock), `tools/unplug-test.sh` for capture changes, and where the
  board's audio facts come from.
- `README.md`: the CardputerZero's four inputs.
- `cardputerzero/README.md`: it has run on a board, and what has not
  been checked there; the `audio` and `input` groups; the codec not
  averaged; what follows *no sound from*.
- `app-builder.json`: the store's description names Bluetooth, and key
  6 for the jack's microphone.

*Checked:* the template's validator on the package, for the changed
`app-builder.json`; the facts against the code (`analyzer.c`'s tasks,
stages and `render()`; the app's capture). Nothing else changes.

### 0064 -- the jack's microphone first, PGAL kept, cards watched

From a board, after 0063: the Host/Slave warning works; unplugging a USB
microphone works, after a delay; with an analog headset in and the
built-in microphone shown, the headset's microphone -- its inline
control -- was what was heard.

The schematic (V0.6.1, page 9) has no switch on the MEMS microphone's
path: U29's OUT to ES_MIC1_P through R140 (0R) and C125, to LIN1. The
jack's microphone reaches only ES_MIC2, through U32. So `Line 1P` cannot
hear the headset, and what was heard means `PGAL Select` had been moved
to `Line 2P` while the app had the built-in microphone open -- by the
driver on the jack's event, is the guess; the app set PGAL only when it
opened an input, so a later change stood. Not confirmed: the log now
says.

- **PGAL kept** (`keep_codec_mic()`): each pass of the worker, with the
  codec open, PGAL is compared with the input's item, and if anything
  else has moved it, set back with a warning naming what it was.
- **The jack's microphone first**, after USB and Bluetooth and before
  the built-in one, while something is plugged in: the Tab5's order,
  and its answer to plain headphones -- an empty spectrum named for the
  jack. 0061 offered it only by key 6, which is what had the line say
  *built-in mic* with a headset in. Key 6 still has the built-in one,
  and the choice holds while the plug stays.
- **Cards watched** (`watch_devices()`): inotify on `/dev/snd`, so a
  card's nodes going or coming wake the worker at once instead of at the
  next 2 s look. A burst is read until it has been quiet 100 ms; nodes
  created wait a further second, for udev to give them their group --
  opened sooner, a card would be refused, and not tried again until
  unplugged. `LOTHESOME_SND_DIR` watches another directory. Bluetooth
  has no nodes there and keeps the poll. A card dead but still listed
  is still the stall check's, about five seconds.

`tools/unplug-test.sh` now removes the fake card's nodes from a made-up
`/dev/snd` too, and fails unless the move to the codec comes within a
second (`stdbuf -oL`, so the log is not held back): 118 ms here, where
it was up to 2 s.

The built-in microphone's low end is still not greyed: LinkMems's
datasheet for the LMA3729T381-OY3S gives its response only as a curve,
an image, which could not be read here.

*Checked:* the unplug test; `LOTHESOME_JACK=in` opening `codec:mic` at
start, key 6 then the built-in one, `=out` the built-in one; key 6's
four pictures as before; ctest. *Not checked:* a CardputerZero -- that
the driver is what moves PGAL, the warning when it does, and udev's
second being long enough.

### 0065 -- the built-in microphone's response, from its datasheet

On a board the low end of the graph moved with the built-in microphone,
so the question was whether to grey a deaf region as the Tab5 does
below 80 Hz (0013, 0033). LinkMems's datasheet for the LMA3729T381-OY3S
(M141, version 1.1, 17/05/2024), section 3.1, gives the response as a
curve with limits, 0 dB = 1 V/Pa, 20 Hz to 10 kHz:

- +1/-2 dB at 20 Hz, +/-1 dB from 50 Hz to 1 kHz;
- from about 2 kHz rising: +2/-1 dB near 2 kHz, +3/-1 dB at 5 kHz, and
  +8/+2 dB at 10 kHz;
- nothing above 10 kHz.

So there is no deaf region to grey: the microphone hears down to 20 Hz,
and the board's 1 uF coupling (C125, to LIN1) into the ES8389 has not
been seen to cut it -- what moved on the board is that. Nothing in the
code changes; the README says how to read the top octave instead. A
mark over 10 kHz, as the Tab5's grey band, is possible later, but the
Tab5 greys only what a source cannot hear, which this is not.

*Checked:* the datasheet's page 4, read from the PDF. *Not checked:*
the response through the board -- its port, the case, C125 and the
codec's own high-pass filter -- which only a measurement would give.

### 0066 -- the repository renamed: lothesome-audio-analyzer

The repository is now `Sudrien/lothesome-audio-analyzer`, without
"-for-m5tab5", since it holds the CardputerZero's app too. GitHub
redirects the old name, but what names the repository says the new one:
the settings' line beside "Libraries" (`analyzer.c`), the CardputerZero
package's `source_repo` (`app-builder.json`), and the `gh attestation
verify --repo` lines in both workflows and in 0035's entry above, which
is an instruction to copy. The README's first line names both boards.

Unchanged: the Tab5's file names -- `lothesome_<tag>_audio_analyzer_for_m5tab5*`,
the CMake project -- which name that build, not the repository, and
which a launcher or the web flasher may look for; and
feckless-libs-for-m5tab5, another repository.

*Checked:* `make -C m5tab5/test`; the CardputerZero package with the new
`source_repo` through the template's validator. *Not checked:* the
Tab5's settings drawn with the new line (`test/render` needs an
`idf.py build`), though it is 12 characters shorter than the old.

### 0067 -- the store's summary within 80 characters

`czdev publish` refused 0.4.0: "summary must be at most 80 characters
(currently 87)". The store's policy is a script in CardputerZero/packages,
`.github/scripts/store_meta_policy.py`, which `czdev` fetches and runs
before uploading; it counts characters (`len()` of the stripped string),
and only the top-level `summary` -- `locales` are not measured.

- `summary`: "Live audio analyzer: spectrum, 1/3-octave RTA, waterfall and
  sound level meter.", 79, the package's `description` with a full stop.
- `locales.pt.summary`, 91 though not checked: "medidor de nível
  sonoro" becomes "sonômetro", 77. The others were 27 to 78.
- `cardputerzero/README.md`'s paragraph on publishing said the
  categories and share code were placeholders, which they have not been
  since 0.4.0's listing; it now says what `czdev publish` checks.

*Checked:* the policy script itself (packages at its head), run on the
listing staged as `czdev` stages it -- screenshots and icon beside
`meta.json` -- with no errors or warnings; and on the old summary, giving
the same error as `czdev`. *Not checked:* `czdev publish` itself, and the
uniqueness of the title and share code, which needs the store's packages.

## The `umode` branch

The analyzer built for a box. It runs in RISC-V user mode, in one block
of PSRAM that the PMP grants it and nothing else, and the launcher
answers and checks every call it makes outside that block. The launcher
side is feckless-libs' `umode` branch, `u-feckless-0001` to `0023`, and
Avoidant's, `u-avoidant-0001`. Patches here are numbered
`u-lothesome-NNNN` (CLAUDE.md). The analyzer is the second app built for
the box, after Spurious, and the first to use what the box gained for
it: float maths and `heap_caps` in the ELF (u-feckless-0020), audio, USB
and the font (0021), the framebuffer granted beside the box (0022), and
threads (0023).

### u-lothesome-0001 -- the analyzer in a box

- `elf/CMakeLists.txt`: `feckless_abi_box_elf()` replaces
  `feckless_abi_elf()`. The ELF now links in `feckless_box_libc`: the
  pure part of libc, the float maths (`powf`, `cosf`, `atan2f`, `sqrtf`,
  `fmaxf` here and in esp-dsp's set-up) and `heap_caps_malloc`. The build
  fails if the ELF imports any of that. esp-dsp is still linked in,
  as `ELF_COMPONENTS`.
- `analyzer.c`: `feckless_abi_require_box()` beside
  `feckless_abi_require()`. `test/render/stub/feckless_box.h` stubs it
  for the PC render.
- `standalone.c`: the .bin runs its embedded ELF in a box, not through
  `feckless_abi_run()`, which would refuse it. It uses the largest PSRAM
  block less 3 MB, at most 16 MB, with a 64 KB stack for `app_main`. The
  analyzer does its own board, audio and USB set-up, all through the
  box.
- `sdkconfig.defaults`: `CONFIG_BOOTLOADER_REGION_PROTECTION_ENABLE=n`,
  as in Avoidant's and Spurious's umode branches. **`rm sdkconfig`.**
- `main/idf_component.yml`: the five feckless pins move from `v0.8.7` to
  `umode`, and `feckless_box_libc`, `feckless_umode` and
  `feckless_box_calls` are added. The IDF floor moves from 5.4.2 to 6.1.
  **`dependencies.lock` is not updated**: the next build re-resolves it.

How it runs in the box:
- `app_main` initialises the board and the audio, then starts the
  capture task with `xTaskCreatePinnedToCore()`. That is a thread of the
  box, with its stack in the box and its own host task.
- The capture task reads with `audio_out_capture_read()` or
  `uac_mic_read()`. These are unlocked host calls, so they don't block
  the drawing.
- `app_main` then draws in place into `gfx_fb()`. The first call grants
  the framebuffer, read and write, beside the box.
- Text goes through `ark12_glyph()`, which reads Ark12's tables. The
  tables are copied into the box because the ELF imports them.

The names were read from analyzer.c and its headers. Nothing has been
built against the box, so this patch is the first ESP-IDF build of
feckless-libs u-feckless-0020 to 0023. A name the box still lacks fails
the ELF's build (abicheck or boxcheck) or its load, by name, before any
of it runs.

*Not checked:* an ESP-IDF build of the ELF or the .bin; a board; the
PC render (`test/render` needs `managed_components`, so it builds only
after an ESP-IDF build). `menutest` and `spectrumtest` pass.

*What to look for on a Tab5*, standalone or under Avoidant's umode branch:
- in the ELF's build: `feckless_box_libc: boxed, N imports`;
- `feckless_umode: app in its box`;
- `thread 1: ... bytes of stack in the box`;
- `granted 0x........ (read, write) beside the box` for the framebuffer;
- the spectrum moving with sound;
- a USB microphone switching over.

If the screen stalls between frames, the drawing thread is computing a
long time between host calls, with interrupts held off (u-feckless-0017).

### u-lothesome-0002 -- the storage handler, for feckless_box_calls

The first build stopped while configuring:

```
Failed to resolve component 'feckless_storage_handler' required by
component 'feckless_box_calls': unknown name.
```

feckless_box_calls answers a boxed app's storage calls as well
(u-feckless-0007), so it needs the storage handler, which in turn
needs the FatFs and USB mass-storage forks. Spurious pins all three
itself; the analyzer never needed them. As with every feckless
component, the app pins them, at the same ref. `main/idf_component.yml`
adds `feckless_storage_handler`, `fatfs` and `usb_host_msc` at
`umode`. The analyzer makes no storage call, so they are linked into
the .bin and never called. **`dependencies.lock` re-resolves.**

### u-lothesome-0003 -- the framebuffer asked for once

feckless-libs' call stats (u-feckless-0029), in the box at 26 FPS,
`draw 31 ms (bars 19, blit 12)`:

```
  gfx_fb                     24492/s    5.89 us each  144.2 ms/s
  gfx_w                      24492/s    5.59 us each  137.0 ms/s
```

`repaint_rows()` asks for `gfx_fb()` and `gfx_w()` for every column it
paints, about 940 times a frame. Outside a box those were plain calls;
in one, each is a host call, a trap there and back. Together they were
about 11 ms of the 19 ms "bars" time. `waterfall_push()` asked for the
same pair once per batch.

Both now go through `fb_and_stride()`, which asks once and keeps the
answers in `s_fb`/`s_stride`. Neither changes after `gfx_init()`: the
panel is never rotated here, since `landmap.h` maps landscape onto it.
Before `gfx_init()` it keeps asking, as the code did before.
feckless-libs' u-feckless-0030 makes each such call cheaper as well
(about 1.2 µs, no lock).

*Expected:* "bars" back to about 8 ms and the frame near 40 FPS, as
before the box. *Not checked:* a board.

### u-lothesome-0004 -- the board on core 0, the analyzer on core 1

After u-lothesome-0003 the analyzer draws at about 48 FPS, but the
panel flashes cyan. That is a DSI underrun: the panel's DMA restart, an
interrupt every frame, is held off while the drawing thread computes
in long windows on the same core. feckless-libs' u-feckless-0031
explains it.

`standalone.c` now does what a launcher does. It brings up the board
first (`tab5io_init`, `lcd_init`, `gfx_init`, `touch_init`), on core
0, in the .bin's `app_main`, so the panel's interrupts belong to core
0. It then runs the analyzer with `feckless_umode_app_run_on(app, 1)`.
The analyzer's own `tab5io_init`, `lcd_init` and `gfx_init` find
everything up and return ESP_OK, as they do under Avoidant. Its capture
task was already pinned to core 1. `main/CMakeLists.txt` gains
`feckless_drivers` and `feckless_graphics_handler` for the .bin.

The audio and the USB host are still brought up by the analyzer, so
their interrupts are on core 1. The I2S capture sits behind about
20 ms of DMA buffers, more than a window lasts.

*Expected:* no cyan, at about the same FPS. *Not checked:* a board.

### u-lothesome-0005 -- the capture task on core 0

After 0004 the analyzer runs on core 1, but at 34 FPS, down from 48.
Everything core-bound slowed together: fft 2.7 → 4.0 ms, bars 3.5 →
4.6 ms, blit 12 → 16 ms. The capture task was pinned to core 1 too,
and at priority 5 it preempted the drawing whenever samples arrived,
with its own work on top: the meter's soft-float doubles, about 48 000
host calls a second.

It now runs on core 0. That doesn't bring back the cyan of 0004's
entry. The capture task makes a host call every few microseconds
(feckless-libs' call stats show about 54 000 a second), so its windows
are short and the panel's per-frame interrupt on core 0 isn't held off
by them. The drawing gets core 1 to itself.

*Expected:* the FFT back to about 2.7 ms and near 48 FPS, with no
cyan. *Not checked:* a board.

### u-lothesome-0006 -- the manifest names feckless_nvs_handler

feckless_box_calls requires `feckless_nvs_handler` by name since
u-feckless-0053 (a boxed app's NVS), and a sibling required by name is
fetched only if the app's manifest names it. The committed lock records
feckless-libs at 422cef0, before that, so the analyzer builds today; the
next build that re-resolves the lock would stop at the configure with

    Failed to resolve component 'feckless_nvs_handler' required by component
    'feckless_box_calls': unknown name.

as Errant's did (its u-errant-0006). `main/idf_component.yml` names it,
beside the storage components 0002 added for the same reason. The
analyzer keeps nothing in NVS.

*Checked:* ESP-IDF 6.1.1, component manager off, given only the feckless
components the manifest names, against feckless-libs' umode branch at
cfa96c9: without the entry the error above; with it the ELF passes both
checks and the .bin links. *Not checked:* a build with the component
manager, which writes the lock; a board.

### u-lothesome-0007 -- the ELF's ExternalProject names its install prefix

CMake 4.5 warns at every configure (policy CMP0225, new in 4.5):

    ExternalProject_Add(lothesome_elf) uses the default configure command
    without a CMAKE_INSTALL_PREFIX.

Unset, the policy keeps the old behaviour: the ELF's configure gets no
prefix, so CMake's default, `/usr/local`. Set NEW, it gets
`<INSTALL_DIR>`, the place in the build tree ExternalProject keeps for
it. `main/CMakeLists.txt` now passes `-DCMAKE_INSTALL_PREFIX=<INSTALL_DIR>`
itself; ExternalProject warns only when the caller names no prefix, so
it is quiet, and every CMake from 3.16 up does the same thing. Nothing is
installed (`INSTALL_COMMAND ""`), so the only change is the prefix
itself, which also goes on the ELF build's `find_*()` search path: an
empty directory.

*Checked:* the condition read from CMake's current ExternalProject.cmake
(the warning is given only when no CMAKE_INSTALL_PREFIX is in the
arguments); a clean ESP-IDF 6.1.1 build with CMake 3.28, component
manager off, the ELF build's cache showing
`CMAKE_INSTALL_PREFIX=.../esp-idf/main/lothesome_elf-prefix`, its output as
before. *Not checked:* CMake 4.5 itself, which the session has no copy
of (4.4.5 is the newest it can install); a board.

### u-lothesome-0008 -- CMP0225 for ESP-IDF's own ExternalProject

After the ELF's ExternalProject named its prefix, CMake 4.5 still warned
once per configure, for ESP-IDF's:

    ExternalProject_Add(bootloader) uses the default configure command without
    a CMAKE_INSTALL_PREFIX.
      /opt/esp-idf/6.1/esp-idf/components/bootloader/project_include.cmake:127

That call is ESP-IDF's, and a `cmake_policy(SET CMP0225 NEW)` in the
project does not reach it: CMake runs a function with the policies in
force where it was defined, and ESP-IDF's `project()` and
`idf_build_process()` are defined in project.cmake after its own
`cmake_minimum_required(VERSION 3.22)`, which leaves CMP0225 unset. What
does reach it is `CMAKE_POLICY_DEFAULT_CMP0225`, the default that
`cmake_minimum_required()` gives a policy newer than its version. So
`m5tab5/CMakeLists.txt`, `m5tab5/elf/CMakeLists.txt` set it to NEW after their own `cmake_minimum_required()` and
before project.cmake. NEW passes `CMAKE_INSTALL_PREFIX=<INSTALL_DIR>` to
the bootloader's configure; its install step is empty, so nothing else
changes. Older CMake ignores the variable.

*Checked*, on ESP-IDF 6.1.1 with CMake 4.4 (the newest the session can
install; it has no CMP0225), by the same route with CMP0168: a
`cmake_policy(SET … NEW)` before `project()` leaves it unset at the
bootloader's ExternalProject call, and `CMAKE_POLICY_DEFAULT_CMP0168` set
before project.cmake makes it NEW there. Then the change itself: every
project configures with CMake 3.28 and 4.4 without warnings, and the
firmware builds as before. *Not checked:* CMake 4.5; a board.

### u-lothesome-0009 -- the ELF beside the .bin

`main/CMakeLists.txt` copies the ELF from `build/elf/` to
`build/lothesome_analyzer.app.elf`, beside the .bin, as Errant's and
Spurious's builds do: one build, and the two files it makes side by side.
Nothing else changes.

*Checked:* a clean ESP-IDF 6.1.1 build, component manager off, against
feckless-libs at cfa96c9: the ELF passes both checks (53 imports), the
.bin links with no warnings, and the copy is byte for byte the ELF.

### u-lothesome-0010 -- external USB hub support

lothesome never enabled external USB hub support, so a hub (or a composite
adapter presenting one) gave `HUB: External Hubs support disabled` and the
device behind it never came up. The rest of the fleet sets these; lothesome
now matches.

    CONFIG_USB_HOST_HUBS_SUPPORTED=y
    CONFIG_USB_HOST_HUB_MULTI_LEVEL=y

**rm sdkconfig.**

*Checked:* the option names against the fleet's sdkconfigs. *Not checked:* an
ESP-IDF build; a hub on a board.

### u-lothesome-0011 -- feckless-libs followed at main

feckless-libs has one branch now, main (its 9029); `v0.13.x` is deleted, so
a build pinned to it no longer resolves. The 13 feckless pins in
`m5tab5/main/idf_component.yml` go from `version: "v0.13.x"` to
`version: "main"`.

**A manifest change: the next build re-resolves `dependencies.lock`.** It
should move every feckless component from 7e35ac0 to main's head (v0.13.2,
aac2260 at the time of writing); read the rest of its diff before
committing it. *Not checked:* the re-resolve, a build.

### u-lothesome-0012 -- the README brought up to date

`README.md` only. Building: ESP-IDF 6.1 or later (the floor since
u-lothesome-0001), the ELF run in a box, its copy beside the .bin
(u-lothesome-0009), and feckless-libs followed at `main` rather than a tag
(u-lothesome-0011). Sources: a USB microphone may sit behind a hub
(u-lothesome-0010). *Not checked:* a microphone behind a hub on a board.

### u-lothesome-0013 -- the screen in seven languages, from glyphs of its own

A **Language** section in the settings, after MON: seven buttons in two
rows (four and three), each language in its own name, the one in use lit
-- English, Simplified Chinese, Japanese, Spanish, Portuguese, French and
Italian, Defeatist's set and order. A tap switches at once; the choice is
kept in NVS (`lothesome`, `lang`) and read before anything is drawn. It
is the only setting kept: the view, the weighting and MON stay the
session's.

- **The machinery** is Defeatist's, as Errant Moving Map and Jinxed Writer
  have it: `main/i18n.h` (`_()`, `N_()`, `same()`), `main/i18n.c`,
  `tools/i18n.py` turning `i18n/*.yml` into `main/i18n_tab.c`, the text
  raw-deflated and inflated into PSRAM at start by `main/inflate.c`
  (Errant's; a box cannot reach the ROM's tinfl). 20 strings, all
  translated. Kept English, by `same()` or unmarked: the title, units and
  the meter line (dBFS, LAeq ..., fps), CLIP, MON as a tag, 1/3 OCT, USB.
- **Glyphs of its own.** land_text() drew from `ark12_glyph()`, an inline
  function reading the launcher's ark12 tables through the ABI with the
  ELF's own build of `ark12.h`'s sizes. Under a launcher built with
  `CONFIG_FECKLESS_GFX_FONT_FILES` (Avoidant since u-avoidant-0017) those
  tables are ark12_min's 20 runs where this ELF searches 3350 -- reads
  past their end -- and there is no CJK either way. Now
  `main/glyphs_tab.c` holds every glyph the analyzer draws -- printable
  ASCII and the translations' characters, 210 -- cut from feckless-libs'
  Fusion Pixel files (whose Latin is Ark Pixel's) by `tools/gen_glyphs.py`,
  and land_text() reads UTF-8 and draws from that alone (`main/glyphs.h`).
  Nothing of the launcher's fonts is read; `ark12.h` is only ARK12_H.
- **menu.h**: the section's place (`SET_LANG_Y`, `SET_LANG_H`,
  `set_lang_btn_x/y()`), `SET_HIT_LANG + i`, the libraries after it;
  `test/menutest.c` checks every button, the gap between the rows, and the
  new content height.
- **NVS in a box**: the ELF requires the ABI's nvs section
  (`feckless_abi_nvs`, `feckless_abi_require_nvs()`), and standalone.c
  brings NVS up and names `lothesome` for the box, as Avoidant names it
  from the file's name.
- `test/Makefile` runs `tools/i18n.py check` and `test/i18ntest.c` (Jinxed
  Writer's, over this table); `test/render` links the glyphs and the
  table, and takes `RENDER_LANG=0..6`.

**A manifest change** (`feckless_abi_nvs` added): the next build
re-resolves `dependencies.lock`; read its diff before committing it. The
glyphs need feckless-libs v0.13.5 or later to be regenerated
(`tools/gen_glyphs.py`, the Fusion files); the committed table needs
nothing.

*Checked:* `make -C test` (spectrum, menu, i18n and the YAML), the
renderer in English, Japanese and French with every label inside its
button, and analyzer.c, i18n.c, i18n_tab.c, inflate.c and glyphs_tab.c
compiled for the ELF with ESP-IDF 6.1.1 (esp-dsp's header stubbed).
*Not checked:* standalone.c's build, a board, the language kept across a
power-off.
