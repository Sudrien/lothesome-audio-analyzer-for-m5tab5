/*
 * audio_capture.h -- where the analyzer's samples come from: a USB
 * microphone if one is plugged in, else the system's default capture
 * device (on the CardputerZero, the ES8389 and its MEMS microphone, or a
 * headset on the jack), or, in the simulator, a made-up signal.
 *
 * The Tab5's order -- USB, then what is built in -- as analyzer.c's
 * capture_task() keeps it, here by miniaudio (which reaches ALSA through
 * dlopen, so nothing in the BSP links against it). A worker looks every
 * two seconds, and at once when /dev/snd changes (0064): a USB
 * microphone that appears is taken, one that goes away gives way to the
 * next -- unless key 6 has chosen an input, which holds until that input
 * goes away (0060).
 *
 * Every chunk goes to ae_feed() as mono at 24-bit scale. A source change
 * stops the old device before ae_begin() and starts the new one after,
 * so the engine never has two writers.
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include "analyzer_engine.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace platform {

enum class SourceKind {
    None,       /* no capture device at all */
    Default,    /* the system's default capture device, where there is no ES8389 (a PC) */
    Builtin,    /* the ES8389's left ADC on LIN1, the board's MEMS microphone (0061) */
    Mic,        /* the ES8389's left ADC on LIN2, the jack's microphone (0061) */
    Usb,
    Bluetooth,  /* a headset's microphone, through BlueZ (0060) */
    Signal,     /* the simulator's LOTHESOME_SIGNAL */
};

struct SourceInfo {
    SourceKind kind = SourceKind::None;
    std::string name;           /* the device's, as ALSA describes it */
    uint32_t rate = 0;
    uint32_t channels = 0;      /* the device's own, before the mix to mono */
    std::string error;          /* why there is none, when there is none */
    int inputs = 0;             /* how many key 6 can choose between (0060) */
};

class AudioCapture {
public:
    /* `signal`: a test_signal.h spec, which replaces the devices; empty
     * for the devices. */
    AudioCapture(ae_t* engine, std::string signal);
    ~AudioCapture();

    AudioCapture(const AudioCapture&) = delete;
    AudioCapture& operator=(const AudioCapture&) = delete;

    SourceInfo info() const;

    /* Key 6 (0060): the next input -- the default, then each USB card --
     * from the one open, kept until it goes away. Nothing with one. */
    void next_input();

    /* Whether the jack has a plug in, from the controller's Jack: the
     * jack's microphone is an input only then (0061). */
    void set_jack(bool in);

    /* Samples delivered since the start: the controller's "no sound"
     * check, when it stops moving. */
    uint64_t frames() const { return frames_.load(std::memory_order_relaxed); }

    struct Impl;    /* miniaudio's, in the .cpp only */

private:
    void run();
    void run_signal();
    void watch_devices();       /* 0064: /dev/snd, for cards coming and going */

    ae_t* engine_;
    std::string signal_;
    std::unique_ptr<Impl> impl_;
    mutable std::mutex mutex_;
    SourceInfo info_;
    std::atomic<uint64_t> frames_{0};
    std::atomic<bool> stop_{false};
    std::atomic<bool> next_requested_{false};
    std::atomic<bool> jack_in_{false};
    std::atomic<bool> devices_changed_{false};
    std::mutex wake_mutex_;
    std::condition_variable wake_;
    std::thread worker_;
};

} // namespace platform
