/*
 * analyzer.c -- the Tab5's two microphones as a 64-band spectrum.
 *
 * A port of original/Tab5_SpectrumAnalyzer.ino from Arduino and
 * M5Unified to ESP-IDF and the feckless libraries. Same program: capture
 * 1024 samples at 48 kHz, Hamming window, FFT, 64 log-spaced bars in
 * dBFS with attack/release ballistics and peak markers, and only the
 * rows that changed redrawn. The arithmetic is spectrum.h; this file is
 * the hardware and the drawing.
 *
 * What replaced what:
 *
 *   M5.begin()           tab5io_init(), lcd_init(), gfx_init()
 *                        (feckless-drivers, feckless-graphics-handler)
 *   M5.Mic               audio_out_init() + audio_out_capture_*()
 *                        (feckless-drivers): the same ES7210, read as
 *                        stereo int32 at 24-bit scale and averaged to
 *                        mono here
 *   arduinoFFT           esp-dsp's dsps_fft2r_fc32(), with the Hamming
 *                        window computed here -- esp-dsp has none
 *   M5.Display drawing   straight into gfx_fb(), then gfx_blit() of the
 *                        rows that changed; text in Ark12 rather than
 *                        M5GFX's 6x8 font. 0006: in landscape drawn by
 *                        this file onto gfx's portrait rows (landmap.h)
 *   Serial.printf        ESP_LOGI
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "esp_app_desc.h"
#include "esp_dsp.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"  /* 0026 */
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "audio_out.h"
#include "feckless_abi.h"  /* 0039 */
#include "feckless_abi_nvs.h"  /* u-lothesome-0013 */
#include "feckless_box.h"  /* u-lothesome-0001 */
#include "feckless_launcher.h"  /* 0052: the settings' way back */
#include "gfx.h"
#include "lcd.h"
#include "tab5io.h"
#include "touch.h"        /* 0014 */
#include "uac.h"          /* 0008 */
#include "usbhost.h"      /* 0008 */
#include "ark12.h"        /* 0006: ARK12_H, the line height */
#include "glyphs.h"       /* u-lothesome-0013: the glyphs, drawn turned */
#include "i18n.h"         /* u-lothesome-0013: the screen's languages */

#include "landmap.h"      /* 0006 */
#include "menu.h"         /* 0036 */
#include "libversions.h"  /* 0036: generated; 0050: by feckless_libversions(), elf/ */
#include "monoring.h"     /* 0003 */
#include "nvs_handler.h"  /* u-lothesome-0013: the language, kept */
#include "spectrum.h"

static const char *TAG = "analyzer";

/*
 * The sketch used setRotation(3): landscape, the same way up as the
 * printing on the back of the case. 0002 got that from GFX_ROT_270,
 * confirmed acceptable on the board; 0006 keeps gfx at GFX_ROT_0 and
 * draws the same landscape picture itself, through landmap.h, so every
 * blit is a straight copy of panel rows. LAND_W x LAND_H is the
 * landscape the layout below is written in.
 */
#define LAND_W              (LCD_V_RES)     /* 1280 */
#define LAND_H              (LCD_H_RES)     /* 720 */

/* The backlight, 0-100. The player's default (its LCD_BRIGHTNESS_PERCENT). */
#define ANALYZER_BACKLIGHT  (80)

/* Optional frame cap; 0 = unlimited. Only for cutting power draw. */
#define FRAME_LIMIT_HZ      (0)

/* Text, in Ark12 cells (12 px tall at scale 1). M5GFX's setTextSize(n)
 * was 8n px; these are the nearest that read cleanly at 12-px steps. */
#define TITLE_SCALE         (3)     /* was setTextSize(4), 32 px; now 36 */
#define LABEL_SCALE         (2)     /* was 2 (16 px) and 3 (24 px); now 24 */

/* Colours. TFT_DARKGREY and TFT_LIGHTGREY are M5GFX's 0x7BEF and 0xD69A. */
#define COL_BLACK           RGB(0, 0, 0)
#define COL_WHITE           RGB(255, 255, 255)
#define COL_GRID            RGB(45, 45, 45)
#define COL_PEAK            COL_WHITE
#define COL_BASE            ((uint16_t)0x7BEF)
#define COL_LABEL           ((uint16_t)0xD69A)
#define COL_DEAF            RGB(28, 28, 28)  /* 0013: below the source's floor */
#define DEAF_LINE_H         (3)              /* 0033: the red line at -90, px */
#define COL_CLIP            RGB(255, 40, 40) /* 0014 */

/*
 * 0015: the waterfall mode. The bars shrink to a strip and the last ten
 * seconds scroll down under them, newest at the top, on the same
 * frequency axis, so a line in one is a line in the other.
 *
 * Scrolling is a memmove per column. A landscape column is a panel row
 * (landmap.h), and the waterfall's rows are a contiguous run of it, so
 * moving the picture down one row is one short move along each panel
 * row: 1090 of 844 bytes. A ring in the shadow would save nothing,
 * because gfx_blit() sends whole panel rows from a buffer laid out as
 * the screen is: the ring would have to be put back in order every
 * frame, which is the same copy. And the bars already dirty nearly
 * every column a frame, so the waterfall adds no blit.
 */
#define WF_ROWS_PER_SEC     (40.0f)  /* time down the waterfall */
#define STRIP_H             (140)    /* the bars, in waterfall mode */
#define WF_GAP              (8)
#define KEY_W               (16)     /* the colour key, right of the graph */
#define MODE_COUNT          (3)      /* 0016: BARS, 1/3 OCT, FALL */

/*
 * 0036: the view buttons (0015, 0016), FAST/SLOW (0016) and MON (0030)
 * are in the menu under the gear, top right, with LICENCES; menu.h has
 * where, and where a press counts (0021's lesson, kept). What is on is
 * still said on the graph's screen: MON and the weighting as tags left
 * of the fps, the view by the view itself.
 */
#define TAG_Y               (78)     /* draw_fps()'s line */

/*
 * 0030: monitoring -- what a headset hears, back in its ears. MON, in
 * the menu (0036) and in every view, off at every boot. It plays only to a
 * headset's own headphones: the jack's, through feckless-drivers'
 * audio_out_monitor_write(), or a USB headset's own output, never the
 * speaker and never for the built-in microphones, which the speaker
 * would feed back into. At a fixed level, MON_VOLUME.
 */
#define MON_VOLUME          (40)     /* percent: audio_out_set_volume(), both outputs */
#define OCT_GAP             (6)      /* between bands */
#define COL_PARTIAL         ((uint16_t)0x7BEF)   /* a band cut by Nyquist */

#define MAX_GRAPH_H         (800)   /* bound for the row tables */

/* ---- capture and FFT buffers: static, never on the task's stack ---- */

/*
 * 0003: the capture task's side. It reads CAPTURE_CHUNK stereo frames at
 * a time -- one DMA buffer's worth (feckless-drivers' CAPTURE_DMA_FRAMES)
 * -- averages them to mono and appends them to s_ring. See monoring.h
 * for why this is a task of its own.
 */
#define CAPTURE_CHUNK       (120)
#define CAPTURE_STACK       (4096)
#define CAPTURE_PRIO        (5)     /* above app_main's 1: it must never wait on a draw */
/* u-lothesome-0005: core 0. In a box app_main runs on core 1 (0004), away
 * from the panel's interrupts on core 0; this task makes a host call every
 * few microseconds (about 54 000 a second), so its windows are short and do
 * not hold those interrupts off, and it no longer takes core 1's time from
 * the drawing. Sharing core 1 had the FFT at 4.0 ms (2.7 alone) and the
 * frame at 34 FPS (48 alone). */
#define CAPTURE_CORE        (0)

/* Fresh samples a frame waits for before redrawing, so a fast draw does
 * not repaint the same audio. 256 is 5.3 ms at 48 kHz. */
#define FRAME_HOP           (256)

static int32_t    s_frames[CAPTURE_CHUNK * 2];              /* capture, stereo */
static float      s_chunk[CAPTURE_CHUNK];                   /* the same, mono */
static monoring_t s_ring;
static float      s_mono[SPECTRUM_FFT_SIZE];                /* the window, oldest first */
static float   s_window[SPECTRUM_FFT_SIZE];
static float   s_fft[SPECTRUM_FFT_SIZE * 2] __attribute__((aligned(16)));  /* re, im */
static float   s_mag[SPECTRUM_FFT_SIZE / 2];

/*
 * 0013, 0032: the stages (spectrum.h). Stage 0 is s_ring and s_mag. The
 * capture task halves each chunk four times into the rings of stages 1
 * to 4, and each frame runs the newest window of every stage through the
 * one FFT buffer, s_fft, into that stage's magnitudes. The rings are in
 * PSRAM: four of 16 KB would be internal RAM the DMA needs (0026).
 */
static float          s_hb_taps[SPECTRUM_HB_TAPS];
static spectrum_hb_t  s_hb[SPECTRUM_STAGES];                 /* [1..4] */
static float          s_hb_buf[2][CAPTURE_CHUNK / 2 + 1];
static monoring_t    *s_stage_ring[SPECTRUM_STAGES];         /* [0] is &s_ring */
static float          s_stage_mag[SPECTRUM_STAGES - 1][SPECTRUM_FFT_SIZE / 2];
static float         *s_mags[SPECTRUM_STAGES];               /* [0] is s_mag */

/*
 * 0014: the sound level meter (spectrum.h), run by the capture task on
 * every sample. It publishes its readings after each chunk; each is one
 * aligned 32-bit store, and a reader that mixes two chunks' worth sees
 * readings 2.5 ms apart, which no display can show. The drawing loop
 * asks for a reset through s_meter_reset_req and the capture task, the
 * meter's only writer, does it.
 */
