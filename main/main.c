// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Unreal on the Tanmatsu: the game, or a speed test that needs nobody. The
// test loads a map, flies through it, writes the times to /sd/unreal and goes
// back to the launcher. A task of its own takes the badge back to the launcher when the
// engine hangs, and a crash is reported by the next start, which then leaves.
//
// /sd/unreal/run.txt (optional): for the test, line 1 the map, line 2 the
// seconds. Without the file, or with "play" on line 1, it is the game; line 2
// can then hold a map to start on, and line 3 a file with what a player does
// (SurrealEngine/badge/Script.h), for a test without hands.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "bsp/device.h"
#include "bsp/display.h"
#include "bsp/storage.h"
#include "esp_attr.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "bsp/input.h"
#include "nvs_flash.h"
#include "tpk_audio.h"
#include "tpk_crashlog.h"
#include "tpk_display.h"
#include "tpk_profiler.h"
#include "tpk_sdlog.h"
#include "ue_port.h"

static char const TAG[] = "unreal";

#define SD_ROOT      "/sd"
#define DATA_DIR     SD_ROOT "/unreal"  // the app's own folder: log, run.txt, the last game picked
#define UT_DIR       SD_ROOT "/ut"
#define ENGINE_STACK (512 * 1024)
#define LOAD_SECONDS 240  // the longest start and load before we give up

static char map[64]  = "";  // none: the game's own start, the castle
static const char* game_dir = DATA_DIR;  // Unreal in /unreal, Unreal Tournament in /ut
#define LAST_GAME_FILE DATA_DIR "/game.txt"
bool ue_display_ready;  // the picker set the display up: ue_test.cpp only sets the picture size
static bool playing  = true;
static int  seconds  = 120;  // one flyby is 52 s, a tour of other maps 384 frames
static bool profiling;
volatile bool ue_leaving;
char ue_script[32];

// Set while the test runs, and kept over a restart: a stall, a watchdog or a
// panic restarts this same app, which must then leave and not run again.
#define RUN_MAGIC 0x554E5231
static RTC_NOINIT_ATTR uint32_t run_magic;

// Takes the badge back to the launcher whatever hangs: the start-up, the card,
// the engine or the way out. Armed from the first moment to the last.
static esp_timer_handle_t exit_timer;

static void hard_exit(void* arg) {
    run_magic = 0;
    bsp_device_restart_to_launcher();
}

static void exit_in(int secs) {
    esp_timer_stop(exit_timer);
    esp_timer_start_once(exit_timer, secs * 1000000LL);
}

void ue_leave(const char* why) {
    if (ue_leaving) {
        vTaskDelay(portMAX_DELAY);
    }
    ue_leaving = true;  // BadgeFrame() makes no more pictures
    exit_in(15);
    tpk_crashlog_pause(true);
    ESP_LOGI(TAG, "Leaving: %s", why);
    tpk_sdlog_flush();
    // The session that reads the console waits for this line.
    tpk_sdlog_printf("AUTORUN done: %s\n", why);
    tpk_sdlog_flush();
    tpk_sdlog_stop();
    vTaskDelay(pdMS_TO_TICKS(200));
    // Last: a restart while the PPA works hangs the badge (tanmatsu-halflife build 35)
    tpk_display_present_wait_ms(500);
    tpk_audio_stop();  // A restart while I2S plays can leave the badge on a light-blue screen
    ue_input_stop();
    run_magic = 0;
    bsp_device_restart_to_launcher();
    vTaskDelay(portMAX_DELAY);
}

void __wrap_exit(int status) {
    ESP_LOGI(TAG, "exit(%d)", status);
    ue_leave("the engine quit");
    for (;;) {
    }
}

// A screen with text, for what stops the game before it starts. The font is
// the public-domain font8x8 (font8x8.c, from tanmatsu-halflife).
extern const uint8_t font8x8_basic[128][8];

