/*
 * jack.cpp -- see jack.h.
 *
 * SPDX-License-Identifier: MIT
 */
#include "jack.h"

#include "logger.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <string>

#if defined(__linux__)
#include <dirent.h>
#include <fcntl.h>
#include <linux/gpio.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

namespace platform {

Jack::Jack(int gpio, int in_level) : gpio_(gpio), in_level_(in_level ? 1 : 0) {
    /* LOTHESOME_JACK=in|out (the simulator, and the check): no device. */
    if (const char* fake = std::getenv("LOTHESOME_JACK")) {
        how_ = std::string("LOTHESOME_JACK=") + fake;
        return;
    }
    if (open_switch() || open_gpio()) {
        LOG_INFO("jack: {}", how_);
    } else {
        how_ = "unknown";
        LOG_INFO("jack: no switch and GPIO {} not readable; the input is called built in", gpio_);
    }
}

Jack::~Jack() {
#if defined(__linux__)
    if (event_fd_ >= 0) {
        close(event_fd_);
    }
    if (line_fd_ >= 0) {
        close(line_fd_);
    }
#endif
}

#if defined(__linux__)
namespace {
bool test_bit(const unsigned long* bits, int bit) {
    return (bits[bit / (8 * sizeof(long))] >> (bit % (8 * sizeof(long)))) & 1UL;
}
} // namespace
#endif

/* 1: an input device that reports the jack. */
bool Jack::open_switch() {
#if defined(__linux__)
    DIR* d = opendir("/dev/input");
    if (!d) {
        return false;
    }
    while (const dirent* e = readdir(d)) {
        if (std::strncmp(e->d_name, "event", 5) != 0) {
            continue;
        }
        const std::string path = std::string("/dev/input/") + e->d_name;
        const int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) {
            continue;
        }
        unsigned long sw[(SW_MAX + 8 * sizeof(long)) / (8 * sizeof(long))] = {};
        if (ioctl(fd, EVIOCGBIT(EV_SW, sizeof(sw)), sw) >= 0) {
            for (const int bit : {SW_MICROPHONE_INSERT, SW_HEADPHONE_INSERT}) {
                if (test_bit(sw, bit)) {
                    char name[128] = "";
                    ioctl(fd, EVIOCGNAME(sizeof(name)), name);
                    event_fd_ = fd;
                    event_bit_ = bit;
                    how_ = std::string(bit == SW_MICROPHONE_INSERT ? "microphone" : "headphone") + " switch of \"" +
                           name + "\" (" + path + ")";
                    closedir(d);
                    return true;
                }
            }
        }
        close(fd);
    }
    closedir(d);
#endif
    return false;
}

/* 2: HP_DET itself, on the chip whose lines are the SoC's GPIOs. */
bool Jack::open_gpio() {
#if defined(__linux__) && defined(GPIO_V2_GET_LINE_IOCTL)
    for (int chip = 0; chip < 8; ++chip) {
        const std::string path = "/dev/gpiochip" + std::to_string(chip);
        const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
        if (fd < 0) {
            continue;
        }
        gpiochip_info info{};
        if (ioctl(fd, GPIO_GET_CHIPINFO_IOCTL, &info) < 0 || std::strstr(info.label, "bcm2835") == nullptr ||
            static_cast<int>(info.lines) <= gpio_) {
            close(fd);
            continue;
        }
        gpio_v2_line_request req{};
        req.offsets[0] = static_cast<__u32>(gpio_);
        req.num_lines = 1;
        req.config.flags = GPIO_V2_LINE_FLAG_INPUT;
        std::strncpy(req.consumer, "lothesome-jack", sizeof(req.consumer) - 1);
        const int got = ioctl(fd, GPIO_V2_GET_LINE_IOCTL, &req);
        const int err = errno;
        close(fd);
        if (got < 0) {
            LOG_INFO("jack: GPIO {} on {} ({}): {}", gpio_, path, info.label, std::strerror(err));
            return false;
        }
        line_fd_ = req.fd;
        how_ = "GPIO " + std::to_string(gpio_) + " on " + path + " (" + info.label + "), in when " +
               (in_level_ ? "high" : "low");
        return true;
    }
#endif
    return false;
}

JackState Jack::read() {
    if (const char* fake = std::getenv("LOTHESOME_JACK")) {
        return std::strcmp(fake, "in") == 0 ? JackState::In : JackState::Out;
    }
#if defined(__linux__)
    if (event_fd_ >= 0) {
        unsigned long sw[(SW_MAX + 8 * sizeof(long)) / (8 * sizeof(long))] = {};
        if (ioctl(event_fd_, EVIOCGSW(sizeof(sw)), sw) >= 0) {
            return test_bit(sw, event_bit_) ? JackState::In : JackState::Out;
        }
    }
#if defined(GPIO_V2_LINE_GET_VALUES_IOCTL)
    if (line_fd_ >= 0) {
        gpio_v2_line_values values{};
        values.mask = 1;
        if (ioctl(line_fd_, GPIO_V2_LINE_GET_VALUES_IOCTL, &values) >= 0) {
            return static_cast<int>(values.bits & 1) == in_level_ ? JackState::In : JackState::Out;
        }
    }
#endif
#endif
    return JackState::Unknown;
}

} // namespace platform
