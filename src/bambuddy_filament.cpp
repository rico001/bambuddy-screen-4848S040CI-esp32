#include "bambuddy_filament.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <WiFi.h>
#include <ctype.h>
#include <strings.h> // strncasecmp
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <stdlib.h>
#include <string.h>

#include "bambuddy_api.h"
#include "bambuddy_config.h"
#include "bambuddy_http.h"
#include "bambuddy_status_parse.h"

// ============================================================
// Ableitungen aus dem Profilnamen
//
// Der Drucker bekommt beim Konfigurieren Material und Temperaturen mit,
// die Profillisten liefern aber nur Namen. Bambuddys Oberflaeche rechnet
// sich beides im Browser aus, bevor sie den Aufruf absetzt — dieselbe
// Rechnung steht hier, damit derselbe Name zum selben Ergebnis fuehrt.
// Weicht das ab, hat ein Slot je nach Bedienweg andere Temperaturen.
// ============================================================

// Die Materialarten, die Bambuddy kennt — Liste und Reihenfolge wie im
// Frontend (seit 1.4.1 in assets/printerFilamentTypes-*.js). Bis 1.4.0 galt
// der Bindestrich als Wortgrenze, und aus "PETG-CF" wurde "PETG"; ein
// Auftrag fuer PETG-CF wartete dann ewig auf sein Filament (Bambuddy #4006).
// Deshalb stehen die zusammengesetzten Arten hier als eigene Eintraege.
static const char *const MATERIALS[] = {
    "PLA-AERO", "ASA-AERO", "PAHT-CF", "PA12-CF", "PETG-CF", "PPS-CF", "PPS-GF",
    "PPA-CF",   "PPA-GF",   "PLA-CF",  "PLA-GF",  "PA6-CF",  "PA6-GF", "ABS-GF",
    "ASA-CF",   "ASA-GF",   "PET-CF",  "PC-ABS",  "PA-CF",   "PC-CF",  "PP-CF",
    "PP-GF",    "PE-CF",    "PLA-S",   "ABS-S",   "PA-S",    "PCTG",   "PETG",
    "BVOH",     "HIPS",     "PEEK",    "PLA",     "PHA",     "ABS",    "ASA",
    "TPU",      "PVA",      "PPS",     "EVA",     "PEI",     "PC",     "PA",
    "PP",       "PE"};
static constexpr int MATERIAL_COUNT = sizeof(MATERIALS) / sizeof(MATERIALS[0]);

// Andere Schreibweisen derselben Art: gesucht wie die Arten oben, gemeldet
// wird die rechte Spalte.
struct material_alias_t {
    const char *name;
    const char *type;
};
static const material_alias_t MATERIAL_ALIASES[] = {{"NYLON", "PA"}};
static constexpr int MATERIAL_ALIAS_COUNT =
    sizeof(MATERIAL_ALIASES) / sizeof(MATERIAL_ALIASES[0]);

static bool is_known_material(const char *material)
{
    for (int i = 0; i < MATERIAL_COUNT; i++) {
        if (strcasecmp(material, MATERIALS[i]) == 0) return true;
    }
    return false;
}

// Generische Kurz-IDs je Material. Ein lokales Preset hat keine eigene
// Filament-ID, die der Drucker kennt — Bambuddy schickt deshalb die
// generische des Materials. Die Preset-ID selbst sieht der Drucker nie,
// auch wenn die API-Beschreibung das nahelegt.
struct generic_id_t {
    const char *material;
    const char *idx;
};

static const generic_id_t GENERIC_IDS[] = {
    {"PLA", "GFL99"},   {"PLA-CF", "GFL98"},  {"PLA SILK", "GFL96"},
    {"PLA HIGH SPEED", "GFL95"},              {"PETG", "GFG99"},
    {"PETG HF", "GFG96"}, {"PETG-CF", "GFG98"}, {"PCTG", "GFG97"},
    {"ABS", "GFB99"},   {"ASA", "GFB98"},     {"PC", "GFC99"},
    {"PA", "GFN99"},    {"PA-CF", "GFN98"},   {"NYLON", "GFN99"},
    {"TPU", "GFU99"},   {"PVA", "GFS99"},     {"HIPS", "GFS98"},
    {"PE", "GFP99"},    {"PP", "GFP97"},
};
static constexpr int GENERIC_ID_COUNT = sizeof(GENERIC_IDS) / sizeof(GENERIC_IDS[0]);

static bool is_word_char(char c)
{
    return isalnum((unsigned char)c) != 0;
}

// Wortgrenzen-Suche: "PA" darf nicht in "PAHT" anschlagen, "PP" nicht in
// "PPS". Bindestrich und Pluszeichen sind Grenzen, "PLA" trifft also auch
// in "PLA+".
static bool contains_word(const char *haystack, const char *needle)
{
    const size_t len = strlen(needle);
    for (const char *p = haystack; *p; p++) {
        if (strncasecmp(p, needle, len) != 0) continue;
        if (p != haystack && is_word_char(p[-1])) continue;
        if (is_word_char(p[len])) continue;
        return true;
    }
    return false;
}

