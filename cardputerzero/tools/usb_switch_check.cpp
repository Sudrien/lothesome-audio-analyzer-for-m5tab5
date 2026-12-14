/*
 * usb_switch_check.cpp -- usb_switch_state() on made-up sysfs trees:
 * the CardputerZero at Host (the board's hub on a root port, a
 * microphone behind it), at Slave (no hub), a PC (a hub behind a root
 * port's device, which is not the board's), and no bus at all.
 *
 *   usb_switch_check <scratch dir>
 *
 * SPDX-License-Identifier: MIT
 */
#include "usb_switch.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;
using platform::UsbSwitch;

static void device(const fs::path& root, const std::string& name, const char* cls) {
    fs::create_directories(root / name);
    std::ofstream(root / name / "bDeviceClass") << cls << "\n";
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: usb_switch_check <scratch dir>\n");
        return 2;
    }
    const fs::path top = argv[1];
    fs::remove_all(top);

    /* Host: the root hub, the board's hub on its one port, a USB mic and
     * the Ethernet behind it, an interface or two. */
    const fs::path host = top / "host";
    device(host, "usb1", "09");
    device(host, "1-1", "09");
    device(host, "1-1.1", "00");
    device(host, "1-1.3", "ff");
    device(host, "1-1:1.0", "09");

    /* Slave: the root hub alone -- the board's hub is cut off. */
    const fs::path slave = top / "slave";
    device(slave, "usb1", "09");

    /* A device straight on the root port that is not a hub: not Host. */
    const fs::path other = top / "other";
    device(other, "usb1", "09");
    device(other, "1-1", "00");
    device(other, "1-1.2", "09");

    int failed = 0;
    const auto check = [&](const char* what, UsbSwitch got, UsbSwitch want) {
        const bool ok = got == want;
        failed += ok ? 0 : 1;
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    };
    check("host: the board's hub on a root port", platform::usb_switch_state(host.string()), UsbSwitch::Host);
    check("slave: the root hub alone", platform::usb_switch_state(slave.string()), UsbSwitch::NotHost);
    check("a hub only behind another device", platform::usb_switch_state(other.string()), UsbSwitch::NotHost);
    check("no bus at all: unknown", platform::usb_switch_state((top / "missing").string()), UsbSwitch::Unknown);
    std::printf("usb_switch_check: %d failed\n", failed);
    return failed ? 1 : 0;
}
