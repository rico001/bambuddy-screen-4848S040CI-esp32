#pragma once

// Vorlage fuer include/secrets.h — Datei kopieren, Werte eintragen.
// secrets.h ist in .gitignore und landet nicht im Repo.
//
// Diese Werte sind nur Startwerte: Sie werden beim allerersten Boot ins NVS
// geschrieben. Danach gilt immer, was im Einstellungs-Screen steht.
//
// Unveraendert (alles leer) ist das die oeffentliche Firmware: Die
// GitHub-Action (.github/workflows/release.yml) baut die Release-Dateien mit
// genau dieser Vorlage. Alles wird dann am Geraet eingerichtet. Deshalb hier
// keine Beispielwerte eintragen — ein "bb_..." wuerde als API-Key
// uebernommen, und das Geraet hielte ihn fuer gesetzt.

// WLAN. Wird beim ersten Boot ins NVS uebernommen, danach gilt der
// WLAN-Screen des Geraets. Leer lassen, um das Netz am Geraet zu waehlen.
// "Netzwerk vergessen" wirkt dauerhaft und wird von diesen Werten nicht
// wieder rueckgaengig gemacht.
#define WIFI_DEFAULT_SSID ""
#define WIFI_DEFAULT_PASS ""

// Im Heimnetz http:// empfohlen. Jeder https-Abruf handelt eine TLS-Sitzung
// aus; das kostet auf diesem Board so viel Rechenzeit und Speicherbandbreite,
// dass das Bild sichtbar "zuckt". Der Schalter "Zertifikat pruefen" hilft
// dagegen nicht — er ueberspringt nur die Pruefung, der Handshake bleibt.
// Fuer den Zugriff von aussen (Tunnel, Reverse Proxy) natuerlich https, dann
// aber im Einstellungs-Screen eintragen statt hier.
// Beispiele: URL "http://192.168.178.23:2342", API-Key "bb_...",
// Kamera-Token "bblt_...".
#define BAMBUDDY_DEFAULT_URL        ""
#define BAMBUDDY_DEFAULT_API_KEY    ""
#define BAMBUDDY_DEFAULT_PRINTER_ID 1
#define BAMBUDDY_DEFAULT_CAM_TOKEN  ""

// Beispiele: Host "192.168.178.10",
// Topic "bambuddy/printers/<PRINTER_SERIENNUMMER>/status".
#define BAMBUDDY_DEFAULT_MQTT_HOST  ""
#define BAMBUDDY_DEFAULT_MQTT_PORT  1883
#define BAMBUDDY_DEFAULT_MQTT_USER  ""
#define BAMBUDDY_DEFAULT_MQTT_PASS  ""
#define BAMBUDDY_DEFAULT_MQTT_TOPIC ""

// 1 = Status per MQTT (empfohlen), 0 = per HTTP abfragen
#define BAMBUDDY_DEFAULT_SOURCE_MQTT 0
