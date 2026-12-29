/*
  Pins.h: the wiring of the board (Arduino Nano R4; the ESP32-S3 has its own, PinsXiao.h). Included by Config.h.
*/

#pragma once

#ifdef BOARD_XIAO_S3
#include "PinsXiao.h"
#else

// ---------- Pins ----------
#define PIN_ENCODER_GA    3     // interrupt pins: D2 and D3 on Nano (Ga on D3, Gb on D2)
#define PIN_ENCODER_GB    2
#define PIN_TFT_CS        10
#define PIN_TFT_DC        7
#define PIN_TFT_RST       8
#define PIN_TFT_BL        9     // backlight
#define TFT_SPI_HZ        0     // the clock of the screen: 0 = the one the library takes by itself (24 MHz asked on this board)
#define PIN_HEATER_RELAY  5
#define PIN_PUMP_RELAY    4
#define PIN_VALVE_RELAY   A3
#define PIN_MAX31865_CS   6
#define PIN_START_BUTTON  A0    // the start / stop button of the extraction (see "Start / stop button" in UiConfig.h)
// The select button (momentary, to GND, internal pull-up): push = flush (at once), held LONG_PUSH_MS or double push = warm up the
// cup (a push stops either). Settings mode: a long push of the encoder enters and leaves it (SETTINGS_MODE_TIMEOUT_MS, UiConfig.h, too); there a
// turn goes to the next / previous parameter (navigation) and the select button starts / validates the edit of the one shown
// (asked by the user 2026-12-08). Polled: no interrupt.
#define PIN_SELECT_BUTTON A5
// Flow sensors: they need an external interrupt. On the Nano R4, A1 is external interrupt channel 6 and A2 channel 7 (A0 has
// none; D2 / D3, the encoder, are channels 0 / 1; keep A4 free: it shares channel 1 with D3, and A5: it shares channel 2 with
// A3, the valve relay, a plain output).
#define PIN_FLOW_IN       A1
#define PIN_FLOW_OUT      A2
// Pressure transducer (G1/4, 5 V, 0.5 to 4.5 V for 0 to 1.2 MPa), see drivers/PressureSensor.h. A7 is an analog input without
// an external interrupt.
#define PIN_PRESSURE      A7
// The two position switch of the steaming mode (see DEFAULT_STEAMING_TEMPERATURE in Tuning.h). A6: free, and it leaves A4 / A5 (Wire) alone.
#define PIN_STEAM_SWITCH  A6

// ---------- The I2C bus: D1 (SDA) and D0 (SCL), the hardware I2C of platform/I2cBus.h. Who is on it: ----------
// The pump dimmer (DimmerLink, drivers/PumpDimmer.h and "The pump dimmer" in docs/DOCUMENTATION.md); the pump SSR (PIN_PUMP_RELAY) is
// after it, between its OUT and the pump
#define I2C_ADDRESS_DIMMER       0x50
// The water level sensor of the tank (SEN-US01, optional, drivers/WaterLevel.h)
#define I2C_ADDRESS_WATER_LEVEL  0x57
#define LEVEL_SENSOR_I2C         1      // its I2C mode, the only one on this board (platform/DistanceSensor.h)

#endif   // BOARD_XIAO_S3