static spectrum_meter_t s_meter;
static volatile float   s_pub_laeq = -180.0f, s_pub_lafmax = -180.0f, s_pub_lcpeak = -180.0f;
static volatile float   s_pub_secs;
static volatile bool    s_pub_clip;
static volatile bool    s_meter_reset_req;

#define METER_DRAW_US       (250000)    /* the readout's refresh */
#define RESET_HOLD_US       (500000)    /* a press this long resets: not a tap,
                                         * which a stray contact can make
                                         * (feckless-drivers' touch.c, 0503) */
#define TOUCH_POLL_US       (50000)

/* ---- layout ---- */
static int s_w, s_h;
static int s_left, s_right, s_top, s_bottom, s_graph_w, s_graph_h;
static int s_axis_y;                 /* 0015: where the frequency labels hang */

/* 0016: in the buttons' order. */
typedef enum { MODE_SPECTRUM, MODE_OCT, MODE_WATERFALL } view_mode_t;
static view_mode_t s_mode = MODE_SPECTRUM;      /* 0015 */
static int    s_wf_top, s_wf_h;
static float  s_wf_frac[LAND_W];           /* this frame's level per column, unsmoothed */
static float  s_wf_acc;

/*
 * 0025: the scroll in batches. On the board the memmove costs 16 ms
 * whether it moves the picture one row or many, so rows owed are held
 * here, each with its own frame's colours, and the picture moves once
 * per WF_BATCH of them: a quarter of the memmoves for the same rows.
 * The newest row is up to WF_BATCH - 1 frames late reaching the screen,
 * and the picture steps WF_BATCH px at a time, about ten times a second.
 */
#define WF_BATCH            (4)
#define WF_QUEUE            (16)     /* a slow frame can owe more than a batch */
/* 0026: in PSRAM. As a static it was 40 KB of the internal RAM the
 * capture and USB DMA buffers need; on the board the largest free
 * DMA-capable block fell from 168 KB to 104 KB. */
static uint16_t (*s_wf_q)[LAND_W];         /* [WF_QUEUE], oldest first, by column b */
static int      s_wf_qn;
static uint16_t s_heat[256];               /* spectrum_heat_rgb(), as 565 */

/* 0016: the 1/3-octave view. Its bands reuse s_level/s_peak/s_prev_*
 * by index; s_oct_e is each band's time-weighted mean square. */
static spectrum_oct_t s_oct[SPECTRUM_OCT_BANDS];
static float s_oct_e[SPECTRUM_OCT_BANDS];
static bool  s_oct_deaf[SPECTRUM_OCT_BANDS];
static bool  s_oct_slow;                   /* Fast by default */
static int   s_oct_slot;                   /* px a band, gap included */
static float s_max_hz = SPECTRUM_LOG_MAX_HZ;    /* 0008: the source's Nyquist */
static int   s_first_col;    /* 0013: the first column the source can hear */

/* The colour of each row, by height above the baseline, and whether a
 * dB gridline sits there. By row, never by level: see spectrum_row_rg(). */
static uint16_t s_row_colour[MAX_GRAPH_H + 1];
static bool     s_row_grid[MAX_GRAPH_H + 1];

/* ---- per bar ----
 * 0012: a bar is one pixel column of the graph, s_graph_w of them, so
 * the axis shows every bin the FFT has rather than 64 averages of them.
 * LAND_W bounds the count. */
static spectrum_band_t s_band[LAND_W];
static float s_level[LAND_W];    /* smoothed 0..1, what is drawn */
static float s_peak[LAND_W];     /* peak hold 0..1 */
static int   s_prev_h[LAND_W];   /* last bar height, px */
static int   s_prev_peak_y[LAND_W];

static void freq_label(float hz, char *out, size_t out_len)
{
    if (hz >= 1000.0f) {
        const float k = hz / 1000.0f;
        snprintf(out, out_len, k >= 10.0f ? "%.0fk" : "%.1fk", k);
    } else {
        snprintf(out, out_len, "%d", (int)hz);
    }
}

/* ---- 0006: drawing in landscape on a portrait buffer ----
 * Everything below takes landscape coordinates and lands it where
 * landmap.h says. gfx's own text calls draw upright on the panel, so
 * text is drawn here from glyphs, turned (u-lothesome-0013: the ELF's
 * own, glyphs.h). */

static void land_fill(int x, int y, int w, int h, uint16_t c)
{
    const landmap_rect_t r = landmap_rect(x, y, w, h, LAND_W);
    gfx_fill_rect(r.x, r.y, r.w, r.h, c);
}

/* A horizontal landscape run is a panel column; one pixel wide. */
static inline void hline(int x, int y, int w, uint16_t c)
{
    land_fill(x, y, w, 1, c);
}

/* u-lothesome-0013: UTF-8, from the ELF's own glyphs (glyphs.h) -- ASCII
 * and every character of the translations -- and no longer from
 * ark12_glyph(), which read the launcher's tables with this build's
 * sizes. A character not there is skipped by a narrow cell. */
#define LAND_SKIP_W     (7)         /* src: Ark12's narrow cell and its gap, as before */

static int land_text_w(const char *s, int scale)
{
    int w = 0;
    while (*s) {
        const glyph_t *g = glyph_find(glyph_utf8(&s));
        w += (g ? g->adv : LAND_SKIP_W) * scale;
    }
    return w;
}

static void land_text(int x, int y, const char *s, int scale, uint16_t c)
{
    while (*s) {
        const glyph_t *g = glyph_find(glyph_utf8(&s));
        if (!g) { x += LAND_SKIP_W * scale; continue; }
        for (int row = 0; row < GLYPH_H; row++)
            for (int col = 0; col < g->w; col++)
                if (g->rows[row] & (1u << col))
                    land_fill(x + col * scale, y + row * scale, scale, scale, c);
        x += g->adv * scale;
    }
}

/* Send landscape columns [x0, x1) to the glass: panel rows, contiguous. */
static void land_blit(int x0, int x1)
{
    int y0, y1;
    landmap_rows(x0, x1, LAND_W, &y0, &y1);
    gfx_blit(y0, y1);
}

/* One landscape row's colours for one bar, top to bottom: the panel
 * columns of that bar's rows. MAX_GRAPH_H bounds it. */
static uint16_t s_line[LAND_H];

/* 0015: the graph's frame for the mode. In waterfall mode the bars are
 * STRIP_H tall and the graph stops short of the right edge, for the key. */
static void set_geometry(void)
{
    s_left = 100;               /* room for the dB labels */
    s_top  = 104;               /* clear of the title and, 0014, the meter */
    s_axis_y = s_h - 46;        /* room for the frequency labels */
    if (s_mode == MODE_WATERFALL) {
        s_right  = s_w - 90;
        s_bottom = s_top + STRIP_H;
        s_wf_top = s_bottom + WF_GAP;
        s_wf_h   = s_axis_y - s_wf_top;
    } else {
        s_right  = s_w - 10;
        s_bottom = s_axis_y;
        s_wf_top = s_wf_h = 0;
    }
    s_graph_w = s_right - s_left;
    s_graph_h = s_bottom - s_top;
    if (s_graph_h > MAX_GRAPH_H) s_graph_h = MAX_GRAPH_H;
    s_bottom = s_top + s_graph_h;
    s_wf_acc = 0.0f;
    s_wf_qn = 0;                /* 0025 */
}

/* 0036: the gear and the tags, top right; menu.h, and 0051's settings below. */
static void draw_top_right(void);

/* 0015: the waterfall's time labels and its colour key. */
static void draw_waterfall_static(void)
{
    const int label_h = ARK12_H * LABEL_SCALE;
    for (int sec = 0; ; sec += 2) {
        const int y = s_wf_top + (int)((float)sec * WF_ROWS_PER_SEC);
        if (y > s_wf_top + s_wf_h - label_h) break;
        char buf[16];    /* 0017: room for any int, as -Wformat-truncation wants */
        if (sec == 0) snprintf(buf, sizeof(buf), "%s", _("now"));
        else          snprintf(buf, sizeof(buf), "-%d s", sec);
        const int tw = land_text_w(buf, LABEL_SCALE);
        land_text(s_left - tw - 8, sec == 0 ? y : y - label_h / 2, buf, LABEL_SCALE, COL_LABEL);
    }
    const int kx = s_right + 14;
    for (int y = 0; y < s_wf_h; y++) {
        const int i = 255 - (y * 255) / (s_wf_h - 1);
        land_fill(kx, s_wf_top + y, KEY_W, 1, s_heat[i]);
    }
    for (int db = 0; db >= (int)SPECTRUM_MIN_DBFS; db -= 30) {
        const float frac = ((float)db - SPECTRUM_MIN_DBFS) / (SPECTRUM_MAX_DBFS - SPECTRUM_MIN_DBFS);
        int y = s_wf_top + (int)((1.0f - frac) * (float)(s_wf_h - 1)) - label_h / 2;
        if (y < s_wf_top) y = s_wf_top;
        if (y > s_wf_top + s_wf_h - label_h) y = s_wf_top + s_wf_h - label_h;
        char buf[8];
        snprintf(buf, sizeof(buf), "%d", db);
        land_text(kx + KEY_W + 6, y, buf, LABEL_SCALE, COL_LABEL);
    }
    hline(s_left, s_wf_top + s_wf_h, s_graph_w, COL_BASE);
}

static void draw_static(void)
{
    land_fill(0, 0, s_w, s_h, COL_BLACK);
    land_text(10, 4, same("Lothesome Audio Analyzer"), TITLE_SCALE, COL_WHITE);

    for (int h = 0; h <= s_graph_h; h++) {
        int r, g;
        spectrum_row_rg((float)h / (float)s_graph_h, &r, &g);
        s_row_colour[h] = RGB(r, g, 0);
        s_row_grid[h] = false;
    }

    /* dBFS ticks every 10 dB from the floor up to 0, labelled on the left.
     * 0015: every 30 on the waterfall's short strip, where 10 would crowd. */
    const int label_h = ARK12_H * LABEL_SCALE;
    const int step = s_graph_h < 300 ? 30 : 10;
    int first = ((int)SPECTRUM_MIN_DBFS / step) * step;
    if (first < SPECTRUM_MIN_DBFS) first += step;
    for (int db = first; db <= (int)SPECTRUM_MAX_DBFS; db += step) {
        const float frac = ((float)db - SPECTRUM_MIN_DBFS) /
                           (SPECTRUM_MAX_DBFS - SPECTRUM_MIN_DBFS);
        const int h = (int)(frac * (float)s_graph_h);
        if (h < 0 || h > s_graph_h) continue;
        s_row_grid[h] = true;
        const int y = s_bottom - h;
        hline(s_left, y, s_graph_w, COL_GRID);

        char buf[16];    /* 0017: the step is no longer a constant (0016) */
        snprintf(buf, sizeof(buf), "%d", db);
        const int tw = land_text_w(buf, LABEL_SCALE);
        land_text(s_left - tw - 8, y - label_h / 2, buf, LABEL_SCALE, COL_LABEL);
    }
    land_text(10, s_top - label_h - 4, same("dBFS"), LABEL_SCALE, COL_LABEL);

    /* 0016: the 1/3-octave view labels its octave centres, under the
     * bands, which are evenly spaced slots rather than the log axis. */
    if (s_mode == MODE_OCT) {
        static const char *const oct_label[SPECTRUM_OCT_BANDS] = {
            [2] = "31.5", [5] = "63", [8] = "125", [11] = "250", [14] = "500",
            [17] = "1k", [20] = "2k", [23] = "4k", [26] = "8k", [29] = "16k",
        };
        for (int b = 0; b < SPECTRUM_OCT_BANDS; b++) {
            if (!oct_label[b]) continue;
            const int tw = land_text_w(oct_label[b], LABEL_SCALE);
            land_text(s_left + b * s_oct_slot + s_oct_slot / 2 - tw / 2, s_axis_y + 10,
                      oct_label[b], LABEL_SCALE, COL_LABEL);
        }
        hline(s_left, s_bottom, s_graph_w, COL_BASE);
        draw_top_right();                   /* 0036 */
        gfx_blit(0, gfx_h());
        return;
    }

    /* Frequency labels along the log axis. */
    static const float label_hz[] = { 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 };
    for (size_t i = 0; i < sizeof(label_hz) / sizeof(label_hz[0]); i++) {
        const float f = label_hz[i];
        if (f < SPECTRUM_LOG_MIN_HZ || f > s_max_hz) continue;
        char buf[8];
        freq_label(f, buf, sizeof(buf));
        int x = spectrum_freq_x_at(f, s_graph_w, s_max_hz);
        if (x > s_graph_w - 60) x = s_graph_w - 60;
        if (x < 0) x = 0;
        land_text(s_left + x, s_axis_y + 10, buf, LABEL_SCALE, COL_LABEL);
    }

    hline(s_left, s_bottom, s_graph_w, COL_BASE);
    if (s_mode == MODE_WATERFALL) draw_waterfall_static();
    draw_top_right();                       /* 0036 */
    gfx_blit(0, gfx_h());
}

/* Repaint rows [y_top..y_bot] of one bar's column with what belongs
 * there now. Called only on rows that changed since the last frame.
 *
 * 0006: in panel terms the bar is w panel rows, and its landscape rows
 * y_top..y_bot are one contiguous span of each of them -- so the colours
 * are worked out once into s_line and copied w times. */
/* u-lothesome-0003: the framebuffer and its stride, asked for once. In a box
 * gfx_fb() and gfx_w() are host calls -- a trap each way, about 6 us -- and
 * repaint_rows() asked for both per column, about 940 times a frame: 11 ms
 * of a 31 ms frame (feckless-libs u-feckless-0029's call stats). Neither
 * changes once gfx_init() has run: the panel is not rotated here (landmap.h
 * maps landscape onto it). */
static uint16_t *s_fb;
static int s_stride;

static uint16_t *fb_and_stride(int *stride)
{
    if (!s_fb) {
        s_fb = gfx_fb();
        s_stride = gfx_w();
    }
    *stride = s_stride;
    return s_fb;
}

static void repaint_rows(int xs, int w, int y_top, int y_bot, int bar_top_y, int peak_y,
                         bool partial)
{
    if (y_top < s_top)        y_top = s_top;
    if (y_bot > s_bottom - 1) y_bot = s_bottom - 1;
    if (y_top > y_bot) return;
    for (int y = y_top; y <= y_bot; y++) {
        uint16_t c;
        if (y == peak_y)                        c = COL_PEAK;
        else if (y >= bar_top_y)                c = partial ? COL_PARTIAL       /* 0016 */
                                                            : s_row_colour[s_bottom - y];
        else if (s_row_grid[s_bottom - y])      c = COL_GRID;
        else                                    c = COL_BLACK;
        s_line[y] = c;
    }
    const landmap_rect_t r = landmap_rect(xs, y_top, w, y_bot - y_top + 1, LAND_W);
    int stride;
    uint16_t *fb = fb_and_stride(&stride);     /* u-lothesome-0003 */
    for (int py = r.y; py < r.y + r.h; py++)
        memcpy(fb + (size_t)py * (size_t)stride + (size_t)r.x, &s_line[y_top],
               (size_t)r.w * sizeof(uint16_t));
}

/*
 * 0007: where the sound comes from. The capture task owns the choice and
 * publishes it for the drawing loop, which names it on screen.
 *
 *   SRC_BUILTIN  the two array microphones, stereo, 24-bit scale
 *   SRC_JACK     a headset's microphone on the 3.5 mm jack: the ES7210's
 *                fourth channel, mono, 16-bit values (audio_out.h)
 *
 * The jack is chosen whenever audio_out_headphones() says something is
 * plugged in. That cannot tell a headset from plain headphones -- the
 * jack detects a plug, not a microphone -- so plain headphones give an
 * empty spectrum labelled "headset jack", which is the honest answer.
 */
typedef enum { SRC_BUILTIN, SRC_JACK, SRC_USB, SRC_COUNT } source_t;

static const char *const k_source_name[SRC_COUNT] = {     /* u-lothesome-0013: _() where drawn */
    [SRC_BUILTIN] = N_("built-in mics"),
    [SRC_JACK]    = N_("headset jack"),
    [SRC_USB]     = "USB",
};

/*
 * 0008: a USB microphone -- a UAC headset or a USB mic on the USB-A port
 * -- is preferred over both of the above whenever one is announced. It
 * runs at its own rate (uac.h: 48 kHz if offered, else 44.1, else its
 * highest), which the drawing loop rebuilds the bars for. s_rate and
 * s_usb_label are written by the capture task BEFORE s_source, so a
 * reader that sees the new source sees them too.
 */
static volatile uint32_t s_rate = SPECTRUM_SAMPLE_RATE;
static char s_usb_label[48];       /* the product name */
static char s_usb_suffix[32];      /* 0033: ", 44 kHz, 98 dB": kept whole on screen */
static uint8_t s_usb_channels;
static uint8_t s_usb_bits = 16;       /* 0028: the width uac_mic_read() hands back */
static uint32_t s_usb_refused_gen = UINT32_MAX;   /* uac_generation() at a refusal */

#define SOURCE_POLL_US      (250000)    /* how often a plug is looked for */

static volatile int s_source = SRC_BUILTIN;

static volatile bool s_mon_want;          /* 0030: the button; read by the capture task */
static bool          s_mon_usb_on;        /* the USB output streaming for it */
static uint32_t      s_mon_usb_refused;   /* uac_generation() at a refused start */
static int16_t       s_mon_buf[CAPTURE_CHUNK * 2];

/* 0030: whether the source can be monitored now. */
static bool mon_possible(int src)
{
    return src == SRC_JACK || (src == SRC_USB && uac_present());
}

/* ---- 0036: the gear; 0051: the settings screen behind it ---- */

/* u-lothesome-0013: the language, the one setting kept across a power-off,
 * in the NVS namespace a launcher gives the analyzer (Avoidant's: the
 * file's name to its first '_', "lothesome"; standalone.c names the
 * same). Nothing else is kept: the view, the weighting and MON are the
 * session's, as before. */
#define LANG_NS     "lothesome"
#define LANG_KEY    "lang"

static void lang_set(i18n_lang_t l)
{
    i18n_set_lang(l);
    const esp_err_t e = nvsh_set_u8(LANG_NS, LANG_KEY, (uint8_t)i18n_lang());
    ESP_LOGI(TAG, "language: %d%s", (int)i18n_lang(), e == ESP_OK ? "" : " (not kept)");
}

static void lang_init(void)
{
    i18n_init();
    uint8_t v = 0;
    if (nvsh_get_u8(LANG_NS, LANG_KEY, &v) == ESP_OK) i18n_set_lang((i18n_lang_t)v);
}

static bool s_set;              /* 0051: the settings screen is up */
static int  s_set_scroll;       /* how far its scrolled part has moved up, px */

#define LIC_LINE            (ARK12_H * LABEL_SCALE + 10)   /* 34 px */
#define BTN_SCALE           (3)     /* 0051: a button's label, 36 px, as TITLE_SCALE */

/* 0050: entry i's column c -- module, checkout, licence. The rows are a
 * struct now (feckless_libversions' libv_t), not three strings. */
static const char *lic_cell(int i, int c)
{
    const libv_t *e = &k_libversions[i];
    return c == 0 ? e->module : c == 1 ? e->checkout : e->licence;
}

/* A box with a COL_BASE edge, lit or not, its text centred: the look the
 * view buttons had (0015), at BTN_SCALE (0051). */
static void draw_btn(int x, int y, int w, int h, const char *t, bool lit, uint16_t ink)
{
    const int label_h = ARK12_H * BTN_SCALE, tw = land_text_w(t, BTN_SCALE);
    land_fill(x - 2, y - 2, w + 4, h + 4, COL_BASE);
    land_fill(x, y, w, h, lit ? COL_LABEL : COL_BLACK);
    land_text(x + (w - tw) / 2, y + (h - label_h) / 2, t, BTN_SCALE, lit ? COL_BLACK : ink);
}

/* A gear in MENU_GEAR_W: eight teeth round a ring, by distance and
 * angle from the middle. Drawn once a repaint, so a fill a pixel is fine. */
static void draw_gear(bool open)
{
    const int x0 = MENU_GEAR_X(LAND_W), y0 = MENU_GEAR_Y, n = MENU_GEAR_W;
    const float c = (float)(n - 1) / 2.0f;
    land_fill(x0, y0, n, n, open ? COL_LABEL : COL_BLACK);
    const uint16_t ink = open ? COL_BLACK : COL_LABEL;
    for (int j = 0; j < n; j++)
        for (int i = 0; i < n; i++) {
            const float dx = (float)i - c, dy = (float)j - c;
            const float r = sqrtf(dx * dx + dy * dy);
            /* src: proportions picked by eye on test/render's picture:
             * hole 0.17, ring to 0.32, teeth to 0.47 of the box. */
            const bool ring  = r >= 0.17f * n && r <= 0.32f * n;
            const bool tooth = r > 0.32f * n && r <= 0.47f * n && cosf(8.0f * atan2f(dy, dx)) > 0.25f;
            if (ring || tooth) land_fill(x0 + i, y0 + j, 1, 1, ink);
        }
}

/* What is on, said where the buttons were: MON (lit when it plays, dim
 * when this source cannot be monitored) and, in 1/3 OCT, the weighting.
 * 0051: left of draw_fps(), which is left of the gear. */
#define FPS_X               (MENU_GEAR_X(LAND_W) - 14 - 170)
static void draw_tags(void)
{
    const int x1 = FPS_X - 14, x0 = x1 - 260;
    land_fill(x0, TAG_Y, x1 - x0, ARK12_H * LABEL_SCALE, COL_BLACK);
    int x = x1;
    if (s_mode == MODE_OCT) {
        const char *t = s_oct_slow ? _("SLOW") : _("FAST");
        x -= land_text_w(t, LABEL_SCALE);
        land_text(x, TAG_Y, t, LABEL_SCALE, COL_LABEL);
        x -= 24;
    }
    if (s_mon_want) {
        x -= land_text_w(same("MON"), LABEL_SCALE);
        land_text(x, TAG_Y, same("MON"), LABEL_SCALE, mon_possible(s_source) ? COL_WHITE : COL_BASE);
    }
}

static void draw_top_right(void)
{
    draw_gear(false);
    draw_tags();
}

/*
 * 0051: the settings, the whole screen. Under a header -- BACK, the
 * title, the gear lit -- the scrolled part: the view, the 1/3-octave
 * weighting and MON, each a label over a row of buttons (menu.h has
 * where), then the libraries this firmware is built from, as
 * libversions.h has them -- module, checkout, licence -- in three columns
 * as wide as their longest entry. The scrolled part is drawn first and
 * the header over what runs under it; the panel clips the rest.
 */
static void draw_settings(void)
{
    static const char *const names[MODE_COUNT] = { N_("BARS"), "1/3 OCT", N_("FALL") };   /* 0016; u-lothesome-0013: _() where drawn */
    s_set_scroll = set_clamp_scroll(s_set_scroll, LIBVERSIONS_COUNT, LIC_LINE, LAND_H);
    const int oy = SET_HEAD_H - s_set_scroll;          /* the scrolled part's top */
    const int lab = (SET_LABEL_H - ARK12_H * LABEL_SCALE) / 2;
    land_fill(0, 0, LAND_W, LAND_H, COL_BLACK);

    land_text(SET_LEFT, oy + lab, _("View"), LABEL_SCALE, COL_LABEL);
    for (int i = 0; i < MODE_COUNT; i++)
        draw_btn(set_btn_x(i), oy + set_btn_y(0), SET_BTN_W, SET_BTN_H, _(names[i]),
                 (int)s_mode == i, COL_LABEL);

    /* The weighting is the 1/3-octave view's; dim in the others, and
     * still changed by a press, for when that view is chosen. */
    const uint16_t wink = s_mode == MODE_OCT ? COL_LABEL : COL_BASE;
    land_text(SET_LEFT, oy + SET_SECTION_H + lab,
              s_mode == MODE_OCT ? _("1/3-octave weighting") : _("1/3-octave weighting, in 1/3 OCT"),
              LABEL_SCALE, COL_LABEL);
    draw_btn(set_btn_x(0), oy + set_btn_y(1), SET_BTN_W, SET_BTN_H, _("FAST"),
             !s_oct_slow && s_mode == MODE_OCT, wink);
    draw_btn(set_btn_x(1), oy + set_btn_y(1), SET_BTN_W, SET_BTN_H, _("SLOW"),
             s_oct_slow && s_mode == MODE_OCT, wink);

    const bool can = mon_possible(s_source);
    land_text(SET_LEFT, oy + 2 * SET_SECTION_H + lab, _("Monitor: a headset hears its own microphone"),
              LABEL_SCALE, COL_LABEL);
    draw_btn(set_btn_x(0), oy + set_btn_y(2), 2 * SET_BTN_W + SET_BTN_GAP, SET_BTN_H,
             !can ? (s_mon_want ? _("MON on - no headset") : _("MON - no headset"))
                  : (s_mon_want ? _("MON on") : _("MON off")),
             s_mon_want && can, can ? COL_LABEL : COL_BASE);

    /* u-lothesome-0013: the language, each in its own name, the one in use
     * lit; menu.h has where */
    land_text(SET_LEFT, oy + SET_LANG_Y + lab, _("Language"), LABEL_SCALE, COL_LABEL);
    for (int i = 0; i < SET_LANGS; i++)
        draw_btn(set_lang_btn_x(i), oy + set_lang_btn_y(i), SET_BTN_W, SET_BTN_H,
                 i18n_lang_name((i18n_lang_t)i), (int)i18n_lang() == i, COL_LABEL);

    /* the libraries */
    static int cw[3];
    if (!cw[0]) {
        for (int i = 0; i < LIBVERSIONS_COUNT; i++)
            for (int c = 0; c < 3; c++) {
                const int w = land_text_w(lic_cell(i, c), LABEL_SCALE);
                if (w > cw[c]) cw[c] = w;
            }
    }
    const int gap = 40, x0 = SET_LEFT, x1 = x0 + cw[0] + gap, x2 = x1 + cw[1] + gap;
    int y = oy + set_libs_y();
    hline(0, y, LAND_W - SET_SCROLL_W, COL_BASE);
    land_text(SET_LEFT, y + 20, _("Libraries"), LABEL_SCALE, COL_LABEL);
    land_text(SET_LEFT + land_text_w(_("Libraries"), LABEL_SCALE) + 30, y + 20,
              "github.com/Sudrien/lothesome-audio-analyzer-for-m5tab5", LABEL_SCALE, COL_BASE);
    y += SET_LIBS_HEAD_H;
    for (int i = 0; i < LIBVERSIONS_COUNT && y < LAND_H; i++, y += LIC_LINE) {
        if (y + LIC_LINE <= SET_HEAD_H) continue;
        land_text(x0, y, lic_cell(i, 0), LABEL_SCALE, COL_WHITE);
        land_text(x1, y, lic_cell(i, 1), LABEL_SCALE, COL_LABEL);
        land_text(x2, y, lic_cell(i, 2), LABEL_SCALE, COL_LABEL);
    }

    /* where the screen is in it, at the right edge */
    const int view = LAND_H - SET_HEAD_H, total = set_content_h(LIBVERSIONS_COUNT, LIC_LINE);
    if (total > view) {
        const int bar = view * view / total;
        const int by = SET_HEAD_H + (view - bar) * s_set_scroll /
                       set_max_scroll(LIBVERSIONS_COUNT, LIC_LINE, LAND_H);
        land_fill(LAND_W - SET_SCROLL_W, SET_HEAD_H, SET_SCROLL_W, view, COL_GRID);
        land_fill(LAND_W - SET_SCROLL_W, by, SET_SCROLL_W, bar, COL_LABEL);
    }

    /* the header, over what scrolled under it */
    land_fill(0, 0, LAND_W, SET_HEAD_H, COL_BLACK);
    hline(0, SET_HEAD_H - 1, LAND_W, COL_GRID);
    draw_btn(SET_BACK_X, SET_BACK_Y, SET_BACK_W, SET_BACK_H, _("BACK"), false, COL_LABEL);
    land_text(SET_BACK_X + SET_BACK_W + 40, (SET_HEAD_H - ARK12_H * TITLE_SCALE) / 2, _("Settings"),
              TITLE_SCALE, COL_WHITE);
    /* 0052: the way back, where a launcher is above */
    if (feckless_launcher_present())
        draw_btn(SET_EXIT_X, SET_BACK_Y, SET_EXIT_W, SET_BACK_H, _("TO LAUNCHER"), false, COL_LABEL);
    draw_gear(true);
    gfx_blit(0, gfx_h());
}


/* Switch the ES7210's capture between the array and the jack. On a
 * failure, back to the array: a capture that is running beats one that
 * is not. 0008: also the way back from USB, when nothing is capturing
 * on the ES7210 and the end is a no-op. */
static source_t switch_source(source_t from, source_t to)
{
    audio_out_capture_end();
    const audio_capture_src_t want = (to == SRC_JACK) ? AUDIO_CAPTURE_HEADSET
                                                      : AUDIO_CAPTURE_BUILTIN;
    esp_err_t err = audio_out_capture_begin(want);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "source: %s", k_source_name[to]);
        return to;
    }
    ESP_LOGW(TAG, "source %s refused (%s); built-in mics", k_source_name[to],
             esp_err_to_name(err));
    if (audio_out_capture_begin(AUDIO_CAPTURE_BUILTIN) != ESP_OK)
        ESP_LOGE(TAG, "built-in mics refused too; nothing to show");
    (void)from;
    return SRC_BUILTIN;
}

