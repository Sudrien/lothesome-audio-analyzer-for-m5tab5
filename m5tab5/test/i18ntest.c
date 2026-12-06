/*
 * i18ntest.c -- main/i18n.c over the committed main/i18n_tab.c (u-lothesome-0013):
 * the text inflates, every key is found, what is not a key comes back as
 * itself, the language clamps, and Accept-Language picks as Defeatist's
 * does. Whatever the table holds; nothing here names a translation.
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdio.h>
#include <string.h>

#include "i18n.h"

static int checks, failures;
#define CHECK(c, ...) do { checks++; if (!(c)) { failures++; \
    printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void)
{
    printf("the table\n");
    CHECK(i18n_init(), "the text inflates");
    CHECK(i18n_init(), "and a second call says so again");
    for (unsigned i = 1; i < i18n_count; i++)
        CHECK(strcmp(i18n_keys[i - 1], i18n_keys[i]) < 0, "keys in strcmp order at %u", i);
    for (unsigned i = 1; i < i18n_pcount; i++)
        CHECK(strcmp(i18n_pkeys[i - 1], i18n_pkeys[i]) < 0, "plural keys in strcmp order at %u", i);

    printf("every key, in every language\n");
    for (int l = 0; l < I18N_LANG_COUNT; l++) {
        for (unsigned i = 0; i < i18n_count; i++) {
            const char *v = i18n_get_in((i18n_lang_t)l, i18n_keys[i]);
            const char *t = i18n_val((i18n_lang_t)l, i);
            CHECK(v && v[0], "%s: %s is empty", i18n_lang_code((i18n_lang_t)l), i18n_keys[i]);
            CHECK(t ? v == t : (v == i18n_keys[i] || v == i18n_val(I18N_EN, i)),
                  "%s: %s is its value, or the English", i18n_lang_code((i18n_lang_t)l), i18n_keys[i]);
        }
        for (unsigned i = 0; i < i18n_pcount; i++) {
            for (long n = 0; n < 3; n++) {
                const char *v = i18n_get_plural_in((i18n_lang_t)l, i18n_pkeys[i], n);
                CHECK(v && v[0], "%s: %s for %ld", i18n_lang_code((i18n_lang_t)l), i18n_pkeys[i], n);
            }
        }
    }

    printf("what is not a key\n");
    {
        static const char odd[] = "Rue de la Paix, not a key";
        CHECK(i18n_get(odd) == odd, "comes back as itself");
        CHECK(i18n_get_plural(odd, 2) == odd, "plural too");
        CHECK(i18n_get(NULL) == NULL, "NULL stays NULL");
    }

    printf("the language\n");
    i18n_set_lang(I18N_JA);
    CHECK(i18n_lang() == I18N_JA, "set");
    i18n_set_lang((i18n_lang_t)99);
    CHECK(i18n_lang() == I18N_EN, "out of range is English");
    i18n_set_lang((i18n_lang_t)-1);
    CHECK(i18n_lang() == I18N_EN, "negative is English");
    CHECK(!strcmp(i18n_lang_name(I18N_ZH_CN), "简体中文"), "an endonym");
    CHECK(!strcmp(i18n_lang_name((i18n_lang_t)99), "English"), "out of range names English");
    for (int l = 0; l < I18N_LANG_COUNT; l++)
        CHECK(i18n_lang_name((i18n_lang_t)l)[0] && i18n_lang_code((i18n_lang_t)l)[0], "names for %d", l);

    printf("Accept-Language\n");
    {
        static const struct { const char *h; i18n_lang_t l; } t[] = {
            { NULL, I18N_EN },
            { "", I18N_EN },
            { "fr-CA,fr;q=0.9,en;q=0.8", I18N_FR },
            { "de-DE,de;q=0.9", I18N_EN },
            { "de,ja;q=0.5", I18N_JA },
            { "zh-TW,zh;q=0.8,en;q=0.5", I18N_ZH_CN },   /* Traditional passes; zh then wins */
            { "zh-Hant", I18N_EN },
            { "en;q=0.4, it;q=0.6", I18N_IT },
            { "pt-BR", I18N_PT },
            { "es;q=0, en", I18N_EN },
            { "ES-mx", I18N_ES },
        };
        for (size_t i = 0; i < sizeof t / sizeof t[0]; i++)
            CHECK(i18n_from_accept_language(t[i].h) == t[i].l, "\"%s\" -> %s",
                  t[i].h ? t[i].h : "(none)", i18n_lang_code(i18n_from_accept_language(t[i].h)));
    }

    printf("i18ntest: %d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
