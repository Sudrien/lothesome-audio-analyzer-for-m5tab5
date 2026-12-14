/*
 * usb_switch.h -- which way the CardputerZero's Host/Slave switch is set,
 * from what the kernel sees on its USB bus.
 *
 * In Host mode the CM0's USB port goes to the board's 4-port hub, which
 * feeds Ethernet, the USB-A port, the right USB-C port and the HAT pins;
 * in Slave mode the hub is cut off and the right USB-C port is the CM0's
 * own (docs.m5stack.com/en/CardputerZero). So the switch is at Host when a
 * hub sits on a root port: a device named "bus-port", with no dot (not
 * behind another hub) and no colon (not an interface), whose bDeviceClass
 * is 09. No such hub: Slave, and a USB microphone cannot be heard.
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <string>

namespace platform {

enum class UsbSwitch {
    Unknown,    /* no USB bus to look at: not said either way */
    Host,
    NotHost,
};

/* `root` is /sys/bus/usb/devices; a parameter so the simulator and the
 * check can hand it a made-up tree. */
UsbSwitch usb_switch_state(const std::string& root = "/sys/bus/usb/devices");

} // namespace platform
