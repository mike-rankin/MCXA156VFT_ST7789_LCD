/*
 * lv_port_disp.h
 *
 * LVGL 9.6 display port for the 1.69" 280x240 ST7789 panel on LPSPI0
 * (MCXA156VFT). Also provides the 1 ms LVGL tick from SysTick.
 */
#ifndef LV_PORT_DISP_H_
#define LV_PORT_DISP_H_

#include <stdint.h>

/* ---- Panel geometry (same panel/orientation as the MCXA154 sensor board) -- */
#define LCD_HOR_RES   280
#define LCD_VER_RES   240
#define LCD_ROTATION  1        /* 0..3; 1 and 3 are the two landscape orientations */
#define LCD_X_SHIFT   20       /* RAM offset of the 240x280 glass in landscape     */
#define LCD_Y_SHIFT   0

/* SPI clock for the panel. Back off (e.g. 10000000U) if you see glitches. */
#define LCD_SPI_BAUDRATE 20000000U

/* Starts the 1 ms SysTick used for lv_tick and delays.
 * Call after BOARD_InitBootClocks() and before lv_init(). */
void lv_port_tick_init(void);

/* Milliseconds since lv_port_tick_init(). */
uint32_t lv_port_millis(void);

/* Blocking delay based on the SysTick counter. */
void lv_port_delay_ms(uint32_t ms);

/* Initializes LPSPI0 + the ST7789, turns the backlight on and registers the
 * display with LVGL. Call after lv_init(). */
void lv_port_disp_init(void);

#endif /* LV_PORT_DISP_H_ */