/* 0013, 0032: one chunk of mono to the main ring and, halved, the stages. */
/* 0032: the stages' rings and filter, once; every stage from nothing. */
static void stages_reset(void)
{
    for (int k = 1; k < SPECTRUM_STAGES; k++) {
        memset(&s_hb[k], 0, sizeof(s_hb[k]));
        if (s_stage_ring[k]) memset(s_stage_ring[k], 0, sizeof(monoring_t));
        memset(s_stage_mag[k - 1], 0, sizeof(s_stage_mag[k - 1]));
    }
}

static esp_err_t stages_init(void)
{
    spectrum_hb_filter(s_hb_taps);
    s_stage_ring[0] = &s_ring;
    s_mags[0] = s_mag;
    for (int k = 1; k < SPECTRUM_STAGES; k++) {
        s_stage_ring[k] = heap_caps_malloc(sizeof(monoring_t), MALLOC_CAP_SPIRAM);
        if (!s_stage_ring[k]) return ESP_ERR_NO_MEM;
        s_mags[k] = s_stage_mag[k - 1];
    }
    stages_reset();
    return ESP_OK;
}

static void feed(const float *mono, size_t n)
{
    monoring_write(&s_ring, mono, n);
    /* 0032: halved four times, each into its stage's ring. */
    const float *src = mono;
    int m = (int)n;
    for (int k = 1; k < SPECTRUM_STAGES && m > 0; k++) {
        float *dst = s_hb_buf[k & 1];
        m = spectrum_hb(&s_hb[k], s_hb_taps, src, m, dst);
        if (m) monoring_write(s_stage_ring[k], dst, (size_t)m);
        src = dst;
    }

    if (s_meter_reset_req) {                    /* 0014 */
        spectrum_meter_reset(&s_meter);
        s_meter_reset_req = false;
    }
    spectrum_meter_push(&s_meter, mono, (int)n);
    s_pub_laeq   = spectrum_laeq(&s_meter);
    s_pub_lafmax = spectrum_lafmax(&s_meter);
    s_pub_lcpeak = spectrum_lcpeak(&s_meter);
    s_pub_secs   = (float)((double)s_meter.n / s_meter.rate);
    s_pub_clip   = s_meter.clipped;
}

