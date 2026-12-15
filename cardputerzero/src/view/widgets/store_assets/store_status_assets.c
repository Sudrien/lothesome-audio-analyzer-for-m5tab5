/*
 * store_status_assets.c -- the CardputerZero Store's status-bar art, so
 * the title bar looks as the Store's does: the clock's and the battery's
 * backgrounds and the Ethernet mark. M5Stack's, MIT, from
 * CardputerZero/launcher ext_components/cp0_lvgl (ca86b12), unchanged:
 * cp0_lvgl_app_page_assets.c's two descriptors, and cp0_status_ethernet.c
 * beside this file.
 *
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */
#include "store_status_assets.h"

#include "cp0_status_time_background.inc"
#include "cp0_status_battery_background.inc"

const lv_image_dsc_t cp0_status_time_background = {
    .header = {
        .magic = LV_IMAGE_HEADER_MAGIC,
        .cf = LV_COLOR_FORMAT_ARGB8888,
        .flags = 0,
        .w = 40,
        .h = 16,
        .stride = 40 * 4,
    },
    .data_size = sizeof(cp0_status_time_background_map),
    .data = cp0_status_time_background_map,
};

const lv_image_dsc_t cp0_status_battery_background = {
    .header = {
        .magic = LV_IMAGE_HEADER_MAGIC,
        .cf = LV_COLOR_FORMAT_ARGB8888,
        .flags = 0,
        .w = 36,
        .h = 16,
        .stride = 36 * 4,
    },
    .data_size = sizeof(cp0_status_battery_background_map),
    .data = cp0_status_battery_background_map,
};
