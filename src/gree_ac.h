// IR frames for a Daitsu air conditioner that uses the Gree protocol, the one
// with YK1F-style remotes.
//
// Ported from encoder.py in abgagu/hass-daitsu-ir (MIT license). Timers are
// left out.
//
// An AC remote sends the whole state with every press: power, mode,
// temperature, fan, swing, light and turbo. The state is 8 bytes, sent in
// two halves of 4 bytes, each byte lowest bit first:
//
//   header        9000 on, 4500 off
//   bytes 0 to 3  32 bits
//   connector     3 bits, 0 1 0
//   gap           610 on, 20000 off
//   bytes 4 to 7  32 bits
//   end           610 on
//
// A bit is 610 microseconds on, then 610 off for a 0 or 1665 off for a 1.
//
// This file has no Arduino code, so it also compiles on a computer for tests.

#pragma once

#include <stdint.h>

namespace gree {

enum Mode : uint8_t { MODE_AUTO = 0, MODE_COOL = 1, MODE_DRY = 2, MODE_FAN = 3, MODE_HEAT = 4, MODE_COUNT = 5 };
enum Fan : uint8_t { FAN_AUTO = 0, FAN_LOW = 1, FAN_MEDIUM = 2, FAN_HIGH = 3, FAN_COUNT = 4 };

// Byte 4 holds the vane position. 0 leaves the vanes where they are, 1 swings
// them through the full range.
const uint8_t SWING_STOP = 0;
const uint8_t SWING_FULL = 1;

const int MIN_TEMP = 16;
const int MAX_TEMP = 30;
const int AUTO_TEMP = 25;  // auto mode always sends 25

struct State {
    bool power;
    uint8_t mode;  // a Mode
    int temp;      // degrees Celsius, MIN_TEMP to MAX_TEMP
    uint8_t fan;   // a Fan
    bool swing;
    bool light;    // the light on the indoor unit
    bool turbo;
};

// The AC ignores some settings in some modes: auto mode uses 25 degrees and
// dry mode uses the low fan. This returns the state with those applied.
inline State normalized(State state) {
    if (state.mode == MODE_AUTO) {
        state.temp = AUTO_TEMP;
    }
    if (state.mode == MODE_DRY) {
        state.fan = FAN_LOW;
    }
    if (state.temp < MIN_TEMP) {
        state.temp = MIN_TEMP;
    }
    if (state.temp > MAX_TEMP) {
        state.temp = MAX_TEMP;
    }
    return state;
}

// Fills bytes[8] with the state.
inline void encodeBytes(const State& input, uint8_t bytes[8]) {
    State state = normalized(input);
    uint8_t power = state.power ? 1 : 0;

    bytes[0] = (state.mode & 0x07) | (power << 3) | ((state.fan & 0x03) << 4) | ((state.swing ? 1 : 0) << 6);
    bytes[1] = (state.temp - MIN_TEMP) & 0x0F;
    bytes[2] = ((state.turbo ? 1 : 0) << 4) | ((state.light ? 1 : 0) << 5) | (power << 6);
    bytes[3] = 0x50;
    bytes[4] = state.swing ? SWING_FULL : SWING_STOP;
    bytes[5] = 0x20;
    bytes[6] = 0x00;

    // The checksum is the high half of byte 7: 10, plus the low halves of
    // bytes 0 to 3, plus the high halves of bytes 4 to 6.
    int sum = 10;
    for (int i = 0; i < 4; i++) {
        sum += bytes[i] & 0x0F;
    }
    for (int i = 4; i < 7; i++) {
        sum += bytes[i] >> 4;
    }
    bytes[7] = (sum & 0x0F) << 4;
}

const uint16_t HEADER_ON = 9000;
const uint16_t HEADER_OFF = 4500;
const uint16_t BIT_ON = 610;
const uint16_t ZERO_OFF = 610;
const uint16_t ONE_OFF = 1665;
const uint16_t GAP_OFF = 20000;

// The frame has 139 numbers: the header, 35 bits, the gap, 32 bits and the
// last "on". It ends with an "on", so the pause after it is up to the sender.
const int FRAME_LENGTH = 2 + 35 * 2 + 2 + 32 * 2 + 1;

// Fills frame[FRAME_LENGTH] with the timings for the state: LED on for N
// microseconds, off for N microseconds, and so on.
inline void encodeFrame(const State& state, uint16_t frame[FRAME_LENGTH]) {
    uint8_t bytes[8];
    encodeBytes(state, bytes);

    int n = 0;
    auto addBit = [&](int bit) {
        frame[n++] = BIT_ON;
        frame[n++] = bit ? ONE_OFF : ZERO_OFF;
    };

    frame[n++] = HEADER_ON;
    frame[n++] = HEADER_OFF;
    for (int i = 0; i < 4; i++) {
        for (int b = 0; b < 8; b++) {
            addBit((bytes[i] >> b) & 1);
        }
    }
    addBit(0);
    addBit(1);
    addBit(0);
    frame[n++] = BIT_ON;
    frame[n++] = GAP_OFF;
    for (int i = 4; i < 8; i++) {
        for (int b = 0; b < 8; b++) {
            addBit((bytes[i] >> b) & 1);
        }
    }
    frame[n++] = BIT_ON;
}

}  // namespace gree
