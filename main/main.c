// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Unreal on the Tanmatsu: for now a speed test that needs nobody. It loads a
// map, flies through it, writes the times to /sd/unreal and goes back to the
// launcher. A task of its own takes the badge back to the launcher when the
// engine hangs, and a crash is reported by the next start, which then leaves.
//
// /sd/unreal/run.txt (optional): line 1 the map, line 2 the seconds.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "bsp/device.h"
#include "bsp/display.h"
#include "bsp/storage.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "tpk_crashlog.h"
#include "tpk_display.h"
#include "tpk_profiler.h"
#include "tpk_sdlog.h"
#include "ue_port.h"

static char const TAG[] = "unreal";

#define SD_ROOT      "/sd"
#define DATA_DIR     SD_ROOT "/unreal"
#define ENGINE_STACK (512 * 1024)
#define LOAD_SECONDS 240  // the longest start and load before we give up

static char map[64]  = "DmDeathFan";
static int  seconds  = 60;
static bool profiling;
static volatile bool leaving;

static void leave(const char* why) {
    if (leaving) {
        vTaskDelay(portMAX_DELAY);
    }
    leaving = true;
    tpk_crashlog_pause(true);
    ESP_LOGI(TAG, "Leaving: %s", why);
    tpk_sdlog_flush();
    tpk_display_present_wait_ms(500);
    // The session that reads the console waits for this line.
    tpk_sdlog_printf("AUTORUN done: %s\n", why);
    tpk_sdlog_flush();
    tpk_sdlog_stop();
    vTaskDelay(pdMS_TO_TICKS(200));
    bsp_device_restart_to_launcher();
    vTaskDelay(portMAX_DELAY);
}

void __wrap_exit(int status) {
    ESP_LOGI(TAG, "exit(%d)", status);
    leave("the engine quit");
    for (;;) {
    }
}

// Leaves even when the engine hangs: above its priority, on the other core.
// When the log or the card hangs too, a second timer restarts without them.
static void hard_exit(void* arg) {
    bsp_device_restart_to_launcher();
}

static void guard_task(void* arg) {
    const esp_timer_create_args_t args = {.callback = hard_exit, .name = "ue-guard"};
    esp_timer_handle_t            timer;
    vTaskDelay(pdMS_TO_TICKS((LOAD_SECONDS + seconds) * 1000));
    if (esp_timer_create(&args, &timer) == ESP_OK) {
        esp_timer_start_once(timer, 15 * 1000000);
    }
    leave("time is up, the engine hangs or is too slow");
}

static void engine_task(void* arg) {
    if (profiling) {
        tpk_profiler_start(xTaskGetCurrentTaskHandle(), 0);
    }
    const int rc = ue_speed_test(DATA_DIR, map, seconds);
    if (profiling) {
        tpk_profiler_stop(DATA_DIR "/profile.bin");
    }
    leave(rc == 0 ? "test complete" : "test failed");
}

void app_main(void) {
    const bool crashed = tpk_crashlog_pending();

    esp_err_t res = nvs_flash_init();
    if (res != ESP_OK) {
        ESP_LOGW(TAG, "nvs_flash_init: %d", res);  // the launcher's settings: never erase them
    }
    const bsp_configuration_t bsp_configuration = {
        .display = {.requested_color_format = BSP_DISPLAY_COLOR_FORMAT_16_565RGB, .num_fbs = 2},
    };
    res = bsp_device_initialize(&bsp_configuration);
    if (res != ESP_OK) {
        ESP_LOGE(TAG, "BSP: %d", res);
        bsp_device_restart_to_launcher();
        return;
    }
    bool have_card = false;
    for (int attempt = 0; attempt < 3 && !have_card; attempt++) {
        have_card = bsp_storage_mount_advanced(BSP_STORAGE_TYPE_SDCARD, SD_ROOT, 32, false) == ESP_OK;
        if (!have_card) {
            vTaskDelay(pdMS_TO_TICKS(300));
        }
    }
    if (!have_card) {
        printf("AUTORUN done: no SD card\n");
        bsp_device_restart_to_launcher();
        return;
    }
    mkdir(DATA_DIR, 0777);
    tpk_sdlog_start(DATA_DIR "/log.txt", DATA_DIR "/log.old.txt");

    char elf[17];
    esp_app_get_elf_sha256(elf, sizeof(elf));
    ESP_LOGI(TAG, "Unreal speed test, ELF %s", elf);
    tpk_crashlog_report();
    tpk_crashlog_report_stall();
    tpk_sdlog_flush();
    if (crashed) {
        leave("the last run crashed, see above");
    }

    FILE* f = fopen(DATA_DIR "/run.txt", "r");
    if (f != NULL) {
        char line[64];
        if (fgets(line, sizeof(line), f) != NULL) {
            line[strcspn(line, " \r\n")] = '\0';
            if (line[0] != '\0') {
                strcpy(map, line);
            }
        }
        if (fgets(line, sizeof(line), f) != NULL && atoi(line) >= 5 && atoi(line) <= 600) {
            seconds = atoi(line);
        }
        if (fgets(line, sizeof(line), f) != NULL) {
            profiling = strncmp(line, "profile", 7) == 0;
        }
        fclose(f);
    }
    ESP_LOGI(TAG, "AUTORUN start: %s, %d s; PSRAM %u free (largest %u), internal %u free", map, seconds,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    tpk_sdlog_flush();

    xTaskCreatePinnedToCore(guard_task, "ue-guard", 4096, NULL, 10, NULL, 1);
    tpk_crashlog_watch();
    if (xTaskCreatePinnedToCoreWithCaps(engine_task, "ue-engine", ENGINE_STACK, NULL, 5, NULL, 0,
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        leave("no memory for the engine task");
    }
}