static bool is_token_char(char c)
{
    return is_word_char(c) || c == '+' || c == '-';
}

// Materialart in einem Text suchen, wie Bambuddys Frontend es tut:
//  1. Zwei aufeinanderfolgende Woerter, mit Bindestrich verbunden, ergeben
//     eine bekannte Art ("PETG CF" -> PETG-CF).
//  2. Sonst die laengste bekannte Art, die als ganzes Wort vorkommt — so
//     gewinnt PETG-CF vor PETG und PCTG vor PC.
static bool find_material(const char *text, char *out, size_t out_len)
{
    const char *prev = nullptr;
    size_t prev_len = 0;
    for (const char *p = text; *p;) {
        if (!is_token_char(*p)) {
            p++;
            continue;
        }
        const char *start = p;
        while (*p && is_token_char(*p)) p++;
        const size_t len = (size_t)(p - start);

        if (prev && prev_len + 1 + len < 24) {
            char pair[24];
            memcpy(pair, prev, prev_len);
            pair[prev_len] = '-';
            memcpy(pair + prev_len + 1, start, len);
            pair[prev_len + 1 + len] = '\0';
            for (int i = 0; i < MATERIAL_COUNT; i++) {
                if (strcasecmp(pair, MATERIALS[i]) == 0) {
                    bambuddy_copy_field(out, out_len, MATERIALS[i]);
                    return true;
                }
            }
        }
        prev = start;
        prev_len = len;
    }

    // Bei gleicher Laenge gewinnt der fruehere Eintrag, wie bei der
    // stabilen Sortierung im Frontend.
    const char *best = nullptr;
    size_t best_len = 0;
    for (int i = 0; i < MATERIAL_COUNT; i++) {
        const size_t len = strlen(MATERIALS[i]);
        if (len > best_len && contains_word(text, MATERIALS[i])) {
            best = MATERIALS[i];
            best_len = len;
        }
    }
    for (int i = 0; i < MATERIAL_ALIAS_COUNT; i++) {
        const size_t len = strlen(MATERIAL_ALIASES[i].name);
        if (len > best_len && contains_word(text, MATERIAL_ALIASES[i].name)) {
            best = MATERIAL_ALIASES[i].type;
            best_len = len;
        }
    }
    if (!best) return false;
    bambuddy_copy_field(out, out_len, best);
    return true;
}

// Namenszusaetze ab "@" gehoeren zum Druckermodell ("Bambu PLA @BBL P1S"),
// nicht zum Material. Bambuddy schneidet sie ab, bevor es weitersucht — und
// schickt genau diesen gekuerzten Namen als tray_sub_brands mit.
static void strip_variant(const char *src, char *out, size_t out_len)
{
    bambuddy_copy_field(out, out_len, src);
    char *at = strchr(out, '@');
    if (at) *at = '\0';

    size_t len = strlen(out);
    while (len > 0 && out[len - 1] == ' ') out[--len] = '\0';
}

static void derive_material(const char *name, char *out, size_t out_len)
{
    char base[64];
    strip_variant(name, base, sizeof(base));

    // "Bambu Support For PA/PET": Das Material steht hinter "Support For",
    // davor steht das Traegermaterial des Herstellers.
    // Findet sich dort nichts, zaehlt wie im Frontend der ganze Name.
    for (const char *p = base; *p; p++) {
        if (strncasecmp(p, "SUPPORT FOR ", 12) == 0 && (p == base || !is_word_char(p[-1]))) {
            if (find_material(p + 12, out, out_len)) return;
            break;
        }
    }

    if (find_material(base, out, out_len)) return;

    // Kein bekanntes Material: zweites Wort nehmen ("Fiberon PA612-CF" -> PA612-CF).
    const char *space = strchr(base, ' ');
    if (space && space[1]) {
        bambuddy_copy_field(out, out_len, space + 1);
        char *end = strchr(out, ' ');
        if (end) *end = '\0';
        return;
    }
    bambuddy_copy_field(out, out_len, base);
}

// Temperaturen nach Material — dieselben Werte und dieselbe Reihenfolge wie
// im Frontend. PCTG steht vor PC, sonst faengt "PC" den Treffer ab.
static void material_temps(const char *material, int16_t *lo, int16_t *hi)
{
    char m[16];
    bambuddy_copy_field(m, sizeof(m), material);
    for (char *p = m; *p; p++) *p = toupper((unsigned char)*p);

    if (strstr(m, "PLA")) { *lo = 190; *hi = 230; return; }
    if (strstr(m, "PETG")) { *lo = 220; *hi = 260; return; }
    if (strstr(m, "ABS") || strstr(m, "ASA")) { *lo = 240; *hi = 280; return; }
    if (strstr(m, "TPU")) { *lo = 200; *hi = 240; return; }
    if (strcmp(m, "PCTG") == 0) { *lo = 220; *hi = 260; return; }
    if (strstr(m, "PC")) { *lo = 260; *hi = 300; return; }
    if (strstr(m, "PA") || strstr(m, "NYLON")) { *lo = 250; *hi = 290; return; }

    *lo = 190;
    *hi = 230;
}

