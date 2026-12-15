/*
 * alsa_ctl.h -- one ALSA control, an enumerated one, read and set by its
 * item's name: the ES8389's "PGAL Select", which picks what its left ADC
 * hears (0061). libasound by dlopen, as miniaudio reaches it, so nothing
 * links against it and a PC without it just has no controls.
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <string>

namespace platform {

class AlsaEnum {
public:
    /* `card` as ALSA names it, "hw:1"; `name` the control's. */
    AlsaEnum(std::string card, std::string name);

    /* The item's name in use, "" if the control cannot be read. */
    std::string get() const;
    /* Set by the item's name; false if there is no such control or item. */
    bool set(const std::string& item) const;

    const std::string& card() const { return card_; }

private:
    std::string card_;
    std::string name_;
};

} // namespace platform
