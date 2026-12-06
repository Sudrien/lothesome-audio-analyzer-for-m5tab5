/* u-lothesome-0013: NVS, which a host has none of: nothing kept, and the
 * language is RENDER_LANG's (render.c).
 *
 * SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>
#include "stub.h"
static inline esp_err_t nvsh_get_u8(const char *ns, const char *key, uint8_t *out)
{ (void)ns; (void)key; (void)out; return ESP_FAIL; }
static inline esp_err_t nvsh_set_u8(const char *ns, const char *key, uint8_t v)
{ (void)ns; (void)key; (void)v; return ESP_OK; }