static const char *generic_tray_idx(const char *material)
{
    char m[24];
    bambuddy_copy_field(m, sizeof(m), material);
    for (char *p = m; *p; p++) *p = toupper((unsigned char)*p);

    for (int i = 0; i < GENERIC_ID_COUNT; i++) {
        if (strcmp(m, GENERIC_IDS[i].material) == 0) return GENERIC_IDS[i].idx;
    }

    // Wie im Frontend abgestuft weitersuchen: erst ohne CF-Endung
    // ("PETG-RCF" -> "PETG-R"), dann ohne "+" am Ende, zuletzt nur das erste
    // Teilwort ("PETG-RCF" -> "PETG").
    char trimmed[24];
    for (int step = 0; step < 3; step++) {
        bambuddy_copy_field(trimmed, sizeof(trimmed), m);
        size_t len = strlen(trimmed);
        if (step == 0) {
            if (len < 2 || strcmp(trimmed + len - 2, "CF") != 0) continue;
            len -= 2;
            if (len > 0 && (trimmed[len - 1] == '-' || isspace((unsigned char)trimmed[len - 1]))) len--;
            trimmed[len] = '\0';
        } else if (step == 1) {
            if (len < 1 || trimmed[len - 1] != '+') continue;
            trimmed[len - 1] = '\0';
        } else {
            char *cut = strpbrk(trimmed, "- \t");
            if (cut) *cut = '\0';
        }
        for (int i = 0; i < GENERIC_ID_COUNT; i++) {
            if (strcmp(trimmed, GENERIC_IDS[i].material) == 0) return GENERIC_IDS[i].idx;
        }
    }
    return "";
}

// ============================================================
// Zustand
// ============================================================

static constexpr int SLOT_PRESET_MAX = 16;
static constexpr uint32_t RETRY_AFTER_ERROR_MS = 8000;

struct slot_preset_t {
    int32_t ams_id;
    int32_t tray_id;
    char preset_id[24];
    // Der Klartextname kommt aus derselben Antwort. Ihn mitzunehmen erspart
    // das Nachschlagen in der Profilliste — und er steht auch dann schon zur
    // Verfuegung, wenn die Liste noch gar nicht geladen ist.
    char preset_name[48];
};

struct configure_request_t {
    volatile bool pending;
    int32_t ams_id;
    int32_t tray_id;
    int preset_index; // -1 = zuruecksetzen
    uint32_t color_rgb;
};

// Die Profilliste ist rund 11 KB gross. Im internen RAM waere das ein
// spuerbarer Anteil des knappen Vorrats; ueber malloc landet ein Block
// dieser Groesse im PSRAM (alles ueber 4 KB), wo genug Platz ist.
static bambuddy_filament_preset_t *presets = nullptr;
static int preset_count = 0;

static slot_preset_t slot_presets[SLOT_PRESET_MAX];
static int slot_preset_count = 0;

static SemaphoreHandle_t list_mutex = nullptr;
static volatile bool visible = false;
static volatile bool preload_requested = false;
static volatile bool loaded = false;
static volatile bool list_fresh = false;
static volatile bool busy = false;
static volatile bool last_write_ok = false;

// Nachfassen nach dem Konfigurieren.
//
// Der Drucker meldet die neue Belegung nicht sofort zurueck — bis es soweit
// ist, zeigt der AMS-Screen den alten Stand. Ein einzelner Abruf direkt nach
// dem Absenden kaeme dafuer zu frueh, deshalb drei im Abstand von fuenf
// Sekunden. Nach dem Leeren eines Slots entfaellt das: Dort ist sofort
// nichts mehr da, und der naechste regulaere Abruf genuegt.
static constexpr int REFRESH_BURST = 3;
static constexpr uint32_t REFRESH_SPACING_MS = 5000;
static int pending_refreshes = 0;
static uint32_t next_refresh_ms = 0;
static int32_t refresh_ams_id = -1;
static int32_t refresh_tray_id = -1;
static volatile bool read_request_active = false;
static uint32_t last_error_ms = 0;

static configure_request_t request = {false, 0, 0, -1, 0};

static char message[80] = "";
static volatile uint32_t message_ms = 0;

static void ensure_mutex()
{
    if (!list_mutex) list_mutex = xSemaphoreCreateMutex();
}

static void set_message(const char *text)
{
    strncpy(message, text, sizeof(message) - 1);
    message[sizeof(message) - 1] = '\0';
    message_ms = millis();
}

