// Dreo heater remote on the M5Stack Cardputer ADV.
//
// The screen shows one POWER button. Pressing Enter on the keyboard sends
// the Dreo power code from the Cardputer's IR LED (GPIO 44), the same
// signal the heater's own remote sends.
//
// The code comes from the Flipper Zero IR database
// (Lucaslhm/Flipper-IRDB, Heaters/Dreo). Both Dreo files there decode to
// the same 12-bit codes; power is 0xD81 (binary 1101 1000 0001).

#define DISABLE_CODE_FOR_RECEIVER  // we only send, never receive
#define SEND_PWM_BY_TIMER          // the ESP32 makes the 38 kHz carrier in hardware

#include <M5Cardputer.h>
#include <IRremote.hpp>

const int IR_PIN = 44;        // the Cardputer's IR LED
const int CARRIER_KHZ = 38;   // the remote's carrier frequency

// One frame of the power button, copied from the captured remote.
// The numbers alternate: LED on for N microseconds, LED off for N microseconds.
// A long "on" then a short "off" is a 1 bit. A short "on" then a long "off" is a 0 bit.
//                              1          1          0          1          1          0
const uint16_t POWER_FRAME[] = {1293, 390, 1295, 392, 449, 1225, 1293, 390, 1295, 391, 450, 1224,
//                              0          0          0          0          0          1
                                449, 1225, 448, 1224, 450, 1226, 447, 1226, 447, 1225, 1293};
const int POWER_FRAME_LENGTH = sizeof(POWER_FRAME) / sizeof(POWER_FRAME[0]);

// The real remote repeats the frame while the button is down.
// Sending it 4 times with an 8 ms pause matches a short press.
const int FRAMES_PER_PRESS = 4;
const int PAUSE_BETWEEN_FRAMES_MS = 8;

// Where the button is drawn. The screen is 240 x 135 pixels.
const int BUTTON_X = 40;
const int BUTTON_Y = 30;
const int BUTTON_W = 160;
const int BUTTON_H = 60;

int timesSent = 0;

void drawScreen(bool buttonPressed) {
    M5Cardputer.Display.fillScreen(BLACK);

    // Title at the top
    M5Cardputer.Display.setTextDatum(top_center);
    M5Cardputer.Display.setTextColor(LIGHTGREY);
    M5Cardputer.Display.setTextFont(&fonts::FreeSans9pt7b);
    M5Cardputer.Display.drawString("Dreo heater", 120, 6);

    // The POWER button: red, or white while it is being sent
    uint16_t buttonColor = RED;
    uint16_t textColor = WHITE;
    if (buttonPressed) {
        buttonColor = WHITE;
        textColor = RED;
    }
    M5Cardputer.Display.fillRoundRect(BUTTON_X, BUTTON_Y, BUTTON_W, BUTTON_H, 14, buttonColor);
    M5Cardputer.Display.setTextDatum(middle_center);
    M5Cardputer.Display.setTextColor(textColor);
    M5Cardputer.Display.setTextFont(&fonts::FreeSansBold12pt7b);
    M5Cardputer.Display.drawString("POWER", 120, BUTTON_Y + BUTTON_H / 2);

    // Hint and counter at the bottom
    M5Cardputer.Display.setTextDatum(bottom_center);
    M5Cardputer.Display.setTextColor(LIGHTGREY);
    M5Cardputer.Display.setTextFont(&fonts::FreeSans9pt7b);
    if (timesSent == 0) {
        M5Cardputer.Display.drawString("Press Enter to send", 120, 130);
    } else {
        M5Cardputer.Display.drawString("Sent " + String(timesSent) + "x  (Enter again)", 120, 130);
    }
}

void sendPower() {
    for (int frame = 0; frame < FRAMES_PER_PRESS; frame++) {
        IrSender.sendRaw(POWER_FRAME, POWER_FRAME_LENGTH, CARRIER_KHZ);
        delay(PAUSE_BETWEEN_FRAMES_MS);
    }
}

void setup() {
    Serial.begin(115200);

    auto cfg = M5.config();
    M5Cardputer.begin(cfg, true);  // true = start the keyboard too
    M5Cardputer.Display.setRotation(1);

    IrSender.begin(DISABLE_LED_FEEDBACK);
    IrSender.setSendPin(IR_PIN);

    drawScreen(false);
    Serial.println("[Dreo] Ready. Press Enter to send POWER.");
}

void loop() {
    M5Cardputer.update();

    if (M5Cardputer.Keyboard.isChange() && M5Cardputer.Keyboard.isPressed()) {
        Keyboard_Class::KeysState keys = M5Cardputer.Keyboard.keysState();

        if (keys.enter) {
            drawScreen(true);
            sendPower();
            timesSent = timesSent + 1;
            Serial.println("[Dreo] Sent POWER (0xD81)");
            delay(150);  // keep the button white long enough to see
            drawScreen(false);
        }
    }

    delay(10);
}
