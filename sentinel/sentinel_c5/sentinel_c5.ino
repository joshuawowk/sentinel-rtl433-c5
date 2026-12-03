/*
 * Sentinel 433 MHz decoder add-on: rtl_433_ESP on a Seeed XIAO ESP32-C5 with a CC1101.
 *
 * Copyright (C) 2026 Joshua Wowk
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of
 * the GNU General Public License as published by the Free Software Foundation, either version 3
 * of the License, or (at your option) any later version. It is distributed WITHOUT ANY
 * WARRANTY; see LICENSE.txt at the top of this repository.
 *
 * Receive only: nothing here transmits. The CC1101 listens on 433.92 MHz (OOK) and every
 * decoded message is printed as one line of rtl_433 JSON. Lines go out on UART0 (XIAO D6 = TX
 * GPIO11, D7 = RX GPIO12, 115200 8N1), which is the link to the Tab5, and on the USB serial
 * port for bench use. The service's own lines carry a "sentinel" key; see ../README.md.
 *
 * Pins (Sentinel's XIAO C5 wiring): SPI2 SCK GPIO6, MOSI GPIO7, MISO GPIO2, CC1101 CS GPIO3 and
 * GDO0 GPIO4 (its data output; GDO2 is not wired), SD card CS GPIO10. Pins and radio options are
 * in build_opt.h, which the Arduino ESP32 core applies to the
 * library as well as to this sketch.
 */
#include <Arduino.h>
#include <rtl_433_ESP.h>

#include "version.h"

#define SENTINEL_NAME   "sentinel-rtl433-c5"
#define SENTINEL_SOURCE "https://github.com/joshuawowk/sentinel-rtl433-c5/tree/v" SENTINEL_VERSION
#define FREQUENCY_MHZ   433.92f
#define LINK_BAUD       115200
#define LINK_RX_PIN     12
#define LINK_TX_PIN     11
#define SD_CS_PIN       10 /* the board's SD card shares the CC1101's SPI bus */
#define MESSAGE_MAX     1024 /* one decoded message, as rtl_433 JSON */
#define COMMAND_MAX     64

static rtl_433_ESP rf;
static char message[MESSAGE_MAX];
static SemaphoreHandle_t outputLock;
static bool receiving;

/* One whole line to both ports. Decodes arrive on the decoder task, replies on the loop task. */
static void emit(const char* line)
{
    xSemaphoreTake(outputLock, portMAX_DELAY);
    Serial0.println(line);
#if ARDUINO_USB_CDC_ON_BOOT
    Serial.println(line);
#endif
    xSemaphoreGive(outputLock);
}

static void onDecoded(char* json)
{
    emit(json);
}

static void sendHello()
{
    char line[320];
    snprintf(line, sizeof(line),
             "{\"sentinel\":\"hello\",\"name\":\"" SENTINEL_NAME "\",\"version\":\"" SENTINEL_VERSION
             "\",\"license\":\"GPL-3.0-or-later\",\"source\":\"" SENTINEL_SOURCE
             "\",\"radio\":\"CC1101\",\"frequency_mhz\":%.2f,\"receive_only\":true,\"receiving\":%s}",
             (double)FREQUENCY_MHZ, receiving ? "true" : "false");
    emit(line);
}

static void sendStatus()
{
    rtl_433_ESPStatus s = rtl_433_ESP::statusSnapshot();
    char line[320];
    snprintf(line, sizeof(line),
             "{\"sentinel\":\"status\",\"uptime_s\":%lu,\"receiving\":%s,\"captured\":%u,"
             "\"decoded\":%u,\"messages\":%u,\"undecoded\":%u,\"dropped\":%u,\"rssi\":%d,"
             "\"rssi_average\":%d,\"rssi_threshold\":%d}",
             (unsigned long)(millis() / 1000), receiving && s.receiverEnabled ? "true" : "false",
             s.capturedSignals, s.decodedSignals, s.decodedMessages, s.zeroDecodedSignals,
             s.droppedCaptureBuffers + s.droppedDecoderQueue, s.currentRssi, s.averageRssi,
             s.rssiThreshold);
    emit(line);
}

static const char* errorName(rtl_433_ESPError e)
{
    switch (e) {
    case rtl_433_ESPError::OutOfMemory: return "out of memory";
    case rtl_433_ESPError::RadioInitialization: return "CC1101 not found or not responding";
    case rtl_433_ESPError::QueueCreation: return "queue creation failed";
    case rtl_433_ESPError::TaskCreation: return "task creation failed";
    case rtl_433_ESPError::InvalidArgument: return "invalid receiver pin";
    default: return "unknown";
    }
}

/* A command is one JSON line: {"cmd":"hello"} or {"cmd":"status"}. Whitespace is ignored. */
static void runCommand(const char* line)
{
    if (strcmp(line, "{\"cmd\":\"hello\"}") == 0) {
        sendHello();
    } else if (strcmp(line, "{\"cmd\":\"status\"}") == 0) {
        sendStatus();
    } else if (line[0] == '{') {
        emit("{\"sentinel\":\"error\",\"error\":\"unknown command\"}");
    }
}

struct LineReader {
    Stream* port;
    char buf[COMMAND_MAX];
    size_t len;
    bool overflow;

    void poll()
    {
        while (port->available() > 0) {
            int c = port->read();
            if (c == '\n' || c == '\r') {
                if (len > 0 && !overflow) {
                    buf[len] = '\0';
                    runCommand(buf);
                }
                len = 0;
                overflow = false;
            } else if (c == ' ' || c == '\t') {
                continue;
            } else if (len < sizeof(buf) - 1) {
                buf[len++] = (char)c;
            } else {
                overflow = true;
            }
        }
    }
};

static LineReader linkCommands = {&Serial0, {0}, 0, false};
#if ARDUINO_USB_CDC_ON_BOOT
static LineReader usbCommands = {&Serial, {0}, 0, false};
#endif

void setup()
{
    outputLock = xSemaphoreCreateMutex();
    Serial0.begin(LINK_BAUD, SERIAL_8N1, LINK_RX_PIN, LINK_TX_PIN);
#if ARDUINO_USB_CDC_ON_BOOT
    Serial.begin(LINK_BAUD);
#endif

    /* Nothing drives the SD card's chip select otherwise, so hold the card off the bus. */
    pinMode(SD_CS_PIN, OUTPUT);
    digitalWrite(SD_CS_PIN, HIGH);

    receiving = rtl_433_ESP::begin(RF_MODULE_RECEIVER_GPIO, FREQUENCY_MHZ);
    if (receiving) {
        rf.setCallback(onDecoded, message, sizeof(message));
        rtl_433_ESP::enableReceiver();
    }
    sendHello();
    if (!receiving) {
        char line[128];
        snprintf(line, sizeof(line), "{\"sentinel\":\"error\",\"error\":\"%s\"}",
                 errorName(rtl_433_ESP::lastError()));
        emit(line);
    }
}

void loop()
{
    if (receiving) {
        rf.loop();
    }
    linkCommands.poll();
#if ARDUINO_USB_CDC_ON_BOOT
    usbCommands.poll();
#endif
    delay(1);
}
