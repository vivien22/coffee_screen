/*
  PinsXiao.h: the wiring of the target board, a Seeed XIAO ESP32-S3 Plus on its carrier (env xiao_s3). Included by Pins.h.
  Source: hardware/board/docs/carrier_spec.md of the repository esp32_coffee_screen, "Pins (XIAO + AW9523)"; the same numbers as
  hardware/board/test/src/pins.h there, checked against the nets of the ordered boards (2026-12-28).
*/

#pragma once

// ---------- GPIO of the ESP32 ----------
#define PIN_LEVEL_TRIG    1
#define PIN_LEVEL_ECHO    2
#define PIN_EXPANDER_INT  3     // open drain of the AW9523, active low
#define PIN_ENCODER_GA    4
#define PIN_ENCODER_GB    5
#define PIN_PUMP_RELAY    6     // the three SSRs: high = on; the pull-downs of the board keep them off while the pins float
#define PIN_HEATER_RELAY  7
#define PIN_VALVE_RELAY   8
#define PIN_TFT_DC        9
#define PIN_TFT_BL        10
#define PIN_SPI_MOSI      11
#define PIN_SPI_SCK       12
#define PIN_SPI_MISO      13
#define PIN_MAX31865_CS   38
#define PIN_FLOW_OUT      39    // the flow inputs have their pull-ups and dividers on the boards: NO internal pull-up
#define PIN_I2C_SDA       40
#define PIN_I2C_SCL       41
#define PIN_TFT_CS        42
#define PIN_TFT_RST       43
#define PIN_FLOW_IN       44

// ---------- The clock of the screen on the SPI bus ----------
// 20 MHz for the first start (decided by the owner 2026-12-29): the ribbon of the screen is 20 cm long, and carrier_spec.md advises 20 to 27 MHz to begin
// with. A dirty image would send the search for a fault elsewhere. The library would take 40 MHz by itself.
// The chip divides 80 MHz by a whole number and takes the clock at or under the one asked: 20, 26.67 (asked as 27) and 40 MHz are the steps to try, nothing
// between them. To raise it: this value, or a trial without touching it, by the environment variable PLATFORMIO_BUILD_FLAGS=-DTFT_SPI_HZ=40000000UL.
// The probe on the same bus is not concerned: each of its transactions has its own clock (MAX31865_SPI_HZ, 1 MHz) and mode (1).
#ifndef TFT_SPI_HZ
#define TFT_SPI_HZ        20000000UL
#endif

// ---------- How the water level sensor is wired ----------
// 0: Trig / Echo, on J11 "LEVEL" (the module as it is sold). 1: I2C, on J10 "I2C", with 10 k soldered on the pin 7 of its RCWL-9610.
// Not detected: a module left in Trig / Echo on J10 holds SDA at 0, and the buttons, the dimmer and the pressure are lost with the bus.
// A trial without touching this value: PLATFORMIO_BUILD_FLAGS=-DLEVEL_SENSOR_I2C=1.
#ifndef LEVEL_SENSOR_I2C
#define LEVEL_SENSOR_I2C  0
#endif

// ---------- Contacts on the AW9523 expander: bit numbers (P0_0 = 0), read by platform/Contacts.h only. Closed = low ----------
#define PIN_START_BUTTON  0
#define PIN_SELECT_BUTTON 1
#define PIN_STEAM_SWITCH  2
#define PIN_MACHINE_ON    3     // the ON/OFF switch of the machine, closed = on (platformMachineOff())

// ---------- The I2C bus, 100 kHz (the dimmer takes no more) ----------
#define I2C_ADDRESS_ADC       0x48   // ADS1115: A0 = pressure, A1 = the 5 V rail, the same divider on both
#define I2C_ADDRESS_DIMMER    0x50
#define I2C_ADDRESS_WATER_LEVEL 0x57 // with LEVEL_SENSOR_I2C only
#define I2C_ADDRESS_EXPANDER  0x58   // AW9523
