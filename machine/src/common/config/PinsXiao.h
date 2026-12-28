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

// ---------- Contacts on the AW9523 expander: bit numbers (P0_0 = 0), read by platform/Contacts.h only. Closed = low ----------
#define PIN_START_BUTTON  0
#define PIN_SELECT_BUTTON 1
#define PIN_STEAM_SWITCH  2
#define PIN_MACHINE_ON    3     // the ON/OFF switch of the machine, closed = on (not used yet: step 3 of the port)

// ---------- The I2C bus, 100 kHz (the dimmer takes no more) ----------
#define I2C_ADDRESS_ADC       0x48   // ADS1115: A0 = pressure, A1 = the 5 V rail, the same divider on both
#define I2C_ADDRESS_DIMMER    0x50
#define I2C_ADDRESS_EXPANDER  0x58   // AW9523