static void draw_text(uint16_t* pic, int w, int x, int y, uint16_t colour, const char* text) {
    for (; *text != '\0' && x + 8 <= w; text++, x += 8) {
        const uint8_t* glyph = font8x8_basic[(uint8_t)*text & 0x7f];
        for (int row = 0; row < 8; row++) {
            for (int col = 0; col < 8; col++) {
                if (glyph[row] & (1 << col)) {
                    pic[(y + row) * w + x + col] = colour;
                }
            }
        }
    }
}

// Shows the lines until a key is pressed, then goes back to the launcher.
static void show_message_and_leave(const char* lines[], int count) {
    const int w   = 400;
    const int h   = 240;
    uint16_t* pic = tpk_display_alloc_buffer(w, h);
    if (pic != NULL && tpk_display_init(w, h) == ESP_OK) {
        memset(pic, 0, (size_t)w * h * sizeof(uint16_t));
        for (int i = 0; i < count && 10 + i * 14 + 8 <= h; i++) {
            draw_text(pic, w, 10, 10 + i * 14, i == 0 ? 0xfc00 : 0xffff, lines[i]);
        }
        tpk_display_present(pic);
        exit_in(600);
        QueueHandle_t input = NULL;
        bsp_input_get_queue(&input);
        if (input != NULL) {
            xQueueReset(input);
            bsp_input_event_t event;
            while (xQueueReceive(input, &event, portMAX_DELAY) == pdTRUE &&
                   !((event.type == INPUT_EVENT_TYPE_NAVIGATION && event.args_navigation.state) ||
                     event.type == INPUT_EVENT_TYPE_KEYBOARD)) {
            }
        }
    }
    run_magic = 0;
    bsp_device_restart_to_launcher();
}

static bool have_file(const char* path) {
    struct stat st;
    return stat(path, &st) == 0;
}

static bool have_game(const char* dir) {
    char a[64], b[64];
    snprintf(a, sizeof(a), "%s/System/Engine.u", dir);
    snprintf(b, sizeof(b), "%s/System/Default.ini", dir);
    return have_file(a) && have_file(b);
}

// Both games on the card: a menu, with the last one picked first. Up and down
// or 1 and 2 choose, Enter or Space starts, Esc goes back to the launcher.
static const char* pick_game(void) {
    static const char* const dirs[2]   = {DATA_DIR, UT_DIR};
    static const char* const titles[2] = {"Unreal", "Unreal Tournament"};
    int choice = 0;
    FILE* f = fopen(LAST_GAME_FILE, "r");
    if (f != NULL) {
        char line[16] = "";
        if (fgets(line, sizeof(line), f) != NULL && strncmp(line, "ut", 2) == 0) {
            choice = 1;
        }
        fclose(f);
    }
    const int w   = 400;
    const int h   = 240;
    uint16_t* pic = tpk_display_alloc_buffer(w, h);
    if (pic == NULL || tpk_display_init(w, h) != ESP_OK) {
        return dirs[choice];
    }
    ue_display_ready    = true;
    QueueHandle_t input = NULL;
    bsp_input_get_queue(&input);
    if (input != NULL) {
        xQueueReset(input);
    }
    exit_in(600);
    for (;;) {
        memset(pic, 0, (size_t)w * h * sizeof(uint16_t));
        draw_text(pic, w, 120, 70, 0xfc00, "Choose a game");
        for (int i = 0; i < 2; i++) {
            char line[40];
            snprintf(line, sizeof(line), "%s %d  %s", i == choice ? ">" : " ", i + 1, titles[i]);
            draw_text(pic, w, 104, 100 + i * 20, i == choice ? 0xffff : 0x8410, line);
        }
        draw_text(pic, w, 40, 180, 0x8410, "Up, down, Enter.  Esc: back");
        tpk_display_present(pic);
        bsp_input_event_t event;
        if (input == NULL || xQueueReceive(input, &event, portMAX_DELAY) != pdTRUE) {
            break;
        }
        bool start = false;
        if (event.type == INPUT_EVENT_TYPE_NAVIGATION && event.args_navigation.state) {
            switch (event.args_navigation.key) {
                case BSP_INPUT_NAVIGATION_KEY_UP: choice = 0; break;
                case BSP_INPUT_NAVIGATION_KEY_DOWN: choice = 1; break;
                case BSP_INPUT_NAVIGATION_KEY_RETURN:
                case BSP_INPUT_NAVIGATION_KEY_SPACE_L:
                case BSP_INPUT_NAVIGATION_KEY_SPACE_M:
                case BSP_INPUT_NAVIGATION_KEY_SPACE_R: start = true; break;
                case BSP_INPUT_NAVIGATION_KEY_ESC:
                    run_magic = 0;
                    bsp_device_restart_to_launcher();
                    break;
                default: break;
            }
        } else if (event.type == INPUT_EVENT_TYPE_KEYBOARD && (event.args_keyboard.ascii == '1' || event.args_keyboard.ascii == '2')) {
            choice = event.args_keyboard.ascii - '1';
            start  = true;
        }
        if (start) {
            break;
        }
    }
    memset(pic, 0, (size_t)w * h * sizeof(uint16_t));
    draw_text(pic, w, 140, 110, 0xffff, "Loading...");
    tpk_display_present(pic);
    tpk_display_present_wait_ms(500);
    f = fopen(LAST_GAME_FILE, "w");
    if (f != NULL) {
        fputs(choice ? "ut\n" : "unreal\n", f);
        fclose(f);
    }
    return dirs[choice];
}