static void read_error_detail(HTTPClient &http, char *out, size_t out_len)
{
    if (out_len) out[0] = '\0';

    JsonDocument filter;
    filter["detail"] = true;

    JsonDocument doc;
    if (deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter))) return;

    const char *detail = doc["detail"] | "";
    if (detail[0]) bambuddy_copy_field(out, out_len, detail);
}

// ============================================================
// Abrufe
// ============================================================

// Abrufe teilen sich eine dauerhaft offene Verbindung — anders waere der
// Vorrat an TCP-Plaetzen schnell erschoepft.
//
// Fuer Schreibvorgaenge taugt sie nicht. Zwischen dem Laden der Profile und
// dem Antippen von "Konfigurieren" vergehen Sekunden, in denen der Benutzer
// auswaehlt; der Server (uvicorn) schliesst untaetige Verbindungen aber nach
// rund fuenf. Das Geraet schreibt dann in einen Socket, den die Gegenseite
// laengst zugemacht hat: Das Schreiben gelingt lokal, die Antwort bleibt
// aus, und erst das Zeitlimit beendet das Warten. Im Log steht dann "-11
// read Timeout" oder "-5 connection lost" — und es ging genau dann gut,
// wenn man schnell genug getippt hat.
//
// Schreibvorgaenge bauen deshalb immer neu auf. Der Handshake kostet
// wenige Millisekunden und faellt nur bei einer Benutzeraktion an.
//
// Bleibt die Wiederholung bei Verbindungsfehlern, fuer alles Uebrige. Nur
// bei negativen Rueckgabewerten: Ein HTTP-Fehler wie 403 ist eine Antwort
// und wird nicht besser, wenn man sie noch einmal holt.
static int request_once(BambuddyHttp &session, const char *method, const char *url,
                        uint32_t timeout_ms)
{
    if (!session.begin(url, true)) return -1;

    HTTPClient &http = session.http();
    http.setTimeout(timeout_ms);
    http.setConnectTimeout(6000);

    if (strcmp(method, "GET") == 0) return http.GET();
    return http.sendRequest(method, (uint8_t *)nullptr, 0);
}

static int request_with_retry(BambuddyHttp &session, const char *method,
                              const char *url, uint32_t timeout_ms)
{
    // Kein GET heisst: Schreibvorgang. Erst die womoeglich abgestandene
    // Verbindung wegwerfen, dann senden.
    if (strcmp(method, "GET") != 0) session.end(true);

    const int code = request_once(session, method, url, timeout_ms);
    if (code >= 0) return code;

    session.end(true);

    // Die gemerkte Adresse nur verwerfen, wenn der Verbindungsaufbau selbst
    // scheiterte (-1). Bei "-11 read Timeout" oder "-5 connection lost" stand
    // die Verbindung ja — dort ist die Adresse richtig, und eine neue
    // Namensaufloesung koennte den Task erneut zehn Sekunden blockieren.
    if (code == -1) bambuddy_config_forget_host();

    delay(200);
    return request_once(session, method, url, timeout_ms);
}

static bool fetch_builtin(int &count)
{
    BambuddyHttp &session = bambuddy_http_shared();
    const char *url = bambuddy_url("/cloud/builtin-filaments");

    read_request_active = true;
    const int code = request_with_retry(session, "GET", url, 6000);
    HTTPClient &http = session.http();
    if (code != 200) {
        char detail[80];
        read_error_detail(http, detail, sizeof(detail));
        session.end(false);
        read_request_active = false;
        Serial.printf("[Filament] Integrierte Liste HTTP %d%s%s\n", code,
                      detail[0] ? " | " : "", detail);
        // Der haeufigste Fall: dem API-Key fehlt der Cloud-Zugriff. Ohne
        // Klartext sucht man den Grund sonst im Netzwerk statt im Schluessel.
        if (code == 403) set_message("API-Key ohne Cloud-Zugriff");
        return false;
    }

    JsonDocument filter;
    JsonObject entry = filter.add<JsonObject>();
    entry["filament_id"] = true;
    entry["name"] = true;

    JsonDocument doc;
    const DeserializationError err =
        deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
    session.end(false);
    read_request_active = false;
    if (err) {
        Serial.printf("[Filament] Integrierte Liste nicht lesbar: %s\n", err.c_str());
        return false;
    }

    for (JsonObject obj : doc.as<JsonArray>()) {
        if (count >= BB_FILAMENT_MAX_PRESETS) break;

        const char *fid = obj["filament_id"] | "";
        const char *name = obj["name"] | "";
        if (!fid[0] || !name[0]) continue;

        bambuddy_filament_preset_t &p = presets[count++];
        memset(&p, 0, sizeof(p));
        snprintf(p.id, sizeof(p.id), "builtin_%s", fid);
        strip_variant(name, p.name, sizeof(p.name));
        derive_material(name, p.material, sizeof(p.material));
        p.local = false;
    }
    return true;
}

