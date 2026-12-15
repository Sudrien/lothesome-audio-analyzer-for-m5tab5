/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "application_config.h"

#include "tr.h"     /* i18n.h, as C */

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <vector>

namespace app {
namespace {

std::string trim(std::string value) {
    const auto is_not_space = [](unsigned char character) {
        return !std::isspace(character);
    };

    value.erase(value.begin(), std::find_if(value.begin(), value.end(), is_not_space));
    value.erase(std::find_if(value.rbegin(), value.rend(), is_not_space).base(), value.end());
    return value;
}

std::string lowercase(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char character) {
        return static_cast<char>(std::tolower(character));
    });
    return value;
}

bool parse_bool(const std::string& value, bool& result) {
    const auto normalized = lowercase(trim(value));
    if (normalized == "yes" || normalized == "true" || normalized == "1") {
        result = true;
        return true;
    }
    if (normalized == "no" || normalized == "false" || normalized == "0") {
        result = false;
        return true;
    }
    return false;
}

bool is_section(const std::string& line, const std::string& expected) {
    const auto normalized = trim(line);
    return normalized.size() >= 2 && normalized.front() == '[' && normalized.back() == ']' &&
           lowercase(trim(normalized.substr(1, normalized.size() - 2))) == expected;
}

bool is_key(const std::string& line, const std::string& expected) {
    const auto separator = line.find('=');
    return separator != std::string::npos &&
           lowercase(trim(line.substr(0, separator))) == expected;
}

} // namespace

bool load_application_config(const std::string& path,
                             ApplicationConfig& config,
                             std::string& error) {
    error.clear();
    std::ifstream input(path);
    if (!input) {
        error = "could not open file";
        return false;
    }

    std::string section;
    std::string line;
    std::size_t line_number = 0;
    while (std::getline(input, line)) {
        ++line_number;
        line = trim(line);
        if (line.empty() || line.front() == '#' || line.front() == ';') {
            continue;
        }

        if (line.front() == '[' && line.back() == ']') {
            section = lowercase(trim(line.substr(1, line.size() - 2)));
            continue;
        }

        const auto separator = line.find('=');
        if (separator == std::string::npos) {
            continue;
        }

        const auto key = lowercase(trim(line.substr(0, separator)));
        const auto value = trim(line.substr(separator + 1));
        if (section == "application" && key == "dark_mode") {
            /* Day is gone (0059); an older file's line is still valid. */
            bool ignored = true;
            if (!parse_bool(value, ignored)) {
                error = "invalid dark_mode value at line " + std::to_string(line_number);
                return false;
            }
        } else if (section == "application" && key == "language") {
            config.language = -1;
            for (int l = 0; l < I18N_LANG_COUNT; ++l) {
                if (lowercase(value) == lowercase(i18n_lang_code(static_cast<i18n_lang_t>(l)))) {
                    config.language = l;
                }
            }
            if (config.language < 0 && lowercase(value) != "auto") {
                error = "invalid language value at line " + std::to_string(line_number);
                return false;
            }
        } else if (section == "audio" && key == "jack_gpio") {
            char* end = nullptr;
            const long v = std::strtol(value.c_str(), &end, 10);
            if (value.empty() || *end || v < 0 || v > 63) {
                error = "invalid jack_gpio value at line " + std::to_string(line_number);
                return false;
            }
            config.jack_gpio = static_cast<int>(v);
        } else if (section == "audio" && key == "jack_level") {
            const auto v = lowercase(value);
            if (v != "high" && v != "low") {
                error = "invalid jack_level value at line " + std::to_string(line_number);
                return false;
            }
            config.jack_level = v == "high" ? 1 : 0;
        } else if (section == "analyzer" && key == "view") {
            const auto v = lowercase(value);
            if (v == "bars") {
                config.view = 0;
            } else if (v == "oct") {
                config.view = 1;
            } else if (v == "fall") {
                config.view = 2;
            } else {
                error = "invalid view value at line " + std::to_string(line_number);
                return false;
            }
        } else if (section == "analyzer" && key == "slow") {
            if (!parse_bool(value, config.slow)) {
                error = "invalid slow value at line " + std::to_string(line_number);
                return false;
            }
        }
    }
    return true;
}

