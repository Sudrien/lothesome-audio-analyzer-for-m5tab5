/*
 * tr.h -- the screen's translations: the Tab5's own (m5tab5/main/i18n.h
 * and i18n.c, its seven languages and its markers), with this app's
 * strings in i18n_tab.c beside this file, made by
 *
 *   m5tab5/tools/i18n.py --src cardputerzero/src --yml cardputerzero/i18n \
 *       --out cardputerzero/src/i18n/i18n_tab.c extract|compile|check
 *
 * Mark a string _("..."), a count _p("...", n), a static table entry
 * N_("...") and draw it through _(). Proper names and units --
 * Lothesome, ESC, LAeq, kHz, CLIP -- are left as they are.
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <string>

extern "C" {
#include "i18n.h"
}

namespace tr {

/* The language from the environment the app was started in: LANG, as
 * POSIX spells it (ja_JP.UTF-8, pt_BR, zh_CN.UTF-8@...), matched as the
 * Tab5's web pages match Accept-Language (i18n_from_accept_language).
 * C, POSIX, unset or a language there is no translation for: English. */
i18n_lang_t from_lang_env(const char* lang);

/* printf into a std::string, for a translated format. */
std::string format(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

} // namespace tr
