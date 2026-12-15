/*
 * lv_port_disp.c
 *
 * LVGL 9.6 display port: ST7789 (280x240, RGB565) on LPSPI0, MCXA156VFT.
 * Panel init sequence, rotation and offsets are taken from the working
 * st7789_lpspi.c driver in MCXA154VFT_ST7789_Sensor_Board.
 *
 * Pins (see board/pin_mux.c):
 *   P1_0  LPSPI0_SDO (MOSI)      P1_3  LCD_CS  (GPIO)
 *   P1_1  LPSPI0_SCK             P3_10 LCD_DC  (GPIO)
 *   P2_1  LCD_BL (GPIO, high=on) P3_9  LCD_RST (GPIO)
 */
#include "lv_port_disp.h"

#include "lvgl/lvgl.h"

#include "fsl_common.h"
#include "fsl_clock.h"
#include "fsl_gpio.h"
#include "fsl_lpspi.h"
#include "pin_mux.h"

/* ---- Pin assignments (must match board/pin_mux.c) ------------------------ */
#define LCD_CS_GPIO   GPIO1
#define LCD_CS_PIN    3U
#define LCD_DC_GPIO   GPIO3
#define LCD_DC_PIN    10U
#define LCD_RST_GPIO  GPIO3
#define LCD_RST_PIN   9U
#define LCD_BL_GPIO   BOARD_INITPINS_LCD_BL_GPIO
#define LCD_BL_PIN    BOARD_INITPINS_LCD_BL_GPIO_PIN

#define LCD_LPSPI     LPSPI0

#define LCD_CS_LOW()    GPIO_PinWrite(LCD_CS_GPIO, LCD_CS_PIN, 0U)
#define LCD_CS_HIGH()   GPIO_PinWrite(LCD_CS_GPIO, LCD_CS_PIN, 1U)
#define LCD_DC_LOW()    GPIO_PinWrite(LCD_DC_GPIO, LCD_DC_PIN, 0U)   /* command */
#define LCD_DC_HIGH()   GPIO_PinWrite(LCD_DC_GPIO, LCD_DC_PIN, 1U)   /* data    */
#define LCD_RST_LOW()   GPIO_PinWrite(LCD_RST_GPIO, LCD_RST_PIN, 0U)
#define LCD_RST_HIGH()  GPIO_PinWrite(LCD_RST_GPIO, LCD_RST_PIN, 1U)

/* ---- ST7789 commands ------------------------------------------------------ */
#define ST7789_SLPOUT  0x11
#define ST7789_NORON   0x13
#define ST7789_INVON   0x21
#define ST7789_DISPON  0x29
#define ST7789_CASET   0x2A
#define ST7789_RASET   0x2B
#define ST7789_RAMWR   0x2C
#define ST7789_MADCTL  0x36
#define ST7789_COLMOD  0x3A

#define ST7789_MADCTL_MY  0x80
#define ST7789_MADCTL_MX  0x40
#define ST7789_MADCTL_MV  0x20

/* ---- LVGL draw buffer ------------------------------------------------------
 * Partial rendering: LVGL draws the screen in strips of DRAW_BUF_LINES lines
 * and flushes each strip over SPI. 40 lines x 280 px x 2 bytes = 22.4 KB. */
#define DRAW_BUF_LINES  40
#define DRAW_BUF_SIZE   (LCD_HOR_RES * DRAW_BUF_LINES * 2)

static uint8_t s_drawBuf[DRAW_BUF_SIZE] __attribute__((aligned(4)));

/* ---- 1 ms tick ------------------------------------------------------------ */
static volatile uint32_t s_ms;

void SysTick_Handler(void)
{
    s_ms++;
}

uint32_t lv_port_millis(void)
{
    return s_ms;
}

void lv_port_delay_ms(uint32_t ms)
{
    uint32_t start = s_ms;
    while ((uint32_t)(s_ms - start) < ms)
    {
        __WFI(); /* sleep until the next interrupt (SysTick at the latest) */
    }
}

void lv_port_tick_init(void)
{
    (void)SysTick_Config(SystemCoreClock / 1000U);
}

/* ---- Low level SPI -------------------------------------------------------- */
static void lcd_spi_write(const uint8_t *data, size_t len)
{
    lpspi_transfer_t transfer = {0};
    transfer.txData      = (uint8_t *)(uintptr_t)data;
    transfer.rxData      = NULL;
    transfer.dataSize    = len;
    transfer.configFlags = kLPSPI_MasterPcs0 | kLPSPI_MasterPcsContinuous;

    (void)LPSPI_MasterTransferBlocking(LCD_LPSPI, &transfer);
}

