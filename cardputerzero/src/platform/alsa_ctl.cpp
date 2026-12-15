/*
 * alsa_ctl.cpp -- see alsa_ctl.h.
 *
 * SPDX-License-Identifier: MIT
 */
#include "alsa_ctl.h"

#include "logger.h"

#include <dlfcn.h>

#include <cstdlib>
#include <cstring>
#include <mutex>

namespace platform {
namespace {

/* The few of libasound's control calls this needs, by their documented
 * signatures (alsa/control.h); its types are opaque, so void here. */
struct Asound {
    int (*ctl_open)(void** ctl, const char* name, int mode);
    int (*ctl_close)(void* ctl);
    size_t (*info_sizeof)();
    void (*info_set_interface)(void* info, int iface);
    void (*info_set_name)(void* info, const char* name);
    int (*elem_info)(void* ctl, void* info);
    unsigned (*info_get_items)(const void* info);
    void (*info_set_item)(void* info, unsigned item);
    const char* (*info_get_item_name)(const void* info);
    size_t (*value_sizeof)();
    void (*value_set_interface)(void* value, int iface);
    void (*value_set_name)(void* value, const char* name);
    int (*elem_read)(void* ctl, void* value);
    int (*elem_write)(void* ctl, void* value);
    unsigned (*value_get_enumerated)(const void* value, unsigned idx);
    void (*value_set_enumerated)(void* value, unsigned idx, unsigned val);
    bool ok = false;
};

constexpr int kIfaceMixer = 2;      /* SND_CTL_ELEM_IFACE_MIXER */

const Asound& asound() {
    static Asound a;
    static std::once_flag once;
    std::call_once(once, [] {
        void* h = dlopen("libasound.so.2", RTLD_NOW | RTLD_LOCAL);
        if (!h) {
            return;
        }
        bool all = true;
        const auto sym = [&](auto& fn, const char* name) {
            fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(dlsym(h, name));
            all = all && fn;
        };
        sym(a.ctl_open, "snd_ctl_open");
        sym(a.ctl_close, "snd_ctl_close");
        sym(a.info_sizeof, "snd_ctl_elem_info_sizeof");
        sym(a.info_set_interface, "snd_ctl_elem_info_set_interface");
        sym(a.info_set_name, "snd_ctl_elem_info_set_name");
        sym(a.elem_info, "snd_ctl_elem_info");
        sym(a.info_get_items, "snd_ctl_elem_info_get_items");
        sym(a.info_set_item, "snd_ctl_elem_info_set_item");
        sym(a.info_get_item_name, "snd_ctl_elem_info_get_item_name");
        sym(a.value_sizeof, "snd_ctl_elem_value_sizeof");
        sym(a.value_set_interface, "snd_ctl_elem_value_set_interface");
        sym(a.value_set_name, "snd_ctl_elem_value_set_name");
        sym(a.elem_read, "snd_ctl_elem_read");
        sym(a.elem_write, "snd_ctl_elem_write");
        sym(a.value_get_enumerated, "snd_ctl_elem_value_get_enumerated");
        sym(a.value_set_enumerated, "snd_ctl_elem_value_set_enumerated");
        a.ok = all;
    });
    return a;
}

/* An open control, its info and value buffers, closed on scope exit. */
struct Ctl {
    const Asound& a = asound();
    void* ctl = nullptr;
    void* info = nullptr;
    void* value = nullptr;

    Ctl(const std::string& card, const std::string& name) {
        if (!a.ok || a.ctl_open(&ctl, card.c_str(), 0) < 0) {
            ctl = nullptr;
            return;
        }
        info = std::calloc(1, a.info_sizeof());
        value = std::calloc(1, a.value_sizeof());
        a.info_set_interface(info, kIfaceMixer);
        a.info_set_name(info, name.c_str());
        a.value_set_interface(value, kIfaceMixer);
        a.value_set_name(value, name.c_str());
        if (a.elem_info(ctl, info) < 0) {
            a.ctl_close(ctl);
            ctl = nullptr;
        }
    }
    ~Ctl() {
        if (ctl) {
            a.ctl_close(ctl);
        }
        std::free(info);
        std::free(value);
    }
    std::string item_name(unsigned i) const {
        a.info_set_item(info, i);
        if (a.elem_info(ctl, info) < 0) {
            return "";
        }
        const char* n = a.info_get_item_name(info);
        return n ? n : "";
    }
};

} // namespace

AlsaEnum::AlsaEnum(std::string card, std::string name) : card_(std::move(card)), name_(std::move(name)) {}

std::string AlsaEnum::get() const {
    Ctl c(card_, name_);
    if (!c.ctl || c.a.elem_read(c.ctl, c.value) < 0) {
        return "";
    }
    return c.item_name(c.a.value_get_enumerated(c.value, 0));
}

bool AlsaEnum::set(const std::string& item) const {
    Ctl c(card_, name_);
    if (!c.ctl) {
        return false;
    }
    const unsigned items = c.a.info_get_items(c.info);
    for (unsigned i = 0; i < items; ++i) {
        if (c.item_name(i) == item) {
            c.a.value_set_enumerated(c.value, 0, i);
            if (c.a.elem_write(c.ctl, c.value) < 0) {
                LOG_WARN("alsa: {} '{}' = '{}' refused", card_, name_, item);
                return false;
            }
            return true;
        }
    }
    LOG_WARN("alsa: {} '{}' has no item '{}'", card_, name_, item);
    return false;
}

} // namespace platform
