// Finds new builds of this firmware on GitHub and saves them to the SD card.
//
// A GitHub Action builds every push to main and publishes it as a release
// named build-N, where N counts up. Each release has two files:
//
//   DreoRemote.bin   the firmware
//   version.txt      N
//
// The Cardputer reads version.txt from the newest release. If N is higher
// than its own build number, it downloads DreoRemote.bin to the SD card as
// /apps/DreoRemote.bin, the file Launcher installs from. It never writes the
// flash. Launcher keeps every app in its own slot and can't run while an app
// is running, so you install the new build from Launcher's SD menu.
//
// The check runs in its own task, so the keys, the phone page and the alarm
// keep working during a download. The loop in main.cpp reads the result with
// status().

#pragma once

#include <Arduino.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <SD.h>
#include <SPI.h>
#include <WiFi.h>

namespace updater {

const char* const VERSION_URL = "https://github.com/willtob/dreo-remote/releases/latest/download/version.txt";
const char* const FIRMWARE_URL = "https://github.com/willtob/dreo-remote/releases/download/build-%d/DreoRemote.bin";
const char* const SD_FOLDER = "/apps";
const char* const SD_PATH = "/apps/DreoRemote.bin";
const char* const SD_PART_PATH = "/apps/DreoRemote.part";

// The SD card slot of the Cardputer and the Cardputer ADV.
const int SD_SCK = 40;
const int SD_MISO = 39;
const int SD_MOSI = 14;
const int SD_CS = 12;

// Every ESP32 firmware image starts with this byte.
const uint8_t IMAGE_MAGIC = 0xE9;

enum Status {
    IDLE,         // no check yet
    CHECKING,     // reading version.txt
    DOWNLOADING,  // writing a new build to the SD card
    UP_TO_DATE,   // the newest build is the one running
    READY,        // a newer build is on the SD card
    NO_CARD,      // a newer build exists, and there is no SD card to put it on
    FAILED,       // GitHub or the SD card gave an error
};

// The root certificates that ESP-IDF builds into the firmware. They let the
// Cardputer check that it is talking to GitHub.
extern const uint8_t CERT_BUNDLE_START[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t CERT_BUNDLE_END[] asm("_binary_x509_crt_bundle_end");

// Written by the task, read by the loop. Each is one word, so a read never
// sees half a value.
volatile Status currentStatus = IDLE;
volatile int newestBuild = 0;  // N of the newest release, or 0 before the first check
volatile int cardBuild = 0;    // N of the build on the SD card, or 0 if none
volatile bool running = false;

int ownBuild = 0;  // this firmware's N, or 0 for a build made on a computer

Status status() { return currentStatus; }
int newest() { return newestBuild; }
int onCard() { return cardBuild; }
bool busy() { return running; }

// GETs a URL and follows GitHub's redirect to its file server. Returns the
// HTTP code, or a negative error from HTTPClient.
int get(HTTPClient& http, NetworkClientSecure& client, const char* url) {
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setTimeout(15000);
    http.setConnectTimeout(15000);
    if (!http.begin(client, url)) {
        return -1;
    }
    return http.GET();
}

// Reads N from version.txt, or returns 0.
int readNewestBuild(NetworkClientSecure& client) {
    HTTPClient http;
    int code = get(http, client, VERSION_URL);
    int build = 0;
    if (code == HTTP_CODE_OK) {
        build = http.getString().toInt();
    } else {
        Serial.printf("[Update] version.txt: HTTP %d\n", code);
    }
    http.end();
    return build;
}

// Downloads build N to SD_PART_PATH, then renames it to SD_PATH. A failed
// download leaves the old file in place.
Status download(NetworkClientSecure& client, int build) {
    if (!SD.exists(SD_FOLDER)) {
        SD.mkdir(SD_FOLDER);
    }
    char url[128];
    snprintf(url, sizeof(url), FIRMWARE_URL, build);

    HTTPClient http;
    int code = get(http, client, url);
    int length = http.getSize();
    if (code != HTTP_CODE_OK || length <= 0) {
        Serial.printf("[Update] DreoRemote.bin: HTTP %d, %d bytes\n", code, length);
        http.end();
        return FAILED;
    }

    File file = SD.open(SD_PART_PATH, FILE_WRITE);
    if (!file) {
        Serial.println("[Update] Can't write to the SD card");
        http.end();
        return FAILED;
    }

    static uint8_t buffer[4096];
    NetworkClient* stream = http.getStreamPtr();
    int written = 0;
    bool magicOk = false;
    unsigned long lastDataMs = millis();
    while (written < length && (http.connected() || stream->available() > 0) && millis() - lastDataMs < 20000) {
        int available = stream->available();
        if (available <= 0) {
            delay(5);
            continue;
        }
        int count = stream->readBytes(buffer, min(available, (int)sizeof(buffer)));
        if (count <= 0) {
            continue;
        }
        if (written == 0) {
            magicOk = buffer[0] == IMAGE_MAGIC;
        }
        if (file.write(buffer, count) != (size_t)count) {
            break;  // the card is full or gone
        }
        written += count;
        lastDataMs = millis();
    }
    file.close();
    http.end();

    if (written != length || !magicOk) {
        Serial.printf("[Update] Download stopped at %d of %d bytes\n", written, length);
        SD.remove(SD_PART_PATH);
        return FAILED;
    }
    SD.remove(SD_PATH);
    if (!SD.rename(SD_PART_PATH, SD_PATH)) {
        Serial.println("[Update] Can't rename the download");
        return FAILED;
    }
    Serial.printf("[Update] Build %d saved to %s, %d bytes\n", build, SD_PATH, written);
    return READY;
}

// Mounts the SD card. The bus starts the first time only.
bool mountCard() {
    static bool busStarted = false;
    if (!busStarted) {
        SPI.begin(SD_SCK, SD_MISO, SD_MOSI, SD_CS);
        busStarted = true;
    }
    return SD.begin(SD_CS, SPI, 25000000);
}

void check() {
    NetworkClientSecure client;
    client.setCACertBundle(CERT_BUNDLE_START, CERT_BUNDLE_END - CERT_BUNDLE_START);

    int build = readNewestBuild(client);
    if (build <= 0) {
        currentStatus = FAILED;
        return;
    }
    newestBuild = build;
    if (build <= ownBuild) {
        currentStatus = UP_TO_DATE;
        return;
    }

    if (!mountCard()) {
        currentStatus = NO_CARD;
        return;
    }
    if (build == cardBuild && SD.exists(SD_PATH)) {
        currentStatus = READY;  // downloaded by an earlier check
    } else {
        currentStatus = DOWNLOADING;
        Status result = download(client, build);
        if (result == READY) {
            cardBuild = build;
        }
        currentStatus = result;
    }
    SD.end();
}

void task(void*) {
    check();
    running = false;
    vTaskDelete(nullptr);
}

// own is this firmware's build number. card is the build saved to the SD
// card by an earlier run, which main.cpp keeps in flash.
void begin(int own, int card) {
    ownBuild = own;
    cardBuild = card;
}

// Starts a check in the background. False if one is running or there is no
// Wi-Fi. Call it only once the clock is set: the certificate check needs the
// date.
bool startCheck() {
    if (running || WiFi.status() != WL_CONNECTED) {
        return false;
    }
    running = true;
    currentStatus = CHECKING;
    // TLS needs a deep stack. Core 0 runs the Wi-Fi; the loop runs on core 1.
    if (xTaskCreatePinnedToCore(task, "update", 12288, nullptr, 1, nullptr, 0) != pdPASS) {
        running = false;
        currentStatus = FAILED;
        return false;
    }
    return true;
}

}  // namespace updater