static void lcd_write_cmd(uint8_t cmd)
{
    LCD_CS_LOW();
    LCD_DC_LOW();
    lcd_spi_write(&cmd, 1U);
    LCD_CS_HIGH();
}

static void lcd_write_data(const uint8_t *buf, size_t len)
{
    LCD_CS_LOW();
    LCD_DC_HIGH();
    lcd_spi_write(buf, len);
    LCD_CS_HIGH();
}

static void lcd_write_cmd_data(uint8_t cmd, const uint8_t *buf, size_t len)
{
    lcd_write_cmd(cmd);
    lcd_write_data(buf, len);
}

static void lcd_write_cmd_data8(uint8_t cmd, uint8_t data)
{
    lcd_write_cmd_data(cmd, &data, 1U);
}

static void lcd_set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
    uint16_t xs = x0 + LCD_X_SHIFT, xe = x1 + LCD_X_SHIFT;
    uint16_t ys = y0 + LCD_Y_SHIFT, ye = y1 + LCD_Y_SHIFT;

    uint8_t col[4] = {(uint8_t)(xs >> 8), (uint8_t)xs, (uint8_t)(xe >> 8), (uint8_t)xe};
    uint8_t row[4] = {(uint8_t)(ys >> 8), (uint8_t)ys, (uint8_t)(ye >> 8), (uint8_t)ye};

    lcd_write_cmd_data(ST7789_CASET, col, sizeof(col));
    lcd_write_cmd_data(ST7789_RASET, row, sizeof(row));
    lcd_write_cmd(ST7789_RAMWR);
}

static void lcd_set_rotation(uint8_t rotation)
{
    uint8_t madctl;
    switch (rotation)
    {
        case 0:  madctl = ST7789_MADCTL_MX | ST7789_MADCTL_MY; break;
        case 1:  madctl = ST7789_MADCTL_MY | ST7789_MADCTL_MV; break;
        case 2:  madctl = 0x00; break;
        default: madctl = ST7789_MADCTL_MX | ST7789_MADCTL_MV; break;
    }
    lcd_write_cmd_data8(ST7789_MADCTL, madctl);
}

/* ---- Peripheral bring-up -------------------------------------------------- */
static void lcd_gpio_init(void)
{
    gpio_pin_config_t outHigh = {.pinDirection = kGPIO_DigitalOutput, .outputLogic = 1U};
    gpio_pin_config_t outLow  = {.pinDirection = kGPIO_DigitalOutput, .outputLogic = 0U};

    /* pin_mux.c muxes CS/DC/RST as GPIO but does not give them a direction,
     * and does not enable the GPIO1 clock gate that LCD_CS (P1_3) needs. */
    CLOCK_EnableClock(kCLOCK_GateGPIO1);
    CLOCK_EnableClock(kCLOCK_GateGPIO2);
    CLOCK_EnableClock(kCLOCK_GateGPIO3);

    GPIO_PinInit(LCD_CS_GPIO, LCD_CS_PIN, &outHigh);
    GPIO_PinInit(LCD_DC_GPIO, LCD_DC_PIN, &outHigh);
    GPIO_PinInit(LCD_RST_GPIO, LCD_RST_PIN, &outHigh);
    GPIO_PinInit(LCD_BL_GPIO, LCD_BL_PIN, &outLow); /* backlight off until the panel is cleared */
}

static void lcd_lpspi_init(void)
{
    /* pin_mux.c releases LPSPI0 from reset but does not clock it.
     * FRO_HF_DIV is 96 MHz in the BOARD_BootClockFRO96M() configuration. */
    CLOCK_SetClockDiv(kCLOCK_DivLPSPI0, 1U);
    CLOCK_AttachClk(kFRO_HF_DIV_to_LPSPI0);
    CLOCK_EnableClock(kCLOCK_GateLPSPI0);

    lpspi_master_config_t cfg;
    LPSPI_MasterGetDefaultConfig(&cfg);
    cfg.baudRate     = LCD_SPI_BAUDRATE;
    cfg.bitsPerFrame = 8U;
    cfg.cpol         = kLPSPI_ClockPolarityActiveHigh;
    cfg.cpha         = kLPSPI_ClockPhaseFirstEdge;
    cfg.direction    = kLPSPI_MsbFirst;
    cfg.pinCfg       = kLPSPI_SdiInSdoOut;
    cfg.whichPcs     = kLPSPI_Pcs0; /* bookkeeping only: CS is driven as a GPIO */

    LPSPI_MasterInit(LCD_LPSPI, &cfg, CLOCK_GetLpspiClkFreq(0U));
}

