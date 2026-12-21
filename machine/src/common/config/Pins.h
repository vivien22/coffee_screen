/*
  Pins.h: the wiring of the board (Arduino Nano R4). Included by Config.h.
*/

#pragma once

// ---------- Pins ----------
#define PIN_ENCODER_GA    3     // interrupt pins: D2 and D3 on Nano (Ga on D3, Gb on D2)
#define PIN_ENCODER_GB    2
#define PIN_TFT_CS        10
#define PIN_TFT_DC        7
#define PIN_TFT_RST       8
#define PIN_TFT_BL        9     // backlight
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
// Reserved, not read yet: an ultrasonic sensor (HC-SR04P) for the water level of the tank, in its one wire mode (Trig and Echo
// on the same pin). A4 gets no interrupt (see above): the echo will have to be timed by waiting for it, with a short timeout.
#define PIN_WATER_LEVEL   A4
// The two position switch of the steaming mode (see DEFAULT_STEAMING_TEMPERATURE in Tuning.h). A6: free, and it leaves A4 / A5 (Wire) alone.
#define PIN_STEAM_SWITCH  A6
// D1 (SDA) and D0 (SCL): the hardware I2C of the pump dimmer (DimmerLink, see platform/DimmerBus.h, drivers/PumpDimmer.h and "The pump dimmer" in
// docs/DOCUMENTATION.md); the pump SSR (PIN_PUMP_RELAY) is after it, between its OUT and the pump