/* Each value into its section, in place: the line with its key replaced
 * (the first; later duplicates dropped), or added at the end of the
 * section, or a new section at the end. Every other line -- comments,
 * other keys, blank lines -- is kept as it was. */
bool save_config_values(const std::string& path,
                        const std::vector<ConfigValue>& values,
                        std::string& error) {
    error.clear();

    const std::filesystem::path config_path(path);
    const auto parent = config_path.parent_path();
    if (!parent.empty()) {
        std::error_code filesystem_error;
        std::filesystem::create_directories(parent, filesystem_error);
        if (filesystem_error) {
            error = "could not create parent directory: " + filesystem_error.message();
            return false;
        }
    }

    std::vector<std::string> lines;
    std::ifstream input(path);
    std::string line;
    while (std::getline(input, line)) {
        lines.push_back(line);
    }

    std::vector<bool> written(values.size(), false);
    const auto flush_section = [&](const std::string& section, std::vector<std::string>& out) {
        // Values for this section not yet written, before its end.
        size_t insert_at = out.size();
        while (insert_at > 0 && trim(out[insert_at - 1]).empty()) {
            --insert_at;
        }
        for (size_t v = 0; v < values.size(); ++v) {
            if (!written[v] && values[v].section == section) {
                out.insert(out.begin() + static_cast<long>(insert_at++), values[v].key + "=" + values[v].value);
                written[v] = true;
            }
        }
    };

    std::vector<std::string> updated;
    std::string section;
    for (const auto& current_line : lines) {
        const auto normalized = trim(current_line);
        const bool section_header = normalized.size() >= 2 && normalized.front() == '[' &&
                                    normalized.back() == ']';
        if (section_header) {
            if (!section.empty()) {
                flush_section(section, updated);
            }
            section = lowercase(trim(normalized.substr(1, normalized.size() - 2)));
            updated.push_back(current_line);
            continue;
        }
        bool replaced = false;
        for (size_t v = 0; v < values.size(); ++v) {
            if (values[v].section == section && is_key(current_line, values[v].key)) {
                if (!written[v]) {
                    updated.push_back(values[v].key + "=" + values[v].value);
                    written[v] = true;
                }
                replaced = true;
                break;
            }
        }
        if (!replaced) {
            updated.push_back(current_line);
        }
    }
    if (!section.empty()) {
        flush_section(section, updated);
    }

    for (size_t v = 0; v < values.size(); ++v) {
        if (written[v]) {
            continue;
        }
        if (!updated.empty() && !trim(updated.back()).empty()) {
            updated.emplace_back();
        }
        updated.push_back("[" + values[v].section + "]");
        for (size_t w = v; w < values.size(); ++w) {
            if (!written[w] && values[w].section == values[v].section) {
                updated.push_back(values[w].key + "=" + values[w].value);
                written[w] = true;
            }
        }
    }

    std::ofstream output(path, std::ios::trunc);
    if (!output) {
        error = "could not open file for writing";
        return false;
    }
    for (const auto& updated_line : updated) {
        output << updated_line << '\n';
    }
    if (!output) {
        error = "failed while writing file";
        return false;
    }

    return true;
}

bool save_application_config(const std::string& path,
                             const ApplicationConfig& config,
                             std::string& error) {
    static const char* const kViews[] = {"bars", "oct", "fall"};
    return save_config_values(path,
                              {{"application", "language",
                                config.language >= 0 && config.language < I18N_LANG_COUNT
                                    ? i18n_lang_code(static_cast<i18n_lang_t>(config.language))
                                    : "auto"},
                               {"analyzer", "view", kViews[config.view >= 0 && config.view < 3 ? config.view : 0]},
                               {"analyzer", "slow", config.slow ? "yes" : "no"}},
                              error);
}

} // namespace app