// Leaves even when the engine hangs: above its priority, on the other core.
static void guard_task(void* arg) {
    vTaskDelay(pdMS_TO_TICKS((LOAD_SECONDS + seconds) * 1000));
    ue_leave("time is up, the engine hangs or is too slow");
}

static void engine_task(void* arg) {
    if (profiling && !ue_profile_drawing) {
        tpk_profiler_start(xTaskGetCurrentTaskHandle(), 0);
    }
    const int rc = playing ? ue_play(game_dir, map) : ue_speed_test(game_dir, map, seconds);
    if (profiling) {
        tpk_profiler_stop(DATA_DIR "/profile.bin");
    }
    ue_leave(playing ? (rc == 0 ? "the player quit" : "the game failed") : rc == 0 ? "test complete" : "test failed");
}

void app_main(void) {
    const bool crashed    = tpk_crashlog_pending();
    const bool unfinished = run_magic == RUN_MAGIC;
    run_magic             = 0;
    const esp_timer_create_args_t exit_args = {.callback = hard_exit, .name = "ue-exit"};
    if (esp_timer_create(&exit_args, &exit_timer) != ESP_OK) {
        bsp_device_restart_to_launcher();
    }
    exit_in(60);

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
        static const char* lines[] = {
            "Unreal: no SD card",
            "",
            "Put a card with your own copy of Unreal",
            "in the badge (see below), then start again.",
            "",
            "Press any key to go back.",
        };
        show_message_and_leave(lines, sizeof(lines) / sizeof(lines[0]));
        return;
    }
    mkdir(DATA_DIR, 0777);
    tpk_sdlog_start(DATA_DIR "/log.txt", DATA_DIR "/log.old.txt");

    char elf[17];
    esp_app_get_elf_sha256(elf, sizeof(elf));
    ESP_LOGI(TAG, "Unreal, ELF %s", elf);
    tpk_crashlog_report();
    tpk_crashlog_report_stall();
    tpk_sdlog_flush();
    if (crashed || unfinished) {
        ue_leave("the last run crashed or hung, see above");
    }
    const bool have_unreal = have_game(DATA_DIR);
    const bool have_ut     = have_game(UT_DIR);
    if (!have_unreal && !have_ut) {
        ESP_LOGE(TAG, "No game data in " DATA_DIR " or " UT_DIR);
        tpk_sdlog_flush();
        tpk_sdlog_stop();
        static const char* lines[] = {
            "Unreal: game data not found",
            "",
            "Copy these folders of your own Unreal",
            "(Unreal Gold 226 from Steam or GOG)",
            "to /unreal on the SD card:",
            "  Maps  Music  Sounds  System  Textures",
            "and those of Unreal Tournament (UT99,",
            "GOTY edition) to /ut.",
            "",
            "Press any key to go back.",
        };
        show_message_and_leave(lines, sizeof(lines) / sizeof(lines[0]));
        return;
    }

    const char* forced_game = NULL;  // run.txt names the game
    FILE* f = fopen(DATA_DIR "/run.txt", "r");
    if (f != NULL) {
        char line[64];
        if (fgets(line, sizeof(line), f) != NULL) {
            line[strcspn(line, "\r\n")] = '\0';
            // "play ut", or a test map as "ut:DM-Deck16][": Unreal Tournament
            if (strcmp(line, "play ut") == 0 || strncmp(line, "ut:", 3) == 0) {
                forced_game = UT_DIR;
                if (line[0] == 'u') {
                    memmove(line, line + 3, strlen(line + 3) + 1);
                }
            } else if (strncmp(line, "play", 4) == 0 && line[4] != '\0') {
                forced_game = DATA_DIR;
            }
            line[strcspn(line, " ")] = '\0';
            playing                  = strcmp(line, "play") == 0;
            if (!playing) {
                strcpy(map, line[0] != '\0' ? line : "Unreal");
                if (forced_game == NULL) {
                    forced_game = DATA_DIR;
                }
            }
        }
        if (fgets(line, sizeof(line), f) != NULL && playing) {
            line[strcspn(line, " \r\n")] = '\0';
            strcpy(map, line);
        } else if (!playing && atoi(line) >= 5 && atoi(line) <= 600) {
            seconds = atoi(line);
        }
        if (fgets(line, sizeof(line), f) != NULL) {
            if (playing) {
                line[strcspn(line, " \r\n")] = '\0';
                strlcpy(ue_script, line, sizeof(ue_script));
            }
            profiling          = strncmp(line, "profile", 7) == 0;
            ue_profile_drawing = strncmp(line, "profile drawing", 15) == 0;
        }
        if (playing && fgets(line, sizeof(line), f) != NULL) { // Play: the profiler on line 4
            profiling          = strncmp(line, "profile", 7) == 0;
            ue_profile_drawing = strncmp(line, "profile drawing", 15) == 0;
        }
        fclose(f);
    }
    // Free sizes only: heap_caps_get_largest_free_block() walks the heap with interrupts off (light-blue blinks)
    if (forced_game != NULL && have_game(forced_game)) {
        game_dir = forced_game;
    } else if (have_unreal && have_ut) {
        game_dir = pick_game();
    } else {
        game_dir = have_ut ? UT_DIR : DATA_DIR;
    }
    ESP_LOGI(TAG, "Game in %s", game_dir);
    ESP_LOGI(TAG, "%s start: %s, %d s; PSRAM %u free, internal %u free", playing ? "PLAY" : "AUTORUN", map, seconds,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    tpk_sdlog_flush();

    run_magic = RUN_MAGIC;
    if (playing) {
        esp_timer_stop(exit_timer);
    } else {
        exit_in(LOAD_SECONDS + seconds + 30);
        xTaskCreatePinnedToCore(guard_task, "ue-guard", 4096, NULL, 10, NULL, 1);
    }
    tpk_crashlog_watch();
    if (xTaskCreatePinnedToCoreWithCaps(engine_task, "ue-engine", ENGINE_STACK, NULL, 5, NULL, 0,
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        ue_leave("no memory for the engine task");
    }
}
