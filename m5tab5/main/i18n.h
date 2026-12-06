/*
 * i18n.h -- the screen's text in English, Mandarin (simplified),
 * Japanese, Spanish, Portuguese, French or Italian, chosen on the
 * settings page (u-lothesome-0013). Defeatist's i18n.h and its choice
 * of languages, by way of Errant Moving Map's and Jinxed Writer's; the
 * web half is kept for nothing yet:
 *
 *     land_text(..., _("View"), ...);
 *     static const char *const k[] = { N_("BARS"), N_("FALL") };
 *     ... _(k[i]) ...
 *
 * The English is the key. ./tools/i18n.py extract finds every marked
 * literal in main/ and lists it in i18n/<locale>.yml; compile turns those
 * into i18n_tab.c. The tool's docstring has the YAML format and the
 * rules.
 *
 * _() of anything the table does not hold -- an unmarked string, a USB
 * device's name, a translation still at ~ -- returns its argument
 * unchanged. So marking is incremental, and _() on a pointer is always
 * safe; it never returns NULL for a non-NULL argument.
 *
 * Only for text a person reads on the screen. Not for log lines, file
 * names, or anything parsed back -- those must stay byte-identical
 * whatever the language.
 *
 * A translated format string has had its printf conversions checked
 * against the English by the compile step, so passing the result to
 * snprintf is as safe as passing the key.
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Defeatist's order, so a language is the same number in both. */
typedef enum {
    I18N_EN = 0,        /* also the fallback: the keys are English */
    I18N_ZH_CN,
    I18N_JA,
    I18N_ES,
    I18N_PT,
    I18N_FR,
    I18N_IT,
    I18N_LANG_COUNT,
} i18n_lang_t;

/* Takes effect on the next draw; nothing caches a translated pointer
 * across frames. Out-of-range values select English. Safe from any
 * task: one aligned int, and a stale read draws one frame in the old
 * language. */
void i18n_set_lang(i18n_lang_t lang);
i18n_lang_t i18n_lang(void);

/* Endonym for the language row: "English", "简体中文", "日本語",
 * "Español", "Português", "Français", "Italiano". Deliberately not
 * translated -- a reader has to find their own. */
const char *i18n_lang_name(i18n_lang_t lang);

const char *i18n_get(const char *msgid);
const char *i18n_get_plural(const char *msgid, long n);

/* A lookup in a language other than the screen's, for a web page that
 * picks its own from the browser's Accept-Language (Defeatist's 6024). */
const char *i18n_get_in(i18n_lang_t lang, const char *msgid);
const char *i18n_get_plural_in(i18n_lang_t lang, const char *msgid, long n);
i18n_lang_t i18n_from_accept_language(const char *header);
const char *i18n_lang_code(i18n_lang_t lang);      /* "en", "zh-CN", ... */
#define _in(l, s)      i18n_get_in((l), (s))
#define _pin(l, s, n)  i18n_get_plural_in((l), (s), (long)(n))

#define _(s)      i18n_get(s)
#define N_(s)     (s)

/* Deliberately NOT translated -- the language row's own label, a unit, a
 * product or protocol name, a compass point. Expands to its argument and
 * does nothing else; what it adds is the decision, written where the
 * string is, so English that was chosen is not mistaken for English
 * nobody has converted yet. */
#define same(s)   (s)
#define _p(s, n)  i18n_get_plural((s), (long)(n))

/* The translations are not C strings. They are one block of text,
 * deflated into i18n_blob and inflated once into PSRAM with inflate_raw()
 * (main/inflate.c, Errant's), where they stay: a pointer _() returned is
 * good for good, whatever language is later chosen. Defeatist's 8030,
 * less the ROM's tinfl, which a box cannot reach.
 *
 * Called from app_main() before anything draws. A first lookup that
 * finds it not yet called does it itself, but a task that finds it
 * running in another gets the key (English) for that call -- no task
 * waits on another here. If the memory or the inflate fails the lookups
 * return their keys for good, and the log says so. True if the text is
 * there. */
bool i18n_init(void);

/* The generated tables, for i18n.c and the host test. */
#define I18N_NONE 0xFFFFu           /* an offset for "not translated" */
extern const unsigned i18n_count;
extern const char *const i18n_keys[];
extern const unsigned i18n_pcount;
extern const char *const i18n_pkeys[];
extern const uint16_t i18n_voff[];      /* [lang * i18n_count + key] */
extern const uint16_t i18n_pvoff[];     /* [(lang * i18n_pcount + key) * 2 + form] */
extern const uint32_t i18n_lbase[I18N_LANG_COUNT];
extern const unsigned i18n_text_len;
extern const unsigned char i18n_blob[];
extern const unsigned i18n_blob_len;

/* A value as the table holds it: NULL for "not translated", and for
 * every lookup when the text is not there. No fallback -- that is what
 * the lookups above add. */
const char *i18n_val(i18n_lang_t lang, unsigned key);
const char *i18n_pval(i18n_lang_t lang, unsigned key, unsigned form);
