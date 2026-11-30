// Dreo heater remote on the M5Stack Cardputer ADV.
//
// The screen shows the seven buttons of the Dreo remote. Each one has a key
// on the Cardputer's keyboard:
//
//   Enter       POWER
//   ; (up)      TEMP +
//   . (down)    TEMP -
//   m           MODE
//   t           TIMER
//   s           MUTE
//   r           LIGHTS (turns the heater's lights off)
//
// A key sends that button's code from the Cardputer's IR LED (GPIO 44), the
// same signal the heater's own remote sends.
//
// The codes come from the Flipper Zero IR database
// (Lucaslhm/Flipper-IRDB, Heaters/Dreo). POWER was confirmed on a Dreo
// Atom 316 on 2026-11-30.

#define DISABLE_CODE_FOR_RECEIVER  // we only send, never receive
#define SEND_PWM_BY_TIMER          // the ESP32 makes the 38 kHz carrier in hardware

#include <M5Cardputer.h>
#include <IRremote.hpp>

const int IR_PIN = 44;        // the Cardputer's IR LED
const int CARRIER_KHZ = 38;   // the remote's carrier frequency

// ---------------------------------------------------------------------------
// The signals, one frame per button, copied from the captured remote.
//
// The numbers alternate: LED on for N microseconds, LED off for N microseconds.
// A long "on" then a short "off" is a 1 bit. A short "on" then a long "off" is
// a 0 bit. Every frame is 12 bits, 23 numbers: the last bit has no "off",
// because the pause after the frame takes its place.
//
// Every code starts 1101 1000; the last 4 bits pick the button.
// ---------------------------------------------------------------------------

const int FRAME_LENGTH = 23;

// POWER: 0xD81
//                              1          1          0          1          1          0
const uint16_t POWER_FRAME[] = {1293, 390, 1295, 392, 449, 1225, 1293, 390, 1295, 391, 450, 1224,
//                              0          0          0          0          0          1
                                449, 1225, 448, 1224, 450, 1226, 447, 1226, 447, 1225, 1293};

// TEMP_UP: 0xD82
//                                1          1          0          1          1          0
const uint16_t TEMP_UP_FRAME[] = {1303, 405, 1278, 406, 435, 1237, 1276, 407, 1275, 409, 432, 1240,
//                                0          0          0          0          1          0
                                  432, 1265, 407, 1265, 407, 1291, 381, 1290, 1223, 409, 432};

// TEMP_DOWN: 0xD92
//                                  1          1          0          1          1          0
const uint16_t TEMP_DOWN_FRAME[] = {1302, 406, 1276, 408, 433, 1239, 1274, 410, 1273, 411, 440, 1232,
//                                  0          1          0          0          1          0
                                    440, 1258, 1255, 403, 438, 1234, 438, 1260, 1253, 404, 437};

// MODE: 0xD84
//                             1          1          0          1          1          0
const uint16_t MODE_FRAME[] = {1306, 403, 1279, 404, 437, 1235, 1278, 405, 1278, 406, 435, 1238,
//                             0          0          0          1          0          0
                               434, 1211, 461, 1210, 462, 1236, 1277, 405, 436, 1236, 436};

// TIMER: 0xD88
//                              1          1          0          1          1          0
const uint16_t TIMER_FRAME[] = {1303, 380, 1302, 407, 434, 1238, 1275, 408, 1274, 410, 441, 1230,
//                              0          0          1          0          0          0
                                442, 1256, 405, 1266, 1247, 411, 440, 1231, 441, 1257, 415};

// MUTE: 0xDA0
//                             1          1          0          1          1          0
const uint16_t MUTE_FRAME[] = {1300, 406, 1276, 407, 434, 1215, 1298, 408, 1274, 410, 441, 1207,
//                             1          0          0          0          0          0
                               1296, 411, 440, 1208, 464, 1208, 463, 1208, 464, 1208, 464};

// LIGHTS: 0xD90. This button turns the heater's lights off.
//                               1          1          0          1          1          0
const uint16_t LIGHTS_FRAME[] = {1296, 411, 1271, 412, 439, 1233, 1280, 404, 1279, 405, 436, 1236,
//                               0          1          0          0          0          0
                                 436, 1236, 1277, 405, 436, 1236, 436, 1236, 436, 1235, 437};

// The real remote repeats the frame while the button is down.
// Sending it 4 times with an 8 ms pause matches a short press.
const int FRAMES_PER_PRESS = 4;
const int PAUSE_BETWEEN_FRAMES_MS = 8;

// ---------------------------------------------------------------------------
// The screen: 240 x 135 pixels, a grid of 3 columns and 3 rows.
//
//   POWER    MODE     TIMER
//   TEMP +   TEMP -   MUTE
//   LIGHTS   (what was sent last)
// ---------------------------------------------------------------------------

const int CELL_W = 76;
const int CELL_H = 38;
const int COLUMN_X[] = {4, 82, 160};
const int ROW_Y[] = {4, 46, 88};

String lastSent = "";

