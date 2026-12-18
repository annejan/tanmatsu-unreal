// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
// Times every refresh of the panel, to find light-blue blinks without eyes.
//
// Below chip revision 3 the DPI driver starts the DMA of each refresh from an
// interrupt (esp_lcd_panel_dpi.c, mipi_dsi_dma_trans_done_cb). When interrupts
// stay off past the vertical blank, the panel gets no data and shows light
// blue. The driver starts the DMA with dw_gdma_channel_enable_ctrl(), and the
// linker sends that call here (main/CMakeLists.txt).
//
// One refresh is 590 x 848 pixels at 30 MHz: 16677 us, of which 48 lines
// (944 us) are blank.
#include "refresh_watch.h"
#include <stdbool.h>
#include <stdint.h>
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_private/dw_gdma.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "riscv/rvruntime-frames.h"

static const char TAG[] = "refresh";

#define PERIOD_US 16677
#define SLOW_US   (PERIOD_US + 300)
#define BLINK_US  (PERIOD_US + 900)
#define EVENTS    16  // power of two

typedef struct {
    uint32_t at_ms;
    uint32_t interval_us;
    uint32_t pc;  // where the task went on once interrupts were on again
    uint32_t ra;
    void*    task;  // its name is in flash for some tasks: read it later
} late_t;

// Written in interrupt context, with the flash cache possibly off: internal RAM.
static DRAM_ATTR int64_t  last_us;
static DRAM_ATTR uint32_t refreshes;
static DRAM_ATTR uint32_t slow;
static DRAM_ATTR uint32_t blinks;
static DRAM_ATTR uint32_t longest_us;
static DRAM_ATTR late_t   events[EVENTS];

extern void* volatile pxCurrentTCBs[];

esp_err_t __real_dw_gdma_channel_enable_ctrl(dw_gdma_channel_handle_t chan, bool enable);

IRAM_ATTR esp_err_t __wrap_dw_gdma_channel_enable_ctrl(dw_gdma_channel_handle_t chan, bool enable) {
    const esp_err_t res = __real_dw_gdma_channel_enable_ctrl(chan, enable);
    const int64_t   now = esp_timer_get_time();
    if (last_us != 0) {
        const uint32_t interval = (uint32_t)(now - last_us);
        refreshes++;
        if (interval > longest_us) longest_us = interval;
        if (interval > SLOW_US) slow++;
        if (interval > BLINK_US) {
            late_t* e      = &events[blinks % EVENTS];
            e->at_ms       = (uint32_t)(now / 1000);
            e->interval_us = interval;
            e->pc          = 0;
            e->ra          = 0;
            e->task        = NULL;
            // The first word of a TCB is the task's stack pointer, and the
            // interrupt entry saved the registers there.
            void* tcb = pxCurrentTCBs[xPortGetCoreID()];
            if (tcb != NULL && xPortInIsrContext()) {
                const RvExcFrame* frame = *(const RvExcFrame* const*)tcb;
                e->pc                   = (uint32_t)frame->mepc;
                e->ra                   = (uint32_t)frame->ra;
                e->task                 = tcb;
            }
            blinks++;
        }
    }
    last_us = now;
    return res;
}

void refresh_watch_log(void) {
    static uint32_t logged, last_refreshes, last_slow;
    const uint32_t  n = refreshes, s = slow, b = blinks, longest = longest_us;
    longest_us = 0;
    ESP_LOGI(TAG, "%lu refreshes, %lu slow, longest %lu us; %lu blinks since the start", (unsigned long)(n - last_refreshes),
             (unsigned long)(s - last_slow), (unsigned long)longest, (unsigned long)b);
    last_refreshes = n;
    last_slow      = s;
    if (b - logged > EVENTS) logged = b - EVENTS;
    for (; logged != b; logged++) {
        const late_t* e = &events[logged % EVENTS];
        ESP_LOGW(TAG, "BLINK at %lu ms: %lu us, task %s, pc 0x%08lx, ra 0x%08lx", (unsigned long)e->at_ms,
                 (unsigned long)e->interval_us, e->task != NULL ? pcTaskGetName((TaskHandle_t)e->task) : "-", (unsigned long)e->pc, (unsigned long)e->ra);
    }
}
