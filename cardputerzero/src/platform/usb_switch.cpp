/*
 * usb_switch.cpp -- see usb_switch.h.
 *
 * SPDX-License-Identifier: MIT
 */
#include "usb_switch.h"

#include <dirent.h>

#include <fstream>

namespace platform {

UsbSwitch usb_switch_state(const std::string& root) {
    DIR* d = opendir(root.c_str());
    if (!d) {
        return UsbSwitch::Unknown;
    }
    UsbSwitch state = UsbSwitch::NotHost;
    while (const dirent* e = readdir(d)) {
        const std::string name = e->d_name;
        /* "1-1": a device on a root port. Not ".", "..", a root hub
         * ("usb1"), an interface ("1-1:1.0") or a port behind a hub
         * ("1-1.2"). */
        if (name.find('-') == std::string::npos || name.find(':') != std::string::npos ||
            name.find('.') != std::string::npos) {
            continue;
        }
        std::ifstream cls(root + "/" + name + "/bDeviceClass");
        std::string value;
        if (cls >> value && value == "09") {
            state = UsbSwitch::Host;
            break;
        }
    }
    closedir(d);
    return state;
}

} // namespace platform
