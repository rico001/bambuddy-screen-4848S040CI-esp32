# Projektnotizen

Display für eine selbst gehostete [Bambuddy](https://wiki.bambuddy.cool)-Instanz
auf einem Sunton ESP32-4848S040CI (480x480, LVGL 9.2).

**Getestet gegen Bambuddy-Version: v1.4.1**
**Letzte Prüfung: 2027-01-01, 13:58 Uhr — Instanz von v1.3.2 auf v1.4.1
(1.4.0 dazwischen übersprungen, beide Release Notes gelesen: jeweils „no
breaking API changes“). Schemavergleich: kein genutzter Endpunkt,
Parameter oder Antwortfeld entfernt oder umbenannt, nur optionale Felder
dazu (`queue_preheat`, `panda_breath`, `label`, `clears_plate` …). Live
geprüft (Drucker RUNNING): alle Status-, AMS-, Queue-, Archiv-,
Smart-Plug- und Filamentfelder, `print/objects`, Snapshot (JPEG, mit
Token und jetzt auch mit API-Key), Thumbnail (PNG), Cover (PNG; mit
zusätzlichem Kamera-Token weiter 401), MQTT 3,0 KB von 8 KB, HMS-Skala
unverändert. Angepasst: Materialableitung beim AMS-Slot. Bambuddy 1.4.1
(#4006) erkennt zusammengesetzte Arten wie PETG-CF, PLA-CF oder PA6-CF,
vorher machte es wie das Display „PETG“ daraus. `bambuddy_filament.cpp`
bildet die neue Erkennung nach (gegen alle 103 integrierten Profile mit
dem Frontend verglichen: identisch), Materialknöpfe von 32 auf 48. Offen:
`hms_errors` per MQTT weiter leer, Aufbau der Einträge nicht live
gesehen**

Dieselbe Versionsnummer steht ein zweites Mal im Code, als
`BB_TESTED_VERSION` in `src/bambuddy_version.h`. Das Display fragt die
laufende Fassung selbst ab und vergleicht sie damit: Der System-Screen zeigt
oben rechts ein grünes Ausrufezeichen, wenn beide übereinstimmen, sonst ein
rotes. **Beide Stellen zusammen ändern** — sonst behauptet das Gerät eine
Abweichung, die es nicht gibt, oder verschweigt eine, die es gibt.

---

## Update-Prompt

> Prüfe, ob dieses Projekt noch zur laufenden Bambuddy-Version passt, und
> passe es an, wo nötig.

Ablauf:

**1. Version feststellen.**

```bash
curl -s -H "X-API-Key: $KEY" {BASE_URL}/api/v1/updates/check
```

```jsonc
{
  "update_available": false,
  "current_version": "1.2.5.2",   // <- DIESE laeuft im Smarthome: massgeblich
  "latest_version":  "1.2.5.2",   //    nur auf GitHub verfuegbar: ignorieren
  ...
}
```

**Verglichen wird ausschliesslich gegen `current_version`.** Nur diese
Fassung laeuft auf der Instanz, und nur ihre API bedient das Display.
`latest_version` sagt lediglich, ob Rico seine Instanz aktualisieren
koennte — fuer diesen Abgleich ist der Wert bedeutungslos.

Ist `update_available` wahr, das erwaehnen (die Instanz hinkt hinterher),
aber **nicht** gegen `latest_version` anpassen: Code gegen eine Version zu
schreiben, die nirgends laeuft, macht das Display sofort kaputt.

Ohne API-Key geht ersatzweise `GET /api/v1/updates/version` — liefert
ebenfalls die **laufende** Fassung (laut Beschreibung „Get current
application version"), nicht die verfuegbare.

`BASE_URL` steht in `include/secrets.h` (`BAMBUDDY_DEFAULT_URL`) oder auf
dem Gerät unter Einstellungen → Bambuddy; ist die lokale Adresse von hier
aus nicht erreichbar, tut es die Tunnel-Adresse. Stimmt `current_version`
mit der oben genannten überein, ist nichts zu tun — dann das melden und
aufhören.

**2. Aktuelle API-Beschreibung holen.**

```bash
curl -s {BASE_URL}/openapi.json -o bambuddy-docs/api/api-docs.json
```

Die interaktive Fassung liegt unter `{BASE_URL}/docs`. Die lokale Kopie in
`bambuddy-docs/api/api-docs.json` ist der Stand, gegen den dieser Code
entwickelt wurde — sie wird mit diesem Schritt aktualisiert.

**3. Release Notes lesen — auf der Instanz und auf GitHub.**

Ein Schemavergleich findet nur, was sich im Schema zeigt. Bedeutungs- und
Verhaltensänderungen stehen ausschließlich in den Release Notes: die neue
HMS-Skala in 1.2.5.7, die Bildrouten ohne Kamera-Token, der in 1.3.2 auf das
Vierfache gewachsene MQTT-Payload. Deshalb beide Quellen lesen:

- `release_notes` aus `GET /updates/check` (Schritt 1) — die Notes der
  laufenden Fassung.
- **<https://github.com/maziggy/bambuddy/releases>** — dort stehen auch die
  Versionen dazwischen, falls die Instanz mehrere übersprungen hat, und die
  täglichen Vorabversionen (`…-daily.JJJJMMTT`). `gh` ist hier nicht
  installiert; die Liste kommt auch ohne Anmeldung:

  ```bash
  curl -s 'https://api.github.com/repos/maziggy/bambuddy/releases?per_page=10'
  ```

  Jeder Eintrag hat `tag_name`, `published_at`, `prerelease` und den Text in
  `body`.

**Alle Releases seit der zuletzt geprüften Fassung** (Kopf dieser Datei) bis
einschließlich `current_version` lesen, nicht nur die neueste. Je Release
zuerst „Before you update“ und den Satz zu API-Änderungen („There are no API
changes“, „no breaking API changes“ usw.) lesen, dann die Einträge unter
New/Changed/Fixes nach allem durchsuchen, was das Display berührt:

- genannte Endpunkte oder Methoden (`` `POST /…` ``), „API“, „removed“,
  „renamed“, „deprecated“, „breaking“,
- Felder und Begriffe, die das Display auswertet: Status, `state`,
  `remaining_time`, `layer_num`, HMS/`severity`, AMS/Slot/Tray, Queue,
  Archiv/Läufe, Smart Plug/Auto-Off, Cover/Thumbnail/Snapshot/Token,
  API-Key-Rechte, `print/objects`,
- **MQTT**, besonders `bambuddy/printers/{serial}/status`: neue Felder lassen
  den Payload wachsen (siehe Abschnitt zu MQTT unten).

Jeden Treffer gegen den Code halten und in der Zusammenfassung sagen, ob er
das Display betrifft. Auch Verhaltensänderungen auf dem Server zählen, die
das Display nachbildet oder umgeht. Beispiel: Bambuddys Auto-Off wartet ab
1.4.0 (#3660) auf eine laufende AMS-Trocknung. Das Display schaltet die
Steckdose aber selbst und bekommt diese Schonung nicht mit.

**Vorabversionen nur als Vorwarnung lesen, nie dagegen anpassen.** Sie
laufen nicht auf der Instanz (siehe Schritt 1). Was dort an kommenden
Änderungen steht, in der Zusammenfassung erwähnen, damit es beim nächsten
Durchlauf nicht überrascht.

**4. Endpunkte, Parameter und Felder prüfen.**
Es genügt nicht, dass ein Pfad noch existiert — er muss sich **genauso
benutzen lassen wie bisher**. Deshalb alle drei Ebenen abgleichen:

```bash
grep -rn 'bambuddy_url("' src/*.cpp        # aufgerufene Endpunkte
grep -rn 'filter\[' src/*.cpp              # ausgewertete Antwortfelder
```

- **Endpunkt:** Pfad und HTTP-Methode noch vorhanden?
- **Parameter:** Heißen die mitgeschickten Query-Parameter noch gleich, sind
  sie weiterhin erlaubt, und ist keiner neu als Pflicht dazugekommen?
  Ebenso die Rumpffelder bei `POST /queue/`
  (`printer_id`, `archive_id`, `manual_start`).
- **Antwortfelder:** Existieren alle Felder aus den `JsonDocument
  filter`-Blöcken noch im zugehörigen Schema (`PrinterStatus`,
  `PrintQueueItemResponse`, `ArchiveResponse`, Smart-Plug-Antwort)?

Der letzte Punkt ist der heimtückische: Ein umbenanntes oder entferntes
Antwortfeld erzeugt keinen Fehler, sondern stillschweigend eine Null. Auf
dem Display steht dann dauerhaft „0 %" oder „Unbekannt", und niemand weiß,
warum. Deshalb Feld für Feld gegen das Schema prüfen, nicht nur den Pfad.

Ändert sich etwas an Bedeutung oder Einheit eines Feldes (etwa Sekunden
statt Minuten), fällt das in keinem Schema auf — bei verdächtigen Werten
gegen die Anzeige des Druckers gegenprüfen.

**5. Abweichungen im Code nachziehen.**
Endpunkte, Parameter und Feldnamen anpassen. Bei entfernten Endpunkten nach
dem vorgesehenen Ersatz suchen: Bambuddy liefert ihn oft in der
Fehlerantwort mit (siehe unten).

**6. Kopf dieser Datei nachführen — immer, auch wenn nichts zu tun war.**

```markdown
**Getestet gegen Bambuddy-Version: v1.2.5.2**
**Letzte Prüfung: 2026-08-08, 14:02 Uhr — unverändert**
```

- `Getestet gegen …` auf `current_version` setzen, sobald ein Durchlauf diese
  Fassung tatsächlich durchgeprüft hat — auch wenn dabei kein Code angepasst
  werden musste. Die Zeile sagt aus, gegen welche Version geprüft wurde, nicht
  wann zuletzt etwas kaputt war; bliebe sie stehen, behauptete der
  System-Screen eine Abweichung, die die Prüfung gerade widerlegt hat.
- `Letzte Prüfung` **bei jedem Durchlauf** auf Datum **und Uhrzeit** setzen
  (`date '+%Y-%m-%d, %H:%M'`), dahinter das Ergebnis: `unverändert` oder eine
  knappe Zusammenfassung der Anpassungen.
- Wird `Getestet gegen …` geändert, **alle drei weiteren Stellen im selben Zug
  mitziehen** — sonst widersprechen sie einander:
  1. `BB_TESTED_VERSION` in `src/bambuddy_version.h` (daran hängt das
     Ausrufezeichen im System-Screen),
  2. die Überschrift `## Genutzte Endpunkte (Stand vX.Y.Z)` weiter unten,
  3. `## Tested With` in `README.md` — das ist die einzige Versionsangabe
     ausserhalb dieser Datei und des Codes und wird deshalb am leichtesten
     vergessen. Zu finden mit `grep -rn '1\.4\.1' README.md CLAUDE.md src/`
     (die zuletzt geprüfte Version einsetzen).

Ohne diesen Zeitstempel weiß beim nächsten Mal niemand, ob die Prüfung von
gestern oder von vor einem halben Jahr stammt — und damit auch nicht, wie
viel Vertrauen die Aussage „passt noch" verdient.

---

## Was die API bisher verlangt hat

Erfahrungen aus vorangegangenen Anpassungen — beim nächsten Update zuerst
hier nachsehen:

- **Fehlerantworten enthalten `{"detail": "..."}` mit Klartext.** Als
  `/archives/{id}/reprint` entfernt wurde, stand die Lösung wörtlich darin:
  *„Direct archive reprint has been removed. Create a print queue item with
  POST /queue/."* Der Text wird deshalb ausgelesen und in der Oberfläche
  angezeigt (`read_error_detail()` in `bambuddy_archive.cpp`) — bei neuen
  Modulen genauso halten.
- **Archivdruck läuft zweistufig:** `POST /queue/` mit
  `{"printer_id":N,"archive_id":M,"manual_start":true}` anlegen, dann
  `POST /queue/{id}/start`. `manual_start` verhindert, dass der Auftrag
  losläuft, bevor die Rückfrage zur Druckplatte beantwortet ist. Seit 1.4.1
  (#4086) bekommen die weggelassenen Optionen (Zeitraffer, Bettnivellierung,
  Kalibrierungen) die Vorgaben aus **Settings > Print Queue** statt
  Bambuddys fester Standardwerte. Ein Archivdruck vom Display läuft also so
  wie einer aus der Weboberfläche, und das ist gewollt.
- **Bilder: je nach Route ein anderer Weg — seit 1.2.5.7 getrennt.**
  `/printers/{id}/camera/snapshot` nimmt den **Kamera-Token** in der URL
  (`?token=`), das Display nutzt ihn. Seit 1.4.0 (#3707) geht dort auch der
  API-Key im Header (live geprüft: 200 image/jpeg), bis 1.3.2 ergab er 401.
  Umgestellt ist das nicht, der Token funktioniert weiter.
  `/printers/{id}/cover` und `/archives/{id}/thumbnail` nehmen den
  Kamera-Token dagegen **nicht mehr** an, sondern nur den **API-Key im
  Header** (oder einen Media-Token aus `POST /auth/media-token`, gedacht für
  Browser). Heimtückisch: Steht ein Kamera-Token zusätzlich in der URL,
  kommt **trotz gültigem Header 401** — „Vorschau wird geladen …" bleibt
  dann ewig stehen. In der API-Beschreibung sah das nur wie ein neuer
  *optionaler* Header-Parameter aus. Deshalb bei jedem Durchlauf alle drei
  Bildrouten einmal echt abrufen und auf `200 image/…` prüfen.
- **Wartet der Drucker auf `awaiting_plate_clear`**, wird jeder Start
  abgelehnt. Vorher `POST /printers/{id}/clear-plate` schicken.
- **Einheiten sind nicht dokumentiert.** `print_time_seconds` in der
  Warteschlange ist in Sekunden, `remaining_time` im Druckerstatus in
  **Minuten**. Das wurde am 2026-11-08 an einem echten Druck bestätigt: Der
  Auftrag hatte 1378 s, also etwa 23 min, und bei 21 % meldete
  `remaining_time` 18.
- **`layer_num` kann während des Drucks bei 0 stehen bleiben** (beobachtet
  2026-11-08, 1.3.0, P1S: bei 21–23 % Fortschritt `layer_num` 0 von 97,
  `progress` und `remaining_time` liefen normal). Das Feld existiert und
  heißt so, der Wert kommt also vom Server bzw. Drucker. Keine Anpassung
  im Display nötig. Zeigt das Display „Schicht 0“, zuerst die
  Bambuddy-Weboberfläche vergleichen.
- **Beim AMS-Slot rechnet das Frontend mit, was die API verlangt.**
  `POST /slots/{ams}/{tray}/configure` fordert `nozzle_temp_min/max`,
  `tray_type` und `tray_info_idx` — in der Oberfläche gibt die niemand ein.
  Bambuddys JavaScript leitet sie aus dem Profilnamen ab: Temperaturen aus
  einer festen Materialtabelle (PLA 190–230, PETG/PCTG 220–260, ABS/ASA
  240–280, TPU 200–240, PC 260–300, PA 250–290, sonst 190–230), bei lokalen
  Presets aus deren eigenen Werten, falls vorhanden. `tray_info_idx` ist bei
  integrierten Filamenten die `filament_id`, bei lokalen Presets **nicht**
  die Preset-ID, sondern die generische Kurz-ID des Materials
  (`PLA → GFL99`). `bambuddy_filament.cpp` bildet das nach — weicht es ab,
  bekommt derselbe Slot je nach Bedienweg andere Temperaturen.
  Nachzulesen im ausgelieferten Frontend — seit 1.3.0 nicht mehr in
  `index-*.js`, sondern in `{BASE_URL}/assets/ConfigureAmsSlotModal-*.js`
  (Suche nach `GFL99`; zum Auffinden siehe „Frontend durchsuchen" unten).
  **Die Materialerkennung selbst steht seit 1.4.1 in einer eigenen Datei,
  `assets/printerFilamentTypes-*.js`** (rund 1 KB, Suche nach `PETG-CF`):
  eine Liste von 44 Arten samt zusammengesetzten wie PETG-CF, PA6-CF oder
  PLA-AERO, dazu der Alias NYLON → PA. Zuerst werden zwei aufeinanderfolgende
  Wörter mit Bindestrich verbunden („PETG CF“), sonst gewinnt die längste
  Art, die als ganzes Wort vorkommt. Bis 1.4.0 galt der Bindestrich als
  Wortgrenze, und aus „PETG-CF“ wurde „PETG“ (#4006). Bei lokalen Presets
  gilt das Material aus dem Namen, sofern es in der Liste steht, erst sonst
  das Feld `filament_type`. Bei jedem Durchlauf die Liste in
  `MATERIALS[]` mit der Datei vergleichen. Am schnellsten geht das, wenn
  man die Ableitung für alle Namen aus `GET /cloud/builtin-filaments`
  einmal in C (Funktionen aus `bambuddy_filament.cpp`) und einmal als
  Nachbau des JavaScript rechnet und die Ergebnisse vergleicht.
  Bei Zweifeln über das Verhalten der
  Oberfläche ist das die verlässlichste Quelle — verlässlicher als die
  API-Beschreibung, die bei `tray_info_idx` in die Irre führt.
- **Manche Endpunkte sind für API-Schlüssel gesperrt**, unabhängig von
  deren Rechten. `PUT /printers/{id}/slot-presets/{ams}/{tray}` antwortet
  mit `403 {"detail":"API keys cannot be used for administrative
  operations"}` — lesen geht, schreiben nie. Das Display verzichtet deshalb
  darauf, die Zuordnung Slot → Profil zu vermerken. Bei einem 403 also
  zuerst den Klartext lesen: „ohne Cloud-Zugriff" ist eine Einstellung am
  Schlüssel, „administrative operations" dagegen eine Regel des Servers, an
  der sich nichts drehen lässt.
- **„Nach dem Druck ausschalten" ist über einen API-Key nicht zu setzen.**
  Die Dauereinstellung lebt an der Steckdose (`auto_off` in
  `SmartPlugResponse`), und `PATCH /smart-plugs/{id}` antwortet mit
  `403 "API keys cannot be used for administrative operations"`. Der
  Auftragsschalter `auto_off_after` in `PATCH /queue/{id}` ist zwar erlaubt,
  aber nur solange der Eintrag `pending` ist (`400 "Can only update pending
  items"`) — und ein am Drucker selbst gestarteter Druck hat gar keinen
  Eintrag. Das Display macht es deshalb selbst: Zustandswechsel beobachten
  und `POST /smart-plugs/{id}/control` schicken, was ein Key darf. Welche
  Dose den Drucker versorgt, beantwortet `GET
  /smart-plugs/by-printer/{printer_id}` (Feld `controls_printer_power`) —
  diese Auswahl nicht selbst nachbauen, sie hat in 1.2.5.3 gerade erst einen
  Fehler behoben bekommen.
- **Seit 1.3.0 haben `GET /smart-plugs/` und `GET
  /smart-plugs/by-printer/{id}` kein Schema mehr** (Antwort `{}` in der
  API-Beschreibung, wie bei `print/objects`). Ein Schemavergleich meldet
  dort nur „alles weg“ und hilft nicht. Also live abrufen und prüfen, dass
  `id`, `name`, `enabled`, `last_state` und `controls_printer_power` noch
  kommen (Stand 1.3.0: ja). `/{id}/status` hat sein Schema behalten.
- **Archive haben seit 1.3.0 Läufe** (`run_id`, `latest_run_id`, `GET
  /archives/{id}/runs`). Ein erneuter Druck aus der Warteschlange legt kein
  neues Archiv mehr an, sondern einen Lauf im bestehenden. Die Felder
  `status`, `printer_id`, `started_at` usw. in `ArchiveResponse` sind
  *deprecated* und beschreiben nur noch den letzten Lauf. Das Display liest
  `status` weiterhin (`bambuddy_archive.cpp`), denn es wird noch geliefert.
  Fällt es in einer späteren Version weg, steht im Archiv stillschweigend
  kein Status mehr: dann auf `GET /archives/{id}/runs` umstellen. Der
  Query-Filter `?printer_id=` bei `GET /archives/` ist **nicht**
  deprecated.
- **`GET /printers/{id}/print/objects` hat kein Schema.** In der
  API-Beschreibung steht als Antwort nur `{}` — der tatsaechliche Aufbau
  wurde an der laufenden Instanz abgelesen und lautet:
  `{"objects":[{"id":121,"name":"Körper1.stl","x":…,"y":…,"skipped":false}],
  "total":2,"skipped_count":0,"is_printing":true,"bbox_all":[…]}`. Weil kein
  Schema daran haengt, wuerde eine Umbenennung hier bei der naechsten
  Pruefung durch alle Raster fallen: `bambuddy_skip.cpp` zeigte dann eine
  leere Liste, ohne dass etwas nach einem Fehler aussieht. Also bei jedem
  Durchlauf einmal von Hand abrufen. `id` ist die `identify_id` des
  Druckers und zugleich das, was `POST /print/skip-objects` erwartet —
  dessen Rumpf ist die blosse Liste dieser Zahlen (`[121,157]`), kein Objekt
  darum herum.
- **Die Bedeutung von `hms_errors[].severity` hat sich in 1.2.5.7
  geändert, ohne dass das Schema es zeigt.** Vorher vier Stufen (1 = schwer
  … 4 = Hinweis), seitdem die Stufe des Druckers selbst: 1 = Fehler,
  2 = Warnung, 3 = Hinweis, alles andere „Unbekannte Stufe". Stand nur in
  den Release Notes. Die verlässliche Zuordnung steht im Frontend
  (seit 1.3.1 in `{BASE_URL}/assets/camWallControls-*.js`, in 1.3.0 noch
  `CameraWall-*.js`; Suche nach `hmsErrors.severityError`) — bei jedem Durchlauf mit
  `bambuddy_hms_severity_text()` abgleichen. Seit 1.2.5.7 liefert jeder
  Eintrag außerdem `description` (Bambus eigener Klartext), die das Display
  bisher nicht auswertet.
- **Frontend durchsuchen: Seit 1.3.0 ist das JavaScript aufgeteilt.**
  `index-*.js` hat nur noch rund 360 KB, der Rest liegt in rund 230
  Nachlade-Dateien. Alle laden und dann suchen:
  `curl -s {BASE_URL}/ | grep -oE '/assets/index-[^"]+\.js'` liefert die
  Hauptdatei. Darin listet `grep -oE 'assets/[A-Za-z0-9_.-]+\.js'` die
  übrigen Dateien. Jede einzeln laden und mit `grep -l` nach dem Suchbegriff
  fragen. Die Dateinamen tragen einen Hash und ändern sich mit jeder
  Version.
- **Die Release Notes stehen im Feld `release_notes` von `GET
  /updates/check`** und, mit allen Zwischen- und Vorabversionen, unter
  <https://github.com/maziggy/bambuddy/releases> (Schritt 3). Sie sind die
  einzige Quelle für Bedeutungsänderungen wie die HMS-Skala, und jede
  Version hat dort einen Abschnitt „Before you update“ mit den
  API-Änderungen. Bei jedem Durchlauf lesen.
- **`state` ist ein freier String** vom Drucker (IDLE, RUNNING, PAUSE,
  FINISH, FAILED, PREPARE), kein Enum der API. Unbekannte Werte müssen
  durchgereicht statt verschluckt werden.

## Genutzte Endpunkte (Stand v1.4.1)

| Endpunkt | Datei |
|---|---|
| `GET /printers/{id}/status` | `bambuddy_api.cpp`, `bambuddy_queue.cpp` |
| `POST /printers/{id}/print/{pause,resume,stop}` | `bambuddy_api.cpp` |
| `POST /printers/{id}/chamber-light?on=` | `bambuddy_api.cpp` |
| `POST /printers/{id}/print-speed?mode=` | `bambuddy_api.cpp` |
| `POST /printers/{id}/{xy-jog,bed-jog,extruder-jog,home-axes}` | `bambuddy_api.cpp` |
| `POST /printers/{id}/clear-plate` | `bambuddy_queue.cpp`, `bambuddy_archive.cpp` |
| `GET /printers/{id}/print/objects` · `POST /printers/{id}/print/skip-objects` | `bambuddy_skip.cpp` |
| `GET /printers/{id}/cover` · `camera/snapshot` | `bambuddy_cover.cpp`, `bambuddy_camera.cpp` |
| `GET /queue/` · `POST /queue/` · `POST /queue/{id}/start` · `DELETE /queue/{id}` | `bambuddy_queue.cpp`, `bambuddy_archive.cpp` |
| `GET /archives/` · `DELETE /archives/{id}` · `GET /archives/{id}/thumbnail` | `bambuddy_archive.cpp`, `bambuddy_cover.cpp` |
| `GET /smart-plugs/` · `/{id}/status` · `POST /{id}/control` | `bambuddy_smart_plugs.cpp` |
| `GET /cloud/builtin-filaments` · `GET /local-presets/` | `bambuddy_filament.cpp` |
| `GET /printers/{id}/slot-presets` | `bambuddy_filament.cpp` |
| `POST /printers/{id}/slots/{ams}/{tray}/configure` · `POST /printers/{id}/ams/{ams}/tray/{tray}/reset` | `bambuddy_filament.cpp` |
| `GET /updates/check` (Ersatz: `GET /updates/version`) | `bambuddy_version.cpp` |

MQTT liest denselben Status über das Topic aus den Einstellungen
(`bambuddy/printers/{serial}/status`) — dieselben Feldnamen wie die
HTTP-Antwort, nur `printer_name` statt `name`. Ausgewertet wird beides von
`bambuddy_status_from_json()` in `bambuddy_status_parse.h`.

**Der MQTT-Payload wächst mit den Versionen, und zu groß heißt still
verworfen.** Seit 1.3.2 trägt er zusätzlich `ams` (komplett, mit
Trocknerwerten, ~1,6 KB je Einheit), `vt_tray`, `hms_errors`,
`door_open` und `active_extruder`: gemessen 2,8 KB mit einem AMS, vorher
~0,7 KB. In 1.4.1 während eines Drucks 3,0 KB (AMS-Teil 1,8 KB). PubSubClient verwirft eine Nachricht über `MQTT_BUFFER`
(`bambuddy_mqtt.cpp`, jetzt 8 KB) ohne Fehler und ohne Logzeile, und das
Display bleibt auf dem letzten Stand stehen. Deshalb bei jedem Durchlauf
eine echte Nachricht mitlesen und die Größe gegen den Puffer halten:
`mosquitto_sub -h … -u … -P … -t '<Topic>' -C 1 | wc -c` (Zugangsdaten
in `include/secrets.h`). AMS aus MQTT wird weiterhin verworfen und nur
per HTTP geladen. `on_message()` liest den Payload mit Filter ein — wertet
der Parser ein neues Feld aus, muss es dort mit in den Filter.

---

## Arbeitsweise

- **Nicht bauen oder flashen.** `pio run` macht Rico selbst nach jeder
  Änderung; Änderungen also schreiben und kurz zusammenfassen.
- **Bei jeder Änderung an der Firmware `version.txt` hochzählen** — im
  selben Zug wie die Codeänderung, ohne Rückfrage. Normalfall: letzte
  Stelle +1 (`1.0.8` → `1.0.9`). Maßgeblich ist, ob die aktuelle Nummer
  schon gebaut wurde: Liegt `firmware-build/bambuddy-display-v<version>.bin`
  bereits vor, erhöhen; fehlt sie noch, gehören die Änderungen zur selben,
  noch unveröffentlichten Nummer und es bleibt dabei. Grund: `release.sh` benennt die `.bin` danach, und
  `ota-updat-example.sh` lädt mit `--force` hoch — ohne neue Nummer
  überschreibt es stillschweigend die vorige Datei, und am Gerät ist nicht
  zu erkennen, welcher Stand läuft. Nur Doku/Skripte geändert (nichts unter
  `src/`, `include/`, `platformio.ini`) → nicht erhöhen. In der
  Zusammenfassung die neue Nummer nennen.
- **Releases entstehen über `release.sh` und eine GitHub-Action.** Nach
  `--upload`, sobald das Gerät die neue Build-Kennung meldet, pusht
  `release.sh` den Tag `FW_v<version>_for_bambuddy_v<getestet>` (aus
  `version.txt` und `BB_TESTED_VERSION`). Nur von sauberem, gepushtem
  `main`, einmal je Version. Folge für die Reihenfolge: erst mergen und
  pushen, dann flashen, sonst entsteht kein Release. Der Tag startet
  `.github/workflows/release.yml`: Sie baut mit `secrets.example.h` (ohne
  Zugangsdaten) und hängt `…-update.bin` (Web-Update) und `…-full.bin`
  (erster Flash ab `0x0`) ans Release. Danach ruft sie `pages.yml` auf:
  Die Seite aus `site/` geht mit der neuen `-full.bin` und einem
  `manifest.json` für ESP Web Tools auf GitHub Pages (Web-Installer).
  Bilder in `site/img/` vorher von EXIF befreien.
- **Nie eine lokal gebaute `.bin` veröffentlichen** — sie enthält die Werte
  aus `include/secrets.h` (WLAN, API-Key, MQTT). Und `secrets.example.h`
  muss leer bleiben: Jeder Wert dort wird Startwert der öffentlichen
  Firmware, auch Beispiele wie `"bb_..."`.
- Git-Bibliotheken in `platformio.ini` sind auf Commits festgelegt, damit
  die Action mit denselben Ständen baut wie der lokale Build. Beim
  Aktualisieren den Commit bewusst hochsetzen.
- Nach Änderungen an `include/lv_conf.h` muss `.pio/build` gelöscht werden,
  sonst greifen sie nicht.
