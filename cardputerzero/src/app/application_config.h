/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <string>
#include <vector>

namespace app {

struct ApplicationConfig {
    /* dark_mode= is read and ignored: night is the only theme (0059). */

    /* [analyzer] -- written back to the user's copy as they change. */
    int view = 0;               /* view=bars|oct|fall (model::View) */
    bool slow = false;          /* slow=: 1/3 octaves Slow rather than Fast */

    /* [application] language=auto (LANG's), or en, zh-CN, ja, es, pt, fr,
     * it: viewmodel::kLanguageAuto or an i18n_lang_t. */
    int language = -1;

    /* [audio] jack_gpio=17 and jack_level=high|low: HP_DET, and its level
     * with a plug in (0060), when no driver reports the jack. */
    int jack_gpio = 17;
    int jack_level = 1;
};

bool load_application_config(const std::string& path,
                             ApplicationConfig& config,
                             std::string& error);
/* One key's new value, for save_config_values(). */
struct ConfigValue {
    std::string section;    /* lowercase, without brackets: "analyzer" */
    std::string key;
    std::string value;
};

/* The values written into the file at `path` (made if missing), every
 * other line kept: what the keys change, in the user's copy. */
bool save_config_values(const std::string& path,
                        const std::vector<ConfigValue>& values,
                        std::string& error);

bool save_application_config(const std::string& path,
                             const ApplicationConfig& config,
                             std::string& error);

} // namespace app
