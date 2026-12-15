/*
 * Copyright 2016-2026 NXP
 * All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

/**
 * @file    MCXA156VFT_LVGL_Display.c
 * @brief   Application entry point.
 */
#include <stdio.h>
#include "board.h"
#include "peripherals.h"
#include "pin_mux.h"
#include "clock_config.h"
#include "fsl_debug_console.h"
#include "fsl_gpio.h"
#include "lvgl/lvgl.h"
#include "ui/ui.h"
#include "lv_port_disp.h"

#define BATT_MV_EMPTY  3300   /* 0%   */
#define BATT_MV_FULL   4200   /* 100% */


/* Charge bands: above GOOD is green, above LOW is amber, otherwise red. */
#define BATT_PCT_GOOD  50
#define BATT_PCT_LOW   20

typedef struct {
    const char *text;
    uint32_t    color;
} batt_band_t;

static const batt_band_t s_batt_bands[] = {
    { "Good",     0x2EB872 },
    { "Low",      0xF2B33D },
    { "Critical", 0xE5484D },
};

void battery_display_update(uint32_t mv)
{
    static int last_band = -1;

    int32_t pct = ((int32_t)mv - BATT_MV_EMPTY) * 100 / (BATT_MV_FULL - BATT_MV_EMPTY);
    pct = LV_CLAMP(0, pct, 100);

    /* Only restyle when the band changes, so the screen isn't redrawn needlessly. */
    int band = (pct > BATT_PCT_GOOD) ? 0 : (pct > BATT_PCT_LOW) ? 1 : 2;
    if (band != last_band) {
        lv_color_t c = lv_color_hex(s_batt_bands[band].color);
        lv_obj_set_style_bg_color(ui_GreenLevel, c, LV_PART_INDICATOR);
        lv_obj_set_style_text_color(ui_BatteryStatus, c, LV_PART_MAIN);
        lv_label_set_text_static(ui_BatteryStatus, s_batt_bands[band].text);
        last_band = band;
    }

    lv_bar_set_value(ui_GreenLevel, pct, LV_ANIM_ON);
    lv_label_set_text_fmt(ui_BatteryPercentageValue, "%d%%", (int)pct);
    lv_label_set_text_fmt(ui_BatteryVoltageValue, "%d.%02dV",
                          (int)(mv / 1000), (int)((mv % 1000) / 10));
}

/* Set to 0 once a real ADC reading calls battery_display_update(). */
#define BATTERY_SIMULATION  1

#if BATTERY_SIMULATION
#define BATT_SIM_STEP_MV    10U   /* change per tick                       */
#define BATT_SIM_PERIOD_MS  100U  /* tick period: 3.3V->4.2V takes ~9 s    */

/* Sweeps the battery voltage from empty to full and back again, forever. */
static void battery_sim_timer_cb(lv_timer_t *timer)
{
    static uint32_t mv = BATT_MV_EMPTY;
    static bool rising = true;
    (void)timer;

    if (rising) {
        mv += BATT_SIM_STEP_MV;
        if (mv >= BATT_MV_FULL) {
            mv = BATT_MV_FULL;
            rising = false;
        }
    } else {
        mv -= BATT_SIM_STEP_MV;
        if (mv <= BATT_MV_EMPTY) {
            mv = BATT_MV_EMPTY;
            rising = true;
        }
    }

    battery_display_update(mv);
}
#endif

/* Heartbeat: toggles the board LED (P3_14) twice a second from an LVGL timer,
 * so a blinking LED means the LVGL main loop is alive. */
static void heartbeat_timer_cb(lv_timer_t *timer)
{
    (void)timer;
    GPIO_PortToggle(BOARD_INITPINS_Led_GPIO, BOARD_INITPINS_Led_GPIO_PIN_MASK);
}

/*
 * @brief   Application entry point.
 */
int main(void) {

    /* Init board hardware. */
    BOARD_InitBootPins();
    BOARD_InitBootClocks();
    BOARD_InitBootPeripherals();
#ifndef BOARD_INIT_DEBUG_CONSOLE_PERIPHERAL
    /* Init FSL debug console. */
    BOARD_InitDebugConsole();
#endif

    /* 1 ms SysTick: LVGL tick + delays */
    lv_port_tick_init();

    /* LVGL core, ST7789 display driver, then the SquareLine Studio UI */
    lv_init();
    lv_port_disp_init();
    ui_init();

    lv_timer_create(heartbeat_timer_cb, 500, NULL);

#if BATTERY_SIMULATION
    battery_display_update(BATT_MV_EMPTY);   /* start at 0% so bar and labels agree */
    lv_timer_create(battery_sim_timer_cb, BATT_SIM_PERIOD_MS, NULL);
#endif

    while(1) {
        /* Runs LVGL's timers/rendering; returns the ms until it needs to run again */
        uint32_t wait_ms = lv_timer_handler();
        if (wait_ms > 5U) {
            wait_ms = 5U;
        }
        if (wait_ms > 0U) {
            lv_port_delay_ms(wait_ms);
        }
    }
    return 0 ;
}