static bool fetch_local(int &count)
{
    BambuddyHttp &session = bambuddy_http_shared();
    const char *url = bambuddy_url("/local-presets/");

    read_request_active = true;
    const int code = request_with_retry(session, "GET", url, 6000);
    HTTPClient &http = session.http();
    if (code != 200) {
        session.end(false);
        read_request_active = false;
        Serial.printf("[Filament] Lokale Presets HTTP %d\n", code);
        return false;
    }

    JsonDocument filter;
    JsonObject entry = filter["filament"].add<JsonObject>();
    entry["id"] = true;
    entry["name"] = true;
    entry["filament_type"] = true;
    entry["nozzle_temp_min"] = true;
    entry["nozzle_temp_max"] = true;

    JsonDocument doc;
    const DeserializationError err =
        deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
    session.end(false);
    read_request_active = false;
    if (err) {
        Serial.printf("[Filament] Lokale Presets nicht lesbar: %s\n", err.c_str());
        return false;
    }

    for (JsonObject obj : doc["filament"].as<JsonArray>()) {
        if (count >= BB_FILAMENT_MAX_PRESETS) break;

        const int32_t id = obj["id"] | 0;
        const char *name = obj["name"] | "";
        if (id == 0 || !name[0]) continue;

        bambuddy_filament_preset_t &p = presets[count++];
        memset(&p, 0, sizeof(p));
        snprintf(p.id, sizeof(p.id), "local_%d", (int)id);
        strip_variant(name, p.name, sizeof(p.name));

        // Wie im Frontend: Ergibt der Name eine bekannte Materialart, gilt
        // sie. Nur sonst zaehlt der ausdrueckliche Typ des Presets.
        derive_material(name, p.material, sizeof(p.material));
        const char *type = obj["filament_type"] | "";
        if (is_known_material(p.material)) {
            for (char *c = p.material; *c; c++) *c = toupper((unsigned char)*c);
        } else if (type[0]) {
            bambuddy_copy_field(p.material, sizeof(p.material), type);
        }

        p.temp_min = obj["nozzle_temp_min"] | 0;
        p.temp_max = obj["nozzle_temp_max"] | 0;
        p.local = true;
    }
    return true;
}

static void fetch_slot_presets()
{
    BambuddyHttp &session = bambuddy_http_shared();
    const char *url = bambuddy_url("/printers/%d/slot-presets", bambuddy_printer_id());

    read_request_active = true;
    const int code = request_with_retry(session, "GET", url, 6000);
    HTTPClient &http = session.http();
    if (code != 200) {
        session.end(false);
        read_request_active = false;
        return;
    }

    JsonDocument doc;
    const DeserializationError err = deserializeJson(doc, http.getStream());
    session.end(false);
    read_request_active = false;
    if (err) return;

    slot_preset_count = 0;
    // Die Antwort ist ein Objekt, dessen Schluessel die laufende Slotnummer
    // ist. Die Nummer selbst wird nicht gebraucht — ams_id und tray_id
    // stehen im Wert.
    for (JsonPair kv : doc.as<JsonObject>()) {
        if (slot_preset_count >= SLOT_PRESET_MAX) break;

        JsonObject obj = kv.value().as<JsonObject>();
        if (obj.isNull()) continue;

        slot_preset_t &s = slot_presets[slot_preset_count++];
        s.ams_id = obj["ams_id"] | 0;
        s.tray_id = obj["tray_id"] | 0;
        bambuddy_copy_field(s.preset_id, sizeof(s.preset_id), obj["preset_id"] | "");
        bambuddy_copy_field(s.preset_name, sizeof(s.preset_name),
                            obj["preset_name"] | "");
    }
}

static void load_presets()
{
    if (!presets) {
        presets = (bambuddy_filament_preset_t *)malloc(
            sizeof(bambuddy_filament_preset_t) * BB_FILAMENT_MAX_PRESETS);
        if (!presets) {
            Serial.println("[Filament] Kein Speicher fuer die Profilliste");
            set_message("Zu wenig Speicher");
            last_error_ms = millis();
            return;
        }
    }

    int count = 0;
    // Lokale Profile zuerst: Sie sind die bewusst angelegten und stehen
    // deshalb oben, genau wie in Bambuddy.
    const bool local_ok = fetch_local(count);
    const bool builtin_ok = fetch_builtin(count);

    if (!local_ok && !builtin_ok) {
        last_error_ms = millis();
        if (!message[0]) set_message("Profile nicht abrufbar");
        return;
    }

    fetch_slot_presets();

    ensure_mutex();
    xSemaphoreTake(list_mutex, portMAX_DELAY);
    preset_count = count;
    loaded = true;
    list_fresh = true;
    xSemaphoreGive(list_mutex);

    last_error_ms = 0;
    Serial.printf("[Filament] %d Profile geladen (%d Slot-Zuordnungen)\n", count,
                  slot_preset_count);
}

// ============================================================
// Schreiben
// ============================================================