// Draws one button. A pressed button is white; otherwise POWER is red and
// the rest are dark grey.
void drawButton(int column, int row, const char* name, const char* key, bool isPower, bool pressed) {
    int x = COLUMN_X[column];
    int y = ROW_Y[row];

    uint16_t fillColor = DARKGREY;
    uint16_t nameColor = WHITE;
    uint16_t keyColor = LIGHTGREY;
    if (isPower) {
        fillColor = RED;
    }
    if (pressed) {
        fillColor = WHITE;
        nameColor = BLACK;
        keyColor = BLACK;
    }

    M5Cardputer.Display.fillRoundRect(x, y, CELL_W, CELL_H, 8, fillColor);

    M5Cardputer.Display.setTextDatum(middle_center);
    M5Cardputer.Display.setTextColor(nameColor);
    M5Cardputer.Display.setFont(&fonts::FreeSans9pt7b);
    M5Cardputer.Display.drawString(name, x + CELL_W / 2, y + 14);

    M5Cardputer.Display.setTextColor(keyColor);
    M5Cardputer.Display.setFont(&fonts::Font0);
    M5Cardputer.Display.drawString(key, x + CELL_W / 2, y + 30);
}

// The space right of LIGHTS says which button was sent last.
void drawStatus() {
    int x = COLUMN_X[1];
    int y = ROW_Y[2];
    int width = COLUMN_X[2] + CELL_W - x;

    M5Cardputer.Display.fillRect(x, y, width, CELL_H, BLACK);
    M5Cardputer.Display.setTextDatum(middle_center);
    M5Cardputer.Display.setTextColor(LIGHTGREY);
    M5Cardputer.Display.setFont(&fonts::FreeSans9pt7b);
    if (lastSent == "") {
        M5Cardputer.Display.drawString("Dreo heater", x + width / 2, y + CELL_H / 2);
    } else {
        M5Cardputer.Display.drawString("Sent " + lastSent, x + width / 2, y + CELL_H / 2);
    }
}

void drawAllButtons() {
    M5Cardputer.Display.fillScreen(BLACK);
    drawButton(0, 0, "POWER", "Enter", true, false);
    drawButton(1, 0, "MODE", "m", false, false);
    drawButton(2, 0, "TIMER", "t", false, false);
    drawButton(0, 1, "TEMP +", "; (up)", false, false);
    drawButton(1, 1, "TEMP -", ". (down)", false, false);
    drawButton(2, 1, "MUTE", "s", false, false);
    drawButton(0, 2, "LIGHTS", "r", false, false);
    drawStatus();
}

// Sends one button press: the frame 4 times, 8 ms apart.
void sendFrame(const uint16_t frame[]) {
    for (int i = 0; i < FRAMES_PER_PRESS; i++) {
        IrSender.sendRaw(frame, FRAME_LENGTH, CARRIER_KHZ);
        delay(PAUSE_BETWEEN_FRAMES_MS);
    }
}

// Lights the button, sends its frame, then puts the button back.
void pressButton(int column, int row, const char* name, const char* key, bool isPower, const uint16_t frame[]) {
    drawButton(column, row, name, key, isPower, true);
    sendFrame(frame);
    Serial.printf("[Dreo] Sent %s\n", name);
    delay(150);  // keep the button white long enough to see
    drawButton(column, row, name, key, isPower, false);
    lastSent = name;
    drawStatus();
}

void setup() {
    Serial.begin(115200);

    auto cfg = M5.config();
    M5Cardputer.begin(cfg, true);  // true = start the keyboard too
    // M5GFX 0.3.0 gives the Cardputer ADV panel a rotation offset of 1, so
    // rotation 0 is the 240 x 135 landscape screen with the keyboard below it.
    // Older M5Stack examples call setRotation(1), which is portrait here.
    M5Cardputer.Display.setRotation(0);

    IrSender.begin(DISABLE_LED_FEEDBACK);
    IrSender.setSendPin(IR_PIN);

    drawAllButtons();
    Serial.println("[Dreo] Ready.");
}

void loop() {
    M5Cardputer.update();

    if (M5Cardputer.Keyboard.isChange() && M5Cardputer.Keyboard.isPressed()) {
        Keyboard_Class::KeysState keys = M5Cardputer.Keyboard.keysState();

        if (keys.enter) {
            pressButton(0, 0, "POWER", "Enter", true, POWER_FRAME);
        }

        // keys.word holds the character keys that are down right now
        for (char c : keys.word) {
            if (c == 'm') {
                pressButton(1, 0, "MODE", "m", false, MODE_FRAME);
            }
            if (c == 't') {
                pressButton(2, 0, "TIMER", "t", false, TIMER_FRAME);
            }
            if (c == ';') {
                pressButton(0, 1, "TEMP +", "; (up)", false, TEMP_UP_FRAME);
            }
            if (c == '.') {
                pressButton(1, 1, "TEMP -", ". (down)", false, TEMP_DOWN_FRAME);
            }
            if (c == 's') {
                pressButton(2, 1, "MUTE", "s", false, MUTE_FRAME);
            }
            if (c == 'r') {
                pressButton(0, 2, "LIGHTS", "r", false, LIGHTS_FRAME);
            }
        }
    }

    delay(10);
}
