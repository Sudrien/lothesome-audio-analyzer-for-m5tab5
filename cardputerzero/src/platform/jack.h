/*
 * jack.h -- is something in the 3.5 mm jack? (0060) So the codec's input
 * can be named for what it is: the headset's microphone, or the board's.
 *
 * docs.m5stack.com/en/CardputerZero: the jack's plug detection is HP_DET,
 * CM0 GPIO 17, and the system switches the output by it; the page does
 * not give its polarity, nor how the codec's input follows. So, in
 * order:
 *
 *   1. the kernel's jack switch, if a driver reports one: an input device
 *      with SW_MICROPHONE_INSERT (a headset, not headphones) or else
 *      SW_HEADPHONE_INSERT, read with EVIOCGSW;
 *   2. GPIO 17 itself, through the GPIO character device, its level for
 *      "in" from [audio] jack_level= (default high) -- not possible if a
 *      driver holds the line, as 1 would then be the way;
 *   3. neither: unknown, and the input is called built in.
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <string>

namespace platform {

enum class JackState { Unknown, Out, In };

class Jack {
public:
    /* `gpio` the line, `in_level` its level with a plug in (0 or 1). */
    Jack(int gpio, int in_level);
    ~Jack();

    Jack(const Jack&) = delete;
    Jack& operator=(const Jack&) = delete;

    JackState read();
    const std::string& how() const { return how_; }  /* for the log and the meter page */

private:
    bool open_switch();
    bool open_gpio();

    int gpio_;
    int in_level_;
    int event_fd_{-1};
    int event_bit_{-1};     /* SW_MICROPHONE_INSERT or SW_HEADPHONE_INSERT */
    int line_fd_{-1};
    std::string how_;
};

} // namespace platform