// Alles, was in eine URL geht, muss kodiert werden: Profilnamen enthalten
// Leerzeichen ("Bambu PLA Basic") und Schraegstriche ("Support For PA/PET").
// Unkodiert bricht der Pfad auseinander und der Server antwortet mit 404.
static void url_encode(const char *src, char *out, size_t out_len)
{
    // Nicht HEX nennen: Arduinos Print.h belegt den Namen als Makro.
    static const char *hex_digits = "0123456789ABCDEF";
    size_t o = 0;
    for (const char *p = src; *p && o + 4 < out_len; p++) {
        const unsigned char c = (unsigned char)*p;
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out[o++] = (char)c;
        } else {
            out[o++] = '%';
            out[o++] = hex_digits[c >> 4];
            out[o++] = hex_digits[c & 0x0F];
        }
    }
    out[o < out_len ? o : out_len - 1] = '\0';
}

// Reichlich bemessen, aber nicht mehr grosszuegig: Gemessen antwortet der
// Endpunkt in gut zwanzig Millisekunden. Die frueheren 15 Sekunden waren
// der Versuch, ein Verbindungsproblem mit Geduld zu loesen — sie haben nur
// den Stillstand verlaengert.
static constexpr uint32_t WRITE_TIMEOUT_MS = 8000;

static int send_post(const char *url, char *detail, size_t detail_len)
{
    if (detail_len) detail[0] = '\0';

    BambuddyHttp &session = bambuddy_http_shared();
    const int code = request_with_retry(session, "POST", url, WRITE_TIMEOUT_MS);
    if (code < 200 || code >= 300) read_error_detail(session.http(), detail, detail_len);
    session.end(false);
    return code;
}

// Hier stand einmal ein zweiter Aufruf, der die Zuordnung Slot -> Profil in
// Bambuddy vermerkte (PUT /printers/{id}/slot-presets/{ams}/{tray}), so wie
// es dessen Oberflaeche nach jedem Konfigurieren tut.
//
// Der Server lehnt ihn fuer Schluessel-Anmeldungen kategorisch ab:
//   403 {"detail":"API keys cannot be used for administrative operations"}
// Das ist keine Einstellung am Schluessel, sondern eine Regel des Servers —
// der Aufruf konnte also nur scheitern und kostete im schlechtesten Fall
// zweimal 15 Sekunden Zeitlimit bei jedem Konfigurieren.
//
// Folgen, falls das jemand vermisst: Bambuddys eigene Notiz bleibt auf dem
// Stand der letzten Aenderung im Browser. Die Anzeige stoert das nicht —
// bambuddy_filament_tray_name() nimmt ohnehin den Drucker als Massgabe und
// ignoriert die Notiz, sobald beide sich widersprechen. Nur bei eigenen
// Presets geht Feinheit verloren: Ohne Notiz laesst sich "Generic PLA - 1"
// nicht mehr von "Generic PLA" unterscheiden, weil der Drucker beide unter
// derselben generischen Kurz-ID fuehrt.

static bool report_write(const char *what, int code, const char *detail)
{
    if (code >= 200 && code < 300) return true;

    Serial.printf("[Filament] %s -> HTTP %d%s%s\n", what, code, detail[0] ? " | " : "",
                  detail);

    // Den Klartext des Servers bevorzugen: Er nennt oft den Grund und den
    // vorgesehenen Weg, wo eine blosse Zahl nur ratlos macht.
    if (detail[0]) {
        set_message(detail);
    } else {
        char text[48];
        snprintf(text, sizeof(text), "Fehlgeschlagen (HTTP %d)", code);
        set_message(text);
    }
    return false;
}

