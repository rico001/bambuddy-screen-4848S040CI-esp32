#include <Arduino.h>
#include "wifi_screen.h"
#include "build_stamp.h"
#include "bambuddy_api.h"
#include "bambuddy_config.h"
#include "ui_dialog.h"
#include "settings_screen.h"

const char *bambuddy_import(const char *json);

namespace {
uint8_t rx[1280];
size_t used;
uint32_t lastByte;
bool joining;

uint8_t checksum(const uint8_t *data, size_t n)
{
    uint8_t sum = 0;
    while (n--) sum += *data++;
    return sum;
}

void packet(uint8_t type, uint8_t value)
{
    uint8_t out[160] = {'I','M','P','R','O','V',1,type,1,value};
    size_t n = 10;
    if (type == 4) {
        n++; // RPC payload length
        if (value == 3) {
            const char *info[] = {"Bambuddy Screen", build_stamp_version(),
                                  "ESP32-S3", "Bambuddy Screen"};
            for (auto s : info) {
                size_t len = min(strlen(s), size_t(32));
                out[n++] = len;
                memcpy(out + n, s, len);
                n += len;
            }
        }
        out[10] = n - 11;
        out[8] = n - 9;
    }
    out[n] = checksum(out, n);
    out[n+1] = '\n';
    Serial.write(out, n+2);
}

// Genau einen Auftrag bis zur lokalen Freigabe festhalten.
enum class Request { None, Wifi, Config };
Request pending = Request::None;
uint32_t requested;
char payload[sizeof(rx)];

void respond(const char *result)
{
    Serial.printf("\nBB1 %s\n", result);
    if (!strcmp(result, "SAVED")) {
        Serial.flush();
        ESP.restart();
    }
}

void resolve(bool approved)
{
    const Request action = pending;
    pending = Request::None;
    if (action == Request::Wifi) {
        if (approved && wifi_usb_connect(payload, payload + 33)) {
            joining = true;
            packet(2,0);
            packet(1,3);
        } else {
            packet(2,3);
            packet(1,wifi_usb_state());
        }
    } else if (action == Request::Config) {
        respond(approved ? bambuddy_import(payload) : "CANCEL");
    }
    memset(payload, 0, sizeof(payload));
}

void request(Request action)
{
    pending = action;
    requested = millis();
    if (action == Request::Wifi && !wifi_has_credentials()) {
        resolve(true);
        return;
    }
    // USB ist keine Touch-Eingabe. Den Schoner samt Weckflaeche abbauen,
    // bevor die Rueckfrage auf derselben LVGL-Ebene erscheint.
    settings_screen_wake();
    ui_confirm("USB-Einrichtung",
        action == Request::Wifi ? "WLAN über USB ändern?" :
        "Bambuddy und MQTT übernehmen und neu starten? Nur bestätigen, wenn du die Einrichtung selbst gestartet hast.",
        "Abbrechen", "Erlauben", 0x14a098,
        [](void *) { resolve(true); }, nullptr);
}

void improv()
{
    if (rx[6] != 1 || rx[7] != 3 || rx[8] < 2 || rx[10] != rx[8]-2 ||
        checksum(rx, used-1) != rx[used-1]) return packet(2,1);
    switch (rx[9]) {
    case 2:
        packet(1, wifi_usb_state());
        if (wifi_usb_state() == 4) packet(4,2);
        return;
    case 3: return packet(4,3);
    case 4: return packet(4,4); // Manual SSID entry
    case 1: {
        if (rx[10] < 3 || !rx[11] || rx[11] > 32 || rx[11]+2 > rx[10])
            return packet(2,1);
        size_t p = 12 + rx[11];
        if (rx[p] > 64 || rx[p]+rx[11]+2 != rx[10] ||
            memchr(rx+12,0,rx[11]) || memchr(rx+p+1,0,rx[p])) return packet(2,1);
        if (joining || pending != Request::None || ui_confirm_is_open()) return packet(2,3);
        memcpy(payload, rx+12, rx[11]);
        memcpy(payload+33, rx+p+1, rx[p]);
        request(Request::Wifi);
        return;
    }
    default: return packet(2,2);
    }
}

void command()
{
    const char *line = (char*)rx;
    if (!strcmp(line,"BB1?")) return respond("READY");
    if (pending != Request::None || joining) return respond("BUSY");
    if (!strcmp(line,"BB1 TEST")) return bambuddy_usb_probe();
    if (strncmp(line,"BB1 ",4)) return respond("INVALID");
    if (ui_confirm_is_open()) return respond("BUSY");
    strlcpy(payload, line+4, sizeof(payload));
    request(Request::Config);
}
}

void serial_config_poll()
{
    if (pending != Request::None && (!ui_confirm_is_open() || millis()-requested > 30000)) {
        ui_confirm_close();
        resolve(false);
    }
    // Auch bei 30 s Abschaltzeit darf die Weckflaeche den Dialog nie verdecken.
    if (pending != Request::None) lv_display_trigger_activity(nullptr);
    if (joining && wifi_usb_state() != 3) {
        joining = false;
        int state = wifi_usb_state();
        if (state != 4) packet(2,3);
        packet(1,state);
        if (state == 4) packet(4,1);
    }
    if (used && millis()-lastByte > 2000) {
        memset(rx,0,used);
        used = 0;
    }
    for (int budget = 256; budget && Serial.available(); --budget) {
        uint8_t c = Serial.read();
        if (!used && c != 'B' && c != 'I') continue;
        lastByte = millis();
        rx[used++] = c;
        if (rx[0] == 'I') {
            if (used <= 6 && memcmp(rx,"IMPROV",used)) used = 0;
            else if (used >= 9 && used == 10u+rx[8]) improv();
            else continue;
        } else if (c == '\n') {
            rx[used-1] = 0;
            command();
        } else if (used < sizeof(rx) && c) continue;
        memset(rx,0,used);
        used = 0;
    }
}
