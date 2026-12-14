/*
 * tr.cpp -- see tr.h.
 *
 * SPDX-License-Identifier: MIT
 */
#include "tr.h"

#include <cstdarg>
#include <cstdio>
#include <vector>

namespace tr {

i18n_lang_t from_lang_env(const char* lang) {
    if (!lang || !*lang) return I18N_EN;
    // ll_CC.codeset@modifier -> ll-CC
    std::string tag;
    for (const char* p = lang; *p && *p != '.' && *p != '@'; ++p) tag += *p == '_' ? '-' : *p;
    if (tag == "C" || tag == "POSIX") return I18N_EN;
    return i18n_from_accept_language(tag.c_str());
}

std::string format(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    va_list ap2;
    va_copy(ap2, ap);
    const int n = std::vsnprintf(nullptr, 0, fmt, ap);
    va_end(ap);
    std::string out;
    if (n > 0) {
        std::vector<char> buf(static_cast<size_t>(n) + 1);
        std::vsnprintf(buf.data(), buf.size(), fmt, ap2);
        out.assign(buf.data(), static_cast<size_t>(n));
    }
    va_end(ap2);
    return out;
}

} // namespace tr