static bool configure_slot(const configure_request_t &req)
{
    bambuddy_filament_preset_t p;
    if (!bambuddy_filament_get(req.preset_index, &p)) {
        set_message("Profil nicht gefunden");
        return false;
    }

    // Integriert: die eigene Kurz-ID. Lokal: die generische des Materials —
    // die Preset-ID kennt der Drucker nicht.
    char tray_idx[24];
    if (p.local) {
        bambuddy_copy_field(tray_idx, sizeof(tray_idx), generic_tray_idx(p.material));
    } else {
        bambuddy_copy_field(tray_idx, sizeof(tray_idx), p.id + 8); // "builtin_" ueberspringen
    }
    if (!tray_idx[0]) {
        set_message("Material dem Drucker unbekannt");
        return false;
    }

    int16_t lo = 0;
    int16_t hi = 0;
    bambuddy_filament_effective_temps(p, &lo, &hi);

    char type_enc[32];
    char brand_enc[144];
    url_encode(p.material, type_enc, sizeof(type_enc));
    url_encode(p.name, brand_enc, sizeof(brand_enc));

    // Eigener Puffer statt bambuddy_url(): Der gemeinsame Puffer fasst 256
    // Zeichen. Diese URL wird laenger — ein kodierter Profilname belegt bis
    // zum Dreifachen seiner Laenge ("Support For PA/PET" -> 24 Zeichen).
    char url[512];
    snprintf(url, sizeof(url),
             "%s/api/v1/printers/%d/slots/%d/%d/configure"
             // tray_color ist RRGGBBAA — die Deckkraft steht als "FF" fest
             // hinter dem Farbwert.
             "?tray_info_idx=%s&tray_type=%s&tray_sub_brands=%s&tray_color=%06XFF"
             "&nozzle_temp_min=%d&nozzle_temp_max=%d&cali_idx=-1&nozzle_diameter=0.4",
             bambuddy_base_url(), bambuddy_printer_id(), (int)req.ams_id,
             (int)req.tray_id, tray_idx, type_enc, brand_enc,
             (unsigned)(req.color_rgb & 0xFFFFFF), (int)lo, (int)hi);

    // Vollstaendig protokollieren, was rausgeht. Wenn auf dem Display
    // spaeter eine andere Farbe steht, laesst sich damit trennen, ob das
    // Geraet etwas Falsches geschickt oder der Drucker es ueberschrieben hat
    // — Bambu-Spulen mit RFID melden ihre eigene Farbe zurueck.
    Serial.printf("[Filament] AMS %d Fach %d <- %s | %s | %s | %06X | %d-%d C\n",
                  (int)req.ams_id, (int)req.tray_id + 1, p.name, p.material, tray_idx,
                  (unsigned)(req.color_rgb & 0xFFFFFF), (int)lo, (int)hi);

    char detail[80];
    const int code = send_post(url, detail, sizeof(detail));
    if (!report_write("configure", code, detail)) return false;

    char text[80];
    snprintf(text, sizeof(text), "%s gesetzt", p.name);
    set_message(text);
    return true;
}

static bool reset_slot(const configure_request_t &req)
{
    char url[240];
    snprintf(url, sizeof(url), "%s/api/v1/printers/%d/ams/%d/tray/%d/reset",
             bambuddy_base_url(), bambuddy_printer_id(), (int)req.ams_id,
             (int)req.tray_id);

    char detail[80];
    const int code = send_post(url, detail, sizeof(detail));
    if (!report_write("reset", code, detail)) return false;

    set_message("Slot zurückgesetzt");
    return true;
}

// ============================================================
// Schnittstelle
// ============================================================

void bambuddy_filament_set_visible(bool value)
{
    visible = value;
    if (value) {
        last_error_ms = 0;
    } else if (read_request_active) {
        // Der laufende GET steckt im Netzwerk-Task. Das Schliessen des
        // Sockets laesst ihn sofort zurueckkehren, statt die Oberflaeche
        // sekundenlang auf eine Antwort warten zu lassen, die niemand mehr
        // sehen will.
        bambuddy_http_shared().cancel();
    }
}

bool bambuddy_filament_visible()
{
    return visible;
}

void bambuddy_filament_preload()
{
    if (!loaded) preload_requested = true;
}

const char *bambuddy_filament_name_for_idx(const char *info_idx)
{
    if (!loaded || !presets || !info_idx || !info_idx[0]) return "";

    char wanted[24];
    snprintf(wanted, sizeof(wanted), "builtin_%s", info_idx);

    for (int i = 0; i < preset_count; i++) {
        if (strcmp(presets[i].id, wanted) == 0) return presets[i].name;
    }
    return "";
}

void bambuddy_filament_update()
{
    if (WiFi.status() != WL_CONNECTED || !bambuddy_config_complete()) return;

    if (request.pending) {
        busy = true;
        configure_request_t req = request;
        request.pending = false;

        const bool is_reset = req.preset_index < 0;
        last_write_ok = is_reset ? reset_slot(req) : configure_slot(req);

        if (last_write_ok && !is_reset) {
            pending_refreshes = REFRESH_BURST;
            next_refresh_ms = millis() + REFRESH_SPACING_MS;
            refresh_ams_id = req.ams_id;
            refresh_tray_id = req.tray_id;
        }

        // Die Zuordnungen haben sich geaendert — beim naechsten Oeffnen soll
        // die Vorauswahl stimmen.
        fetch_slot_presets();
        list_fresh = true;
        busy = false;
        return;
    }

    if (pending_refreshes > 0 && millis() >= next_refresh_ms) {
        pending_refreshes--;
        next_refresh_ms = millis() + REFRESH_SPACING_MS;
        bambuddy_api_send_command(BB_CMD_REFRESH_AMS);

        if (pending_refreshes == 0) {
            refresh_ams_id = -1;
            refresh_tray_id = -1;
        }
    }

    if ((!visible && !preload_requested) || loaded) return;
    if (last_error_ms && (millis() - last_error_ms) < RETRY_AFTER_ERROR_MS) return;

    load_presets();
}

int bambuddy_filament_count()
{
    return loaded ? preset_count : 0;
}

