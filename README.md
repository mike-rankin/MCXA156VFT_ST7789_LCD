# MCXA156VFT_ST7789_LCD

An animated LiPo battery gauge for the NXP **MCXA156VFT** (Arm Cortex-M33), drawn with **LVGL 9.6** on a 1.69" 280x240 **ST7789** SPI display.

The screen shows a battery that fills and drains, with the charge percentage, the voltage and a colour-coded status.

<img src="images/battery_display.jpg" alt="Battery gauge on the ST7789 display showing 91% charge and 4.12 V, on an NXP MCXA156VFT dev board" width="360">

> **Note:** the voltage is currently simulated. The demo sweeps from 3.30 V to 4.20 V and back; it does not read a real battery yet. See [Using a real battery reading](#using-a-real-battery-reading).

## What it does

- Sweeps the voltage in 10 mV steps every 100 ms, about 9 seconds in each direction, forever
- Converts voltage to charge linearly: 3.30 V = 0 %, 4.20 V = 100 %
- Changes the bar and status text with the charge level:

| Charge | Status | Colour |
|---|---|---|
| Above 50 % | Good | Green |
| 21 to 50 % | Low | Amber |
| 20 % and below | Critical | Red |

- Toggles the board LED every 500 ms from an LVGL timer, so a blinking LED means the main loop is running

## Hardware

- NXP MCXA156VFT, running at 96 MHz from the internal FRO
- 1.69" ST7789 display, 240x280, used in landscape (280x240, RGB565)
- A debug probe, such as the NXP MCU-Link

### Pin connections

| Function | MCU pin | Package pin | Notes |
|---|---|---|---|
| LCD MOSI (SDA) | P1_0 | 45 | LPSPI0_SDO |
| LCD SCK (SCL) | P1_1 | 46 | LPSPI0_SCK |
| LCD CS | P1_3 | 48 | GPIO, active low |
| LCD DC | P3_10 | 32 | GPIO, low = command, high = data |
| LCD RST | P3_9 | 33 | GPIO, active low |
| LCD backlight | P2_1 | 11 | GPIO, high = on |
| LED | P3_14 | 28 | Heartbeat |

The display runs at a requested SPI clock of 20 MHz. If you see glitches, lower `LCD_SPI_BAUDRATE` in `lv_port_disp.h`.

## Build and run

The project is for **MCUXpresso IDE** and was created with SDK `SDK_2.x_MCXA154` version 26.06.00. The driver and LVGL sources it uses are included.

1. Clone this repository.
2. In MCUXpresso IDE, choose **File > Import > General > Existing Projects into Workspace**.
3. Select the `Code` folder as the root directory and finish the import. The project appears as `MCXA156VFT_LVGL_Display`.
4. Build the project.
5. Connect the debug probe and start a debug session. The IDE creates the launch configuration the first time.

## Using a real battery reading

In `Code/source/MCXA156VFT_LVGL_Display.c`:

1. Set `BATTERY_SIMULATION` to `0`.
2. Measure the battery voltage with the ADC. A LiPo cell reaches 4.2 V, so scale it down to the ADC's input range, for example with a resistor divider.
3. Pass the battery voltage in millivolts to the display from the main loop or an LVGL timer, not from an interrupt:

```c
battery_display_update(3850);   /* 3.85 V */
```

`BATT_MV_EMPTY`, `BATT_MV_FULL`, `BATT_PCT_GOOD` and `BATT_PCT_LOW` at the top of the file set the voltage range and colour thresholds. A real LiPo does not discharge linearly, so treat the percentage as approximate.

## Project layout

| Path | Contents |
|---|---|
| `Code/source/` | Application and the LVGL display port (`lv_port_disp.c`) |
| `Code/ui/` | Screen exported from SquareLine Studio 1.6.3 |
| `Code/lvgl/` | LVGL 9.6.0 library |
| `Code/lv_conf.h` | LVGL configuration (48 KB heap, Montserrat 14 and 24 fonts) |
| `Code/board/` | Pin, clock and board setup |
| `Code/MCXA156VFT_LVGL_Display.mex` | MCUXpresso Config Tools project |
| `Code/drivers/`, `device/`, `CMSIS/`, `component/`, `startup/`, `utilities/` | NXP SDK and startup code |

LVGL renders in 40-line strips (a 22.4 KB buffer), which are sent to the display with blocking SPI transfers.

## Third-party code

- LVGL: MIT licence, see `Code/lvgl/LICENCE.txt`
- NXP SDK files: see the licence header in each file