/*
 * 0030: one chunk of the source, mono at 24-bit scale, to the headset's
 * own headphones if MON is on. Never blocks: either output drops a block
 * it has no room for rather than hold the capture up.
 *
 * 0034: a USB source is passed through instead -- `frames`, the
 * microphone's own channels at its own width as uac_mic_read() gave
 * them, rather than `mono`, which is the analysis's fold of them. A
 * stereo microphone is heard in stereo and a 24-bit one at 16 bits (the
 * width uac_write() takes) rounded, not by way of the float mono path.
 * NULL for the ES7210 sources, which are monitored as before.
 */
static void monitor(int src, const float *mono, const int32_t *frames, size_t n)
{
    const bool want = s_mon_want && mon_possible(src);
    if (!want || src != SRC_USB) {
        if (s_mon_usb_on) { uac_stream_stop(); s_mon_usb_on = false; }
    }
    if (!want || !n) return;
    if (src == SRC_USB && frames) {
        spectrum_passthrough(frames, n, s_usb_channels == 2 ? 2 : 1, s_usb_bits, s_mon_buf);
    } else {
        for (size_t i = 0; i < n; i++) {
            float v = mono[i] / 256.0f;
            if (v > 32767.0f) v = 32767.0f;
            if (v < -32768.0f) v = -32768.0f;
            s_mon_buf[2 * i] = s_mon_buf[2 * i + 1] = (int16_t)v;
        }
    }
    if (src == SRC_JACK) {
        audio_out_monitor_write(s_mon_buf, n);
        return;
    }
    if (!s_mon_usb_on) {
        if (uac_generation() == s_mon_usb_refused) return;
        const esp_err_t err = uac_stream_start(s_rate, 2);
        if (err != ESP_OK) {
            s_mon_usb_refused = uac_generation();
            ESP_LOGW(TAG, "monitor: USB output refused %u Hz stereo (%s)",
                     (unsigned)s_rate, esp_err_to_name(err));
            return;
        }
        s_mon_usb_on = true;
        ESP_LOGI(TAG, "monitor: USB output at %u Hz", (unsigned)s_rate);
    }
    if (uac_write(s_mon_buf, n * 2 * sizeof(int16_t), 0) == ESP_ERR_INVALID_STATE)
        s_mon_usb_on = false;               /* unplugged: the next chunk starts it again */
}