static void lcd_fill_black(void)
{
    /* s_drawBuf is still all zeros (black) here, before LVGL uses it. */
    lcd_set_window(0, 0, LCD_HOR_RES - 1, LCD_VER_RES - 1);
    LCD_CS_LOW();
    LCD_DC_HIGH();
    for (uint32_t y = 0; y < LCD_VER_RES; y++)
    {
        lcd_spi_write(s_drawBuf, (size_t)LCD_HOR_RES * 2U);
    }
    LCD_CS_HIGH();
}

static void lcd_panel_init(void)
{
    /* Hardware reset */
    LCD_RST_HIGH();
    lv_port_delay_ms(25);
    LCD_RST_LOW();
    lv_port_delay_ms(25);
    LCD_RST_HIGH();
    lv_port_delay_ms(120);

    lcd_write_cmd(ST7789_SLPOUT);
    lv_port_delay_ms(120);

    lcd_write_cmd_data8(ST7789_COLMOD, 0x55); /* 16 bit/pixel */

    {
        static const uint8_t d[] = {0x0C, 0x0C, 0x00, 0x33, 0x33};
        lcd_write_cmd_data(0xB2, d, sizeof(d)); /* Porch control */
    }

    lcd_set_rotation(LCD_ROTATION);

    lcd_write_cmd_data8(0xB7, 0x35); /* Gate control */
    lcd_write_cmd_data8(0xBB, 0x19); /* VCOM setting */
    lcd_write_cmd_data8(0xC0, 0x2C); /* LCM control */
    lcd_write_cmd_data8(0xC2, 0x01); /* VDV/VRH command enable */
    lcd_write_cmd_data8(0xC3, 0x12); /* VRH set */
    lcd_write_cmd_data8(0xC4, 0x20); /* VDV set */
    lcd_write_cmd_data8(0xC6, 0x0F); /* Frame rate control, 60 Hz */
    {
        static const uint8_t d[] = {0xA4, 0xA1};
        lcd_write_cmd_data(0xD0, d, sizeof(d)); /* Power control */
    }
    {
        static const uint8_t d[] = {0xD0, 0x04, 0x0D, 0x11, 0x13, 0x2B, 0x3F, 0x54, 0x4C, 0x18, 0x0D, 0x0B, 0x1F, 0x23};
        lcd_write_cmd_data(0xE0, d, sizeof(d)); /* Positive gamma */
    }
    {
        static const uint8_t d[] = {0xD0, 0x04, 0x0C, 0x11, 0x13, 0x2C, 0x3F, 0x44, 0x51, 0x2F, 0x1F, 0x1F, 0x20, 0x23};
        lcd_write_cmd_data(0xE1, d, sizeof(d)); /* Negative gamma */
    }

    lcd_write_cmd(ST7789_INVON); /* IPS panel: inversion on */
    lcd_write_cmd(ST7789_NORON);

    lcd_fill_black();

    lcd_write_cmd(ST7789_DISPON);
    lv_port_delay_ms(20);
}

/* ---- LVGL glue ------------------------------------------------------------ */
static void lcd_flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map)
{
    uint32_t w = (uint32_t)lv_area_get_width(area);
    uint32_t h = (uint32_t)lv_area_get_height(area);

    /* LVGL renders little-endian RGB565; the ST7789 wants the high byte first. */
    lv_draw_rgb565_swap(px_map, w * h);

    lcd_set_window((uint16_t)area->x1, (uint16_t)area->y1, (uint16_t)area->x2, (uint16_t)area->y2);
    lcd_write_data(px_map, (size_t)w * h * 2U);

    lv_display_flush_ready(disp);
}

void lv_port_disp_init(void)
{
    lcd_gpio_init();
    lcd_lpspi_init();
    lcd_panel_init();

    GPIO_PinWrite(LCD_BL_GPIO, LCD_BL_PIN, 1U); /* backlight on */

    lv_tick_set_cb(lv_port_millis);
    lv_delay_set_cb(lv_port_delay_ms);

    lv_display_t *disp = lv_display_create(LCD_HOR_RES, LCD_VER_RES);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
    lv_display_set_flush_cb(disp, lcd_flush_cb);
    lv_display_set_buffers(disp, s_drawBuf, NULL, sizeof(s_drawBuf), LV_DISPLAY_RENDER_MODE_PARTIAL);
}