bool bambuddy_filament_get(int index, bambuddy_filament_preset_t *out)
{
    if (!out || !presets || !list_mutex) return false;

    xSemaphoreTake(list_mutex, portMAX_DELAY);
    const bool ok = index >= 0 && index < preset_count;
    if (ok) *out = presets[index];
    xSemaphoreGive(list_mutex);
    return ok;
}

bool bambuddy_filament_ready()
{
    return loaded;
}

bool bambuddy_filament_take_fresh()
{
    if (!list_fresh) return false;
    list_fresh = false;
    return true;
}

int bambuddy_filament_slot_preset_index(int32_t ams_id, int32_t tray_id)
{
    if (!loaded || !presets) return -1;

    const char *wanted = nullptr;
    for (int i = 0; i < slot_preset_count; i++) {
        if (slot_presets[i].ams_id == ams_id && slot_presets[i].tray_id == tray_id) {
            wanted = slot_presets[i].preset_id;
            break;
        }
    }
    if (!wanted || !wanted[0]) return -1;

    for (int i = 0; i < preset_count; i++) {
        if (strcmp(presets[i].id, wanted) == 0) return i;
    }
    return -1;
}

void bambuddy_filament_effective_temps(const bambuddy_filament_preset_t &preset,
                                       int16_t *lo, int16_t *hi)
{
    if (!lo || !hi) return;

    // Wie im Frontend: Bringt das Preset auch nur eine Grenze mit, gilt die
    // Materialtabelle nicht mehr, und die fehlende Grenze wird 190 bzw. 230.
    if (preset.temp_min > 0 || preset.temp_max > 0) {
        *lo = preset.temp_min > 0 ? preset.temp_min : 190;
        *hi = preset.temp_max > 0 ? preset.temp_max : 230;
        return;
    }
    material_temps(preset.material, lo, hi);
}

void bambuddy_filament_request_configure(int32_t ams_id, int32_t tray_id,
                                         int preset_index, uint32_t color_rgb)
{
    if (preset_index < 0) return;

    request.ams_id = ams_id;
    request.tray_id = tray_id;
    request.preset_index = preset_index;
    request.color_rgb = color_rgb;
    request.pending = true;
}

void bambuddy_filament_request_reset(int32_t ams_id, int32_t tray_id)
{
    request.ams_id = ams_id;
    request.tray_id = tray_id;
    request.preset_index = -1;
    request.color_rgb = 0;
    request.pending = true;
}

bool bambuddy_filament_busy()
{
    return busy || request.pending;
}

bool bambuddy_filament_last_write_ok()
{
    return last_write_ok;
}

const char *bambuddy_filament_tray_name(int32_t ams_id, int32_t tray_id,
                                        const char *info_idx)
{
    const slot_preset_t *stored = nullptr;
    for (int i = 0; i < slot_preset_count; i++) {
        if (slot_presets[i].ams_id == ams_id && slot_presets[i].tray_id == tray_id) {
            stored = &slot_presets[i];
            break;
        }
    }

    if (stored && stored->preset_name[0] && info_idx && info_idx[0]) {
        // Integriertes Profil: Die Notiz traegt die Kurz-ID direkt im
        // Schluessel. Stimmt sie mit der gemeldeten ueberein, meinen beide
        // dasselbe.
        if (strncmp(stored->preset_id, "builtin_", 8) == 0 &&
            strcmp(stored->preset_id + 8, info_idx) == 0) {
            return stored->preset_name;
        }

        // Eigenes Preset: Der Drucker kennt nur die generische ID seines
        // Materials. Passt die, gehoert die Notiz zu diesem Fach.
        if (strncmp(stored->preset_id, "local_", 6) == 0 && loaded && presets) {
            for (int i = 0; i < preset_count; i++) {
                if (strcmp(presets[i].id, stored->preset_id) != 0) continue;
                if (strcmp(generic_tray_idx(presets[i].material), info_idx) == 0) {
                    return stored->preset_name;
                }
                break;
            }
        }
    }

    return bambuddy_filament_name_for_idx(info_idx);
}

bool bambuddy_filament_slot_pending(int32_t ams_id, int32_t tray_id)
{
    return pending_refreshes > 0 && refresh_ams_id == ams_id &&
           refresh_tray_id == tray_id;
}

uint32_t bambuddy_filament_pending_token()
{
    if (pending_refreshes <= 0 || refresh_ams_id < 0) return 0;

    // Plus eins, damit AMS 0 / Fach 0 nicht dieselbe Kennung wie "keines"
    // bekommt.
    return (((uint32_t)refresh_ams_id << 16) | ((uint32_t)refresh_tray_id & 0xFFFF)) + 1;
}

bool bambuddy_filament_pending_work()
{
    return request.pending || busy || pending_refreshes > 0;
}

const char *bambuddy_filament_message()
{
    return message;
}

uint32_t bambuddy_filament_message_age()
{
    return message_ms ? millis() - message_ms : UINT32_MAX;
}