/* 0003: reads the microphones for as long as the program runs. */
static void capture_task(void *arg)
{
    (void)arg;
    source_t cur = SRC_BUILTIN;         /* app_main() began the array */
    int64_t next_poll = 0;
    for (;;) {
        const int64_t now = esp_timer_get_time();
        if (now >= next_poll) {
            next_poll = now + SOURCE_POLL_US;
            const source_t es7210 = audio_out_headphones() ? SRC_JACK : SRC_BUILTIN;
            source_t next = cur;

            if (cur == SRC_USB) {
                if (uac_mic_gone()) {
                    uac_mic_close();
                    ESP_LOGI(TAG, "USB microphone unplugged");
                    s_rate = SPECTRUM_SAMPLE_RATE;
                    next = switch_source(cur, es7210);
                }
            } else if (uac_mic_announced() && uac_generation() != s_usb_refused_gen) {
                uint32_t rate = 0;
                uint8_t ch = 0, bits = 16;
                /* 0028: up to 24 bits; a 16-bit microphone opens as before. */
                const esp_err_t err = uac_mic_open_bits(&rate, &ch, 24, &bits);
                if (err == ESP_OK) {
                    audio_out_capture_end();        /* the ES7210 is not wanted */
                    s_usb_channels = ch;
                    s_usb_bits = bits;
                    /* 0010: product strings arrive space-padded ("C-Media
                     * USB Headphone Set  "), which the label does not want. */
                    char product[40];
                    snprintf(product, sizeof(product), "%s", uac_mic_product());
                    for (size_t len = strlen(product); len && product[len - 1] == ' '; )
                        product[--len] = '\0';
                    /* 0028: the width on screen when it is 24, so a device
                     * offering both can be told apart at a glance. */
                    /* 0033: the dynamic range the format allows, 6.02 dB a
                     * bit plus 1.76 -- 98 dB at 16 bits, 146 at 24. The
                     * format's ceiling, not the microphone's own range,
                     * which USB does not say. */
                    const unsigned dr = (unsigned)(6.02f * (float)bits + 1.76f + 0.5f);
                    snprintf(s_usb_label, sizeof(s_usb_label), "USB %.40s", product);
                    if (rate == SPECTRUM_SAMPLE_RATE)
                        snprintf(s_usb_suffix, sizeof(s_usb_suffix), ", %u dB", dr);
                    else
                        snprintf(s_usb_suffix, sizeof(s_usb_suffix), ", %u kHz, %u dB",
                                 (unsigned)(rate / 1000), dr);
                    s_rate = rate;
                    next = SRC_USB;
                    ESP_LOGI(TAG, "source: USB microphone \"%s\", %u Hz, %u ch, %u-bit",
                             product, (unsigned)rate, (unsigned)ch, (unsigned)bits);
                } else {
                    s_usb_refused_gen = uac_generation();
                    ESP_LOGW(TAG, "USB microphone refused: %s", esp_err_to_name(err));
                }
            } else if (es7210 != cur) {
                next = switch_source(cur, es7210);
            }

            if (next != cur) {
                cur = next;
                /* 0014: a new source is a new gain and maybe a new
                 * rate; a reading that spanned two would mean neither. */
                spectrum_meter_init(&s_meter, (double)s_rate);
                s_source = cur;
            }
        }

        if (cur == SRC_USB) {
            const size_t n = uac_mic_read(s_frames, CAPTURE_CHUNK, 100);
            const int ch = s_usb_channels == 2 ? 2 : 1;
            for (size_t i = 0; i < n; i++) {
                /* One or two channels, to mono at 24-bit scale: 16-bit
                 * values up by 256, 24-bit ones as they are (0028). */
                const float v = ch == 2 ? ((float)s_frames[2 * i] + (float)s_frames[2 * i + 1]) * 0.5f
                                        : (float)s_frames[i];
                s_chunk[i] = s_usb_bits == 24 ? v : v * 256.0f;
            }
            if (n) { feed(s_chunk, n); monitor(cur, s_chunk, s_frames, n); }   /* 0030, 0034 */
            else   vTaskDelay(pdMS_TO_TICKS(2));
            continue;
        }

        const size_t n = audio_out_capture_read(s_frames, CAPTURE_CHUNK, 100);
        for (size_t i = 0; i < n; i++) {
            if (cur == SRC_JACK) {
                /* One frame, one int32, holding a 16-bit value: scaled up
                 * to the 24-bit full scale spectrum.h measures against. */
                s_chunk[i] = (float)s_frames[i] * 256.0f;
            } else {
                /* MIC1 left, MIC2 right; the sketch asked M5Unified for mono. */
                s_chunk[i] = ((float)s_frames[2 * i] + (float)s_frames[2 * i + 1]) * 0.5f;
            }
        }
        if (n) { feed(s_chunk, n); monitor(cur, s_chunk, NULL, n); }       /* 0030 */
        else   vTaskDelay(pdMS_TO_TICKS(2));
    }
}

/* Fill s_fft with the newest window of mono samples, once at least
 * FRAME_HOP have arrived since the last one. Returns false if none have
 * for a while, which is a capture that stopped delivering. */
static bool capture(void)
{
    static uint32_t s_last;
    uint32_t end = monoring_count(&s_ring);
    for (int waited = 0; end < SPECTRUM_FFT_SIZE || end - s_last < FRAME_HOP; waited++) {
        if (waited > 100) return false;     /* ~100 ms with nothing new */
        vTaskDelay(pdMS_TO_TICKS(1));
        end = monoring_count(&s_ring);
    }
    s_last = end;
    monoring_newest(&s_ring, end, s_mono, SPECTRUM_FFT_SIZE);
    for (int i = 0; i < SPECTRUM_FFT_SIZE; i++) {
        s_fft[2 * i]     = s_mono[i] * s_window[i];
        s_fft[2 * i + 1] = 0.0f;
    }
    return true;
}

/* 0032: one FFT of s_fft's windowed samples into mag. */
static void fft_into(float *mag)
{
    dsps_fft2r_fc32(s_fft, SPECTRUM_FFT_SIZE);
    dsps_bit_rev_fc32(s_fft, SPECTRUM_FFT_SIZE);
    for (int i = 0; i < SPECTRUM_FFT_SIZE / 2; i++) {
        const float re = s_fft[2 * i], im = s_fft[2 * i + 1];
        mag[i] = sqrtf(re * re + im * im);
    }
}

static void fft(void)
{
    fft_into(s_mag);                        /* stage 0, windowed by capture() */
    /* 0032: the slower stages, each its newest window. Until a whole one
     * has arrived -- 341 ms for stage 4 -- its bars stay at the floor. */
    for (int k = 1; k < SPECTRUM_STAGES; k++) {
        const uint32_t end = monoring_count(s_stage_ring[k]);
        if (end < SPECTRUM_FFT_SIZE) {
            memset(s_mags[k], 0, (SPECTRUM_FFT_SIZE / 2) * sizeof(float));
            continue;
        }
        monoring_newest(s_stage_ring[k], end, s_mono, SPECTRUM_FFT_SIZE);
        for (int i = 0; i < SPECTRUM_FFT_SIZE; i++) {
            s_fft[2 * i]     = s_mono[i] * s_window[i];
            s_fft[2 * i + 1] = 0.0f;
        }
        fft_into(s_mags[k]);
    }
}

/* One frame of bars. Returns the dirty landscape COLUMN range through
 * *x0, *x1 (x1 exclusive; x0 == x1 when nothing changed) -- 0006: the
 * columns, because columns are what map to contiguous panel rows. */
/* 0016: bar b at s_level[b] and s_peak[b], `w` px wide from xs: only
 * the rows that changed, widening [*dl, *dr) by what it touched. Was
 * the body of render()'s loop. */
static void paint_bar(int b, int xs, int w, bool partial, int *dl, int *dr)
{
    {
        const int new_h     = (int)(s_level[b] * (float)s_graph_h);
        const int bar_top_y = s_bottom - new_h;
        int peak_y = s_bottom - (int)(s_peak[b] * (float)s_graph_h);
        if (peak_y < s_top)        peak_y = s_top;
        if (peak_y > s_bottom - 1) peak_y = s_bottom - 1;

        const int old_top_y  = s_bottom - s_prev_h[b];
        const int old_peak_y = s_prev_peak_y[b];

        /* Only rows between the old state and the new can have changed. */
        int y_top = bar_top_y < old_top_y ? bar_top_y : old_top_y;
        if (peak_y < y_top)     y_top = peak_y;
        if (old_peak_y < y_top) y_top = old_peak_y;
        int y_bot = bar_top_y > old_top_y ? bar_top_y : old_top_y;
        if (peak_y > y_bot)     y_bot = peak_y;
        if (old_peak_y > y_bot) y_bot = old_peak_y;

        if (y_top <= y_bot) {
            repaint_rows(xs, w, y_top, y_bot, bar_top_y, peak_y, partial);
            if (xs < *dl)     *dl = xs;
            if (xs + w > *dr) *dr = xs + w;
        }
        s_prev_h[b]      = new_h;
        s_prev_peak_y[b] = peak_y;
    }
}

/* 0016: the 1/3-octave bands: power, Fast or Slow, and a peak that
 * holds and sinks as the bars' does. No attack/release -- the time
 * weighting is the standard's, not a look. */
static void render_oct(float dt, int *dl, int *dr)
{
    const double tau = s_oct_slow ? SPECTRUM_SLOW_TAU : SPECTRUM_FAST_TAU;
    for (int b = 0; b < SPECTRUM_OCT_BANDS; b++) {
        if (s_oct_deaf[b]) continue;
        const float ms = spectrum_oct_ms(&s_oct[b], s_mags[s_oct[b].stage]);   /* 0032 */
        spectrum_oct_weight(&s_oct_e[b], ms, dt, tau);
        s_level[b] = spectrum_oct_frac(s_oct_e[b]);
        s_peak[b]  = fmaxf(s_level[b], s_peak[b] - SPECTRUM_PEAK_FALL_PER_SEC * dt);
        paint_bar(b, s_left + b * s_oct_slot + OCT_GAP / 2, s_oct_slot - OCT_GAP,
                  s_oct[b].partial, dl, dr);
    }
}

static void render(float dt, int *x0, int *x1)
{
    int dirty_l = s_w, dirty_r = 0;

    if (s_mode == MODE_OCT) {
        render_oct(dt, &dirty_l, &dirty_r);
    } else {
        for (int b = s_first_col; b < s_graph_w; b++) {
            const float mag = spectrum_band_mag(&s_band[b], s_mags[s_band[b].stage]);   /* 0032 */
            const float target = spectrum_frac(spectrum_dbfs(mag));
            s_wf_frac[b] = target;              /* 0015: the waterfall takes it raw */
            spectrum_ballistics(target, dt, &s_level[b], &s_peak[b]);
            paint_bar(b, s_left + b, 1, false, &dirty_l, &dirty_r);   /* 0012: a column, no gap */
        }
    }

    *x0 = dirty_l;
    *x1 = dirty_r > dirty_l ? dirty_r : dirty_l;
}

/* 0015: move the waterfall down `n` rows and paint the newest at the
 * top, straight in the shadow's panel rows. Returns the dirty columns. */
static void waterfall_push(int n, int *x0, int *x1)
{
    if (n <= 0 || s_mode != MODE_WATERFALL) return;
    if (!s_wf_q) {                          /* 0026 */
        s_wf_q = heap_caps_malloc(sizeof(*s_wf_q) * WF_QUEUE, MALLOC_CAP_SPIRAM);
        if (!s_wf_q) { ESP_LOGE(TAG, "waterfall: no room for the row queue"); return; }
    }
    /* 0025: queue the owed rows, each with this frame's colours. */
    for (int i = 0; i < n && s_wf_qn < WF_QUEUE; i++, s_wf_qn++)
        for (int b = s_first_col; b < s_graph_w; b++)
            s_wf_q[s_wf_qn][b] = s_heat[(int)(s_wf_frac[b] * 255.0f + 0.5f)];
    if (s_wf_qn < WF_BATCH) return;

    /* Move the picture down by the whole batch, newest row at the top. */
    int k = s_wf_qn;
    if (k > s_wf_h) k = s_wf_h;
    int stride;
    uint16_t *fb = fb_and_stride(&stride);     /* u-lothesome-0003 */
    for (int b = s_first_col; b < s_graph_w; b++) {
        const int lx = s_left + b;
        uint16_t *row = fb + (size_t)landmap_py(lx, 0, LAND_W) * (size_t)stride +
                        landmap_px(lx, s_wf_top, LAND_W);
        if (k < s_wf_h) memmove(row + k, row, (size_t)(s_wf_h - k) * sizeof(uint16_t));
        for (int i = 0; i < k; i++) row[i] = s_wf_q[s_wf_qn - 1 - i][b];
    }
    s_wf_qn = 0;
    const int l = s_left + s_first_col, r = s_left + s_graph_w;
    if (*x1 <= *x0) { *x0 = l; *x1 = r; return; }
    if (l < *x0) *x0 = l;
    if (r > *x1) *x1 = r;
}

/* 0007: which source the bars are, between the title and the fps. */
static void draw_source(int src)
{
    const int x = 560, y = 14, h = ARK12_H * LABEL_SCALE, x_end = MENU_GEAR_X(LAND_W) - 14;   /* 0015, 0036 */
    land_fill(x, y, x_end - x, h, COL_BLACK);
    if (src != SRC_USB) {
        land_text(x, y, _(k_source_name[src]), LABEL_SCALE, COL_LABEL);
    } else {
        /* 0033: the suffix whole, the product name cut until it fits --
         * by width, not characters, so no name runs into the buttons. */
        char buf[sizeof(s_usb_label) + sizeof(s_usb_suffix)];
        size_t keep = strlen(s_usb_label);
        for (;;) {
            snprintf(buf, sizeof(buf), "%.*s%s", (int)keep, s_usb_label, s_usb_suffix);
            if (keep <= 4 || land_text_w(buf, LABEL_SCALE) <= x_end - x) break;
            keep--;
        }
        land_text(x, y, buf, LABEL_SCALE, COL_LABEL);
    }
    land_blit(x, x_end);
}

/*
 * 0013: the lowest frequency each source hears. The array microphones
 * stop telling frequencies apart at about 80 Hz (0004, observed on the
 * board); a headset's capsule is no better; a USB microphone may be a
 * measurement one, flat to 20 Hz. Below the floor the graph is greyed
 * and not drawn, so a deaf region is not mistaken for a quiet one.
 */
static const float k_source_floor_hz[SRC_COUNT] = {
    [SRC_BUILTIN] = 80.0f,
    [SRC_JACK]    = 80.0f,
    [SRC_USB]     = SPECTRUM_LOG_MIN_HZ,
};

/* 0008: the bars for a sample rate -- bands, the axis's top, a cleared
 * graph with its labels -- and every bar back at the floor, since the
 * graph under them has just been repainted. 0013: and for a source,
 * whose floor greys the left of the graph. */
static void layout_for(uint32_t rate, int src)
{
    set_geometry();                         /* 0015: by the mode */
    s_max_hz = (float)rate / 2.0f;
    s_first_col = spectrum_freq_x_at(k_source_floor_hz[src], s_graph_w, s_max_hz);
    for (int b = 0; b < s_graph_w; b++) {
        s_band[b] = spectrum_band_n(b, s_graph_w, (float)rate);
        s_level[b] = s_peak[b] = 0.0f;
        s_prev_h[b] = 0;
        s_prev_peak_y[b] = s_bottom;
    }
    /* 0016: the 1/3-octave bands, for this rate and this source. A band
     * whose centre the source cannot hear is greyed, like the columns.
     * 0018: whose TOP EDGE -- the 20 Hz band is centred on 19.95 Hz, so a
     * centre test greyed it for a source that hears 20 Hz. */
    s_oct_slot = s_graph_w / SPECTRUM_OCT_BANDS;
    for (int b = 0; b < SPECTRUM_OCT_BANDS; b++) {
        s_oct[b] = spectrum_oct_band(b, (float)rate);
        s_oct_e[b] = 0.0f;
        s_oct_deaf[b] = spectrum_oct_centre(b) * powf(10.0f, 0.05f) <= k_source_floor_hz[src];
    }
    draw_static();

    /* 0020 drew what a source cannot hear as an empty outline up to -80
     * dBFS. 0033: a red line at -90 instead, along the floor of the span
     * the source is deaf to -- nothing above it to read, and a colour
     * that says "not this" rather than a bar that says "quiet". A band
     * each in the 1/3-octave view; one line over the columns in the
     * others. The waterfall under them keeps its dark fill. */
    int deaf_w = 0;
    if (s_mode == MODE_OCT) {
        for (int b = 0; b < SPECTRUM_OCT_BANDS; b++)
            if (s_oct_deaf[b]) deaf_w = (b + 1) * s_oct_slot;
    } else {
        deaf_w = s_first_col;
    }
    if (deaf_w <= 0) return;
    land_fill(s_left, s_bottom - DEAF_LINE_H + 1, deaf_w, DEAF_LINE_H, COL_CLIP);
    if (s_mode == MODE_WATERFALL)           /* 0015 */
        land_fill(s_left, s_wf_top, deaf_w, s_wf_h, COL_DEAF);
    land_blit(s_left, s_left + deaf_w);
}

/* 0014: the meter's line, under the title. dB re a full-scale sine,
 * which is not dB SPL, and the label says which. */
static void draw_meters(void)
{
    const int x = 10, y = 48, h = ARK12_H * LABEL_SCALE;
    const float secs = s_pub_secs;
    const unsigned t = (unsigned)secs;
    char buf[96];
    snprintf(buf, sizeof(buf), "LAeq %6.1f   LAFmax %6.1f   LCpeak %6.1f   dB re FS sine   %u:%02u:%02u",
             (double)s_pub_laeq, (double)s_pub_lafmax, (double)s_pub_lcpeak,
             t / 3600, t / 60 % 60, t % 60);
    /* 0051: up to the gear, and CLIP under the line, left of the tags */
    const int x_end = MENU_GEAR_X(LAND_W) - 4, cx = FPS_X - 14 - 260 - 90;
    land_fill(x, y, x_end - x, h, COL_BLACK);
    land_text(x, y, buf, LABEL_SCALE, COL_LABEL);
    land_fill(cx, TAG_Y, 80, h, COL_BLACK);
    if (s_pub_clip) land_text(cx, TAG_Y, same("CLIP"), LABEL_SCALE, COL_CLIP);
    land_blit(x, x_end);
}

static void draw_fps(float fps)
{
    const int x = FPS_X, y = TAG_Y, h = ARK12_H * LABEL_SCALE;   /* 0015; 0051: left of the gear */
    char buf[16];
    snprintf(buf, sizeof(buf), "%5.1f fps", fps);
    land_fill(x, y, MENU_GEAR_X(LAND_W) - 14 - x, h, COL_BLACK);
    land_text(x, y, buf, LABEL_SCALE, COL_WHITE);
    land_blit(x, MENU_GEAR_X(LAND_W));
}

void app_main(void)
{
    feckless_abi_require();     /* 0039: ties the ELF to the launcher's ABI */
    feckless_abi_require_box(); /* u-lothesome-0001: and to a box */
    feckless_abi_require_nvs(); /* u-lothesome-0013: the language, kept */

    /*
     * 0005: the line to start copying from, as the player has it.
     * Everything above is the ROM, the bootloader and IDF's startup;
     * everything below is this program. The version is here because a
     * log that cannot be matched to a tree cannot be decoded against it.
     * ESP_LOGW so it survives a build with the info level turned down,
     * and first, so a failure in the very first init is still below it.
     */
    {
        const esp_app_desc_t *d = esp_app_get_description();
        ESP_LOGW(TAG, "=== Lothesome Audio Analyzer === %s, IDF %s, built %s %s",
                 d ? d->version : "?", d ? d->idf_ver : "?",
                 d ? d->date : "?", d ? d->time : "?");
    }

    lang_init();                /* u-lothesome-0013: before anything is drawn */

    /* The bus and the expanders first: LCD_RST and the codecs are on them. */
    ESP_ERROR_CHECK(tab5io_init());

    esp_lcd_panel_handle_t panel;
    ESP_ERROR_CHECK(lcd_init(&panel));
    ESP_ERROR_CHECK(gfx_init(panel, LCD_H_RES, LCD_V_RES));     /* GFX_ROT_0: see LAND_W */

    /* 0014: touch, for resetting the meter. Not fatal: without it the
     * meter resets on a source change only. */
    if (touch_init(tab5io_bus(), LCD_H_RES, LCD_V_RES) != ESP_OK)
        ESP_LOGW(TAG, "no touch; the meter resets only when the source changes");
    /* 0015: points in the landscape this file draws in. gfx stays at
     * GFX_ROT_0 and landmap.h is its 270, so touch is told 270. */
    touch_set_rotation(GFX_ROT_270);

    /* Capture borrows playback's clocks (audio_out.h), so playback comes
     * up too, at the capture rate, and plays nothing. */
    ESP_ERROR_CHECK(audio_out_init(tab5io_bus(), tab5io_exp1(), SPECTRUM_SAMPLE_RATE));
    ESP_ERROR_CHECK(audio_out_capture_begin(AUDIO_CAPTURE_BUILTIN));

    /*
     * 0008: the USB-A port, for a USB microphone. Not fatal: without it
     * the built-in mics and the jack still work. The UAC class driver is
     * registered before the port comes up, and usbhost_start() powers the
     * port on its own bus task. 0040: under a launcher the port is
     * already up; the class is installed late and the port's power
     * cycled, so a microphone already plugged in is seen.
     */
    if (usbhost_init(tab5io_exp2()) == ESP_OK && uac_init() == ESP_OK) {
        usbhost_start();
    } else {
        ESP_LOGW(TAG, "no USB host; USB microphones will not be seen");
    }

    ESP_ERROR_CHECK(stages_init());         /* 0013, 0032: before capture's first chunk */
    spectrum_meter_init(&s_meter, SPECTRUM_SAMPLE_RATE);   /* 0014: likewise */
    if (xTaskCreatePinnedToCore(capture_task, "capture", CAPTURE_STACK, NULL,
                                CAPTURE_PRIO, NULL, CAPTURE_CORE) != pdPASS) {
        ESP_LOGE(TAG, "no capture task");
        return;
    }

    ESP_ERROR_CHECK(dsps_fft2r_init_fc32(NULL, SPECTRUM_FFT_SIZE));
    for (int i = 0; i < SPECTRUM_FFT_SIZE; i++)
        s_window[i] = spectrum_hamming(i, SPECTRUM_FFT_SIZE);

    s_w = LAND_W;
    s_h = LAND_H;
    for (int i = 0; i < 256; i++) {         /* 0015 */
        int r, g, b;
        spectrum_heat_rgb((float)i / 255.0f, &r, &g, &b);
        s_heat[i] = RGB(r, g, b);
    }
    set_geometry();                         /* 0015: was the layout here */

    layout_for(SPECTRUM_SAMPLE_RATE, SRC_BUILTIN);     /* 0008, 0013 */
    ESP_ERROR_CHECK(lcd_backlight_set(ANALYZER_BACKLIGHT));
    ESP_LOGI(TAG, "%dx%d, graph %dx%d, a bar per column", s_w, s_h,
             s_graph_w, s_graph_h);

    int64_t last_us = esp_timer_get_time();
    int64_t report_us = last_us;
    int shown_source = -1;          /* 0007: drawn on the first frame */
    uint32_t shown_rate = SPECTRUM_SAMPLE_RATE;    /* 0008 */
    uint32_t frames = 0;
    int64_t t_capture = 0, t_fft = 0, t_draw = 0;
    int64_t t_bars = 0, t_fall = 0, t_blit = 0;    /* 0021: draw, in parts */
    int64_t meter_us = 0, touch_us = 0, press_us = -1;     /* 0014 */
    bool reset_done = false;
    bool press_on_mode = false;             /* 0015: a press that chose a mode resets nothing */
    /* 0051: a press on the settings: where it went down, the scroll then,
     * whether it has become a drag, and the gear's press still held. */
    bool set_press = false, set_dragged = false, set_held = false;
    int set_x0 = 0, set_y0 = 0, set_scroll0 = 0;

    for (;;) {
        const int64_t t0 = esp_timer_get_time();
        if (!capture()) {
            vTaskDelay(pdMS_TO_TICKS(2));
            continue;
        }
        const int64_t t1 = esp_timer_get_time();
        fft();
        const int64_t t2 = esp_timer_get_time();

        /* Frame delta for the ballistics, bounded against stalls. */
        const int64_t now = esp_timer_get_time();
        const float dt = spectrum_clampf((float)(now - last_us) * 1e-6f, 0.0005f, 0.25f);
        last_us = now;

        /* 0036: with the settings up (0051; the menu and the licences
         * page before) the graph is not drawn -- it would draw over them.
         * Capture, the FFT and the meter carry on; closing repaints the
         * graph from the floor, as a change of view does. */
        const bool overlay = s_set;
        int x0 = 0, x1 = 0;
        if (!overlay) render(dt, &x0, &x1);
        const int64_t tb = esp_timer_get_time();
        if (!overlay) waterfall_push(spectrum_wf_rows(&s_wf_acc, dt, WF_ROWS_PER_SEC), &x0, &x1);  /* 0015 */
        const int64_t tf = esp_timer_get_time();
        if (x1 > x0) land_blit(x0, x1);
        const int64_t tl = esp_timer_get_time();
        t_bars += tb - now;
        t_fall += tf - tb;
        t_blit += tl - tf;
        if (s_source != shown_source) {
            shown_source = s_source;
            /* 0008: a USB microphone's rate, published before its source.
             * 0013: every source change, since each has its own floor. */
            shown_rate = s_rate;
            layout_for(shown_rate, shown_source);
            draw_source(shown_source);
            if (s_set) draw_settings();         /* 0036: over the repaint */
        }
        const int64_t t3 = esp_timer_get_time();

        t_capture += t1 - t0;
        t_fft     += t2 - t1;
        t_draw    += t3 - t2;
        frames++;

        if (t3 - report_us >= 1000000) {
            const float fps = (float)frames * 1e6f / (float)(t3 - report_us);
            /* 0021: draw in parts -- the bars, the waterfall's scroll and
             * the blit -- to say which of them FALL's extra 17 ms is. */
            ESP_LOGI(TAG, "FPS: %.1f | capture %.1fms  fft %.1fms  draw %.1fms "
                     "(bars %.1f  fall %.1f  blit %.1f)",
                     fps, t_capture / 1000.0f / frames, t_fft / 1000.0f / frames,
                     t_draw / 1000.0f / frames, t_bars / 1000.0f / frames,
                     t_fall / 1000.0f / frames, t_blit / 1000.0f / frames);
            if (!s_set) draw_fps(fps);     /* 0036 */
            frames = 0;
            report_us = t3;
            t_capture = t_fft = t_draw = 0;
            t_bars = t_fall = t_blit = 0;
        }

        /* 0014: the meter's line, and a held press to reset it. */
        if (t3 - meter_us >= METER_DRAW_US && !s_set) {     /* 0036 */
            meter_us = t3;
            draw_meters();
        }
        if (touch_present() && t3 - touch_us >= TOUCH_POLL_US) {
            touch_us = t3;
            int tx, ty;
            const bool down = touch_get(&tx, &ty);
            if (s_set) {
                /* 0051: the settings. A finger that moves SET_SLOP or more
                 * up or down drags the scrolled part with it; one that
                 * lifts without moving is a tap where it went down. The
                 * press that opened them is let go first. */
                if (!down) {
                    if (set_press && !set_dragged) {
                        const set_hit_t hit = set_exit_hit(set_x0, set_y0) && feckless_launcher_present()
                                              ? SET_HIT_EXIT : set_at(set_x0, set_y0, s_set_scroll, s_w);
                        if (hit == SET_HIT_EXIT) {
                            /* 0052: back to the launcher. Nothing to save:
                             * the settings are the session's (the language,
                             * u-lothesome-0013, was kept when it was chosen). */
                            ESP_LOGI(TAG, "exit to the launcher");
                            feckless_launcher_exit();
                        } else if (hit == SET_HIT_CLOSE) {
                            s_set = false;
                            if (shown_source >= 0) {
                                layout_for(shown_rate, shown_source);   /* a view chosen here too */
                                draw_source(shown_source);
                            }
                            meter_us = 0;       /* the repaint wiped the meter line */
                            ESP_LOGI(TAG, "settings closed");
                        } else if (hit >= SET_HIT_BARS && hit <= SET_HIT_FALL) {
                            /* 0015, 0016: a view, drawn when the settings close */
                            const view_mode_t want = (view_mode_t)(hit - SET_HIT_BARS);
                            if (want != s_mode) {
                                s_mode = want;
                                ESP_LOGI(TAG, "mode: %s", want == MODE_WATERFALL ? "waterfall" :
                                                          want == MODE_OCT ? "1/3 octave" : "bars");
                            }
                            draw_settings();
                        } else if (hit == SET_HIT_FAST || hit == SET_HIT_SLOW) {
                            /* 0016: Fast <-> Slow. The averages carry on, so the
                             * bars glide to the new weighting rather than jump. */
                            s_oct_slow = hit == SET_HIT_SLOW;
                            ESP_LOGI(TAG, "1/3 octave: %s", s_oct_slow ? "slow" : "fast");   /* 0021 */
                            draw_settings();
                        } else if (hit >= SET_HIT_LANG && hit < SET_HIT_LANG + SET_LANGS) {
                            /* u-lothesome-0013: the language, at once, and kept */
                            lang_set((i18n_lang_t)(hit - SET_HIT_LANG));
                            draw_settings();
                        } else if (hit == SET_HIT_MON) {
                            s_mon_want = !s_mon_want;                   /* 0030 */
                            if (s_mon_want) audio_out_set_volume(MON_VOLUME);
                            ESP_LOGI(TAG, "monitor: %s%s", s_mon_want ? "on" : "off",
                                     s_mon_want && !mon_possible(s_source) ? " (not for this source)" : "");
                            draw_settings();
                        }
                    } else if (set_dragged) {
                        ESP_LOGI(TAG, "settings scrolled to %d of %d px", s_set_scroll,
                                 set_max_scroll(LIBVERSIONS_COUNT, LIC_LINE, LAND_H));
                    }
                    set_press = set_dragged = set_held = false;
                } else if (set_held) {
                    /* the press that opened the settings, not yet lifted */
                } else if (!set_press) {
                    set_press = true;
                    set_x0 = tx;
                    set_y0 = ty;
                    set_scroll0 = s_set_scroll;
                } else if (set_y0 >= SET_HEAD_H &&
                           (set_dragged || ty - set_y0 >= SET_SLOP || set_y0 - ty >= SET_SLOP)) {
                    set_dragged = true;
                    const int want = set_clamp_scroll(set_scroll0 - (ty - set_y0),
                                                      LIBVERSIONS_COUNT, LIC_LINE, LAND_H);
                    if (want != s_set_scroll) {
                        s_set_scroll = want;
                        draw_settings();
                    }
                }
                press_us = -1;
                reset_done = false;
                press_on_mode = false;
            } else if (!down) {
                press_us = -1;
                reset_done = false;
                press_on_mode = false;
            } else if (press_us < 0) {
                press_us = t3;
                /* 0036: the gear. 0051: it opens the settings, at their top. */
                if (menu_gear_hit(tx, ty, s_w)) {
                    press_on_mode = true;
                    s_set = true;
                    s_set_scroll = 0;
                    set_held = true;
                    set_press = set_dragged = false;
                    ESP_LOGI(TAG, "settings: %d libraries", LIBVERSIONS_COUNT);
                    draw_settings();
                }
            } else if (!press_on_mode && !reset_done && t3 - press_us >= RESET_HOLD_US) {
                s_meter_reset_req = true;
                reset_done = true;
                ESP_LOGI(TAG, "meter reset");
            }
        }

        if (FRAME_LIMIT_HZ > 0) {
            const int64_t target = 1000000 / (FRAME_LIMIT_HZ > 0 ? FRAME_LIMIT_HZ : 1);
            const int64_t spent = esp_timer_get_time() - now;
            if (spent < target) vTaskDelay(pdMS_TO_TICKS((target - spent) / 1000));
        }
    }
}
