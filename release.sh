#!/usr/bin/env bash
#
# Legt die gebaute Firmware unter ihrer Versionsnummer in firmware-build/ ab.
#
# Die Datei aus .pio/build heisst bei jedem Build gleich (firmware.bin) und
# wird beim naechsten ueberschrieben. Damit laesst sich hinterher nicht mehr
# sagen, was auf dem Geraet liegt — und beim Web-Update waehlt man im Browser
# aus einer Reihe identisch benannter Dateien. Deshalb bekommt jede Fassung
# hier einen eigenen Namen aus version.txt.
#
#   ./release.sh                     vorhandenen Build ablegen
#   ./release.sh --build             vorher "pio run" laufen lassen
#   ./release.sh --force             bestehende Datei derselben Version ersetzen
#   ./release.sh --upload 192.168.1.23   danach aufs Geraet schicken
#   ./release.sh --no-release        nach dem Upload kein GitHub-Release
#
# Fuer --upload muss am Display "Einstellungen -> FIRMWARE -> Web-Update"
# eingeschaltet sein; die dort angezeigte Adresse ist das Ziel.
#
# Laeuft nach --upload nachweislich das neue Abbild, setzt das Skript den
# Tag FW_v<version>_for_bambuddy_v<getestet> und legt das GitHub-Release an
# (mit "gh", sonst steht der Link zum Anlegen da) — aber nur von einem
# sauberen, gepushten main und nur einmal je Version. Die .bin wird nicht
# angehaengt: Sie enthaelt die Zugangsdaten aus include/secrets.h.
#
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ENV_NAME="esp32-4848S040CIY1"
BUILD_BIN="$ROOT/.pio/build/$ENV_NAME/firmware.bin"
VERSION_FILE="$ROOT/version.txt"
OUT_DIR="$ROOT/firmware-build"

# Groesse einer OTA-Partition aus min_spiffs.csv (0x1E0000). Daran gemessen
# wird die Auslastung ausgegeben: Sobald das Abbild nicht mehr in den Slot
# passt, ist kein Web-Update mehr moeglich — das soll auffallen, bevor es
# soweit ist, und nicht erst am abgelehnten Upload.
SLOT_BYTES=$((0x1E0000))

do_build=0
force=0
do_release=1
upload_host=""

while [[ $# -gt 0 ]]; do
    case "$1" in
    --build) do_build=1 ;;
    --force) force=1 ;;
    --no-release) do_release=0 ;;
    --upload)
        # Adresse als eigenes Wort oder mit "=" — beides tippt sich jemand
        # aus dem Gedaechtnis so hin.
        if [[ $# -lt 2 || "$2" == -* ]]; then
            echo "--upload braucht eine Adresse, z.B. --upload 192.168.1.23" >&2
            exit 2
        fi
        upload_host="$2"
        shift
        ;;
    --upload=*) upload_host="${1#--upload=}" ;;
    -h | --help)
        sed -n '3,25p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'
        exit 0
        ;;
    *)
        echo "Unbekannte Option: $1" >&2
        exit 2
        ;;
    esac
    shift
done

# Ob mit oder ohne "http://" eingegeben: fuer curl braucht es das Schema, und
# niemand soll sich merken muessen, in welcher Form es erwartet wird.
upload_host="${upload_host#http://}"
upload_host="${upload_host#https://}"
upload_host="${upload_host%/}"

# --- Version lesen -------------------------------------------------------
if [[ ! -f "$VERSION_FILE" ]]; then
    echo "version.txt fehlt ($VERSION_FILE)" >&2
    exit 1
fi

# Erste nicht leere Zeile, ohne Kommentar und ohne Leerzeichen: so darf in
# der Datei auch eine Notiz stehen, ohne den Dateinamen zu verunstalten.
VERSION="$(grep -v '^[[:space:]]*#' "$VERSION_FILE" | grep -m1 '[^[:space:]]' | tr -d '[:space:]' || true)"

if [[ -z "$VERSION" ]]; then
    echo "version.txt enthaelt keine Version" >&2
    exit 1
fi

if [[ ! "$VERSION" =~ ^[A-Za-z0-9._+-]+$ ]]; then
    echo "Version '$VERSION' enthaelt Zeichen, die nicht in einen Dateinamen gehoeren" >&2
    exit 1
fi

# --- Bauen ---------------------------------------------------------------
if [[ $do_build -eq 1 ]]; then
    echo "==> pio run"
    (cd "$ROOT" && pio run)
fi

if [[ ! -f "$BUILD_BIN" ]]; then
    echo "Kein Build gefunden: $BUILD_BIN" >&2
    echo "Erst 'pio run' laufen lassen oder ./release.sh --build benutzen." >&2
    exit 1
fi

# --- Ist der Build noch aktuell? -----------------------------------------
# Eine alte firmware.bin unter neuer Versionsnummer abzulegen faellt erst auf,
# wenn die Aenderung auf dem Geraet fehlt — und dann sucht man den Fehler im
# Code statt im Ablauf.
newer="$(find "$ROOT/src" "$ROOT/include" "$ROOT/platformio.ini" \
    -newer "$BUILD_BIN" -type f -print -quit 2>/dev/null || true)"
if [[ -n "$newer" ]]; then
    echo "WARNUNG: $(basename "$newer") ist neuer als der Build." >&2
    echo "         Vermutlich fehlt ein 'pio run' (oder ./release.sh --build)." >&2
fi

# --- Ziel ----------------------------------------------------------------
mkdir -p "$OUT_DIR"
TARGET="$OUT_DIR/bambuddy-display-v$VERSION.bin"

unchanged=0
if [[ -e "$TARGET" && $force -ne 1 ]]; then
    if cmp -s "$BUILD_BIN" "$TARGET"; then
        # Kein Abbruch: Wer --upload angehaengt hat, will die Datei aufs
        # Geraet schicken — ob sie neu ist oder schon dalag, aendert daran
        # nichts.
        echo "Unveraendert: $(basename "$TARGET") liegt bereits vor."
        unchanged=1
    else
        echo "$(basename "$TARGET") existiert schon und hat einen anderen Inhalt." >&2
        echo "Version in version.txt erhoehen — oder mit --force ueberschreiben." >&2
        exit 1
    fi
fi

[[ $unchanged -eq 1 ]] || cp "$BUILD_BIN" "$TARGET"

# --- Auskunft ------------------------------------------------------------
size=$(wc -c <"$TARGET" | tr -d ' ')
pct=$((size * 100 / SLOT_BYTES))

# Die ersten acht Byte des ELF-Hashes. Er steht im App-Deskriptor ab Offset
# 0x20 des Abbilds, Feld app_elf_sha256 bei 0xB0, und wird beim Erzeugen der
# .bin eingetragen — er ist damit fuer jeden Build ein anderer.
#
# Nicht ausgelesen werden Datum und Version aus demselben Deskriptor: Die
# stammen aus Espressifs Uebersetzung der vorkompilierten IDF-Bibliothek
# ("Mar 5 2024") und haben mit diesem Build nichts zu tun. Der Zeitpunkt hier
# ist deshalb der der Datei, die Version die aus version.txt.
build_id="$(dd if="$TARGET" bs=1 skip=176 count=8 2>/dev/null | xxd -p)"
built_at="$(date -r "$BUILD_BIN" '+%d.%m.%Y, %H:%M')"

echo
echo "Abgelegt:      firmware-build/$(basename "$TARGET")"
echo "Version:       $VERSION"
echo "Groesse:       $((size / 1024)) KB von $((SLOT_BYTES / 1024)) KB ($pct % der OTA-Partition)"
echo "Gebaut:        $built_at"
echo "Build-Kennung: $build_id"
echo "SHA-256:       $(shasum -a 256 "$TARGET" | cut -d' ' -f1)"

if [[ -z "$upload_host" ]]; then
    echo
    echo "Diese Datei im Browser des Displays hochladen (Einstellungen -> FIRMWARE),"
    echo "oder gleich hier: ./release.sh --upload <adresse-aus-den-einstellungen>"
    exit 0
fi

# --- GitHub-Release --------------------------------------------------------
#
# Erst aufgerufen, wenn das Geraet die Build-Kennung der hochgeladenen Datei
# meldet: Ein Release steht damit fuer eine Fassung, die wirklich lief. Jede
# Bedingung, die nicht passt, bricht nur das Release ab, nie das Skript —
# der Upload ist zu diesem Zeitpunkt schon geglueckt.
publish_release() {
    cd "$ROOT"
    echo
    echo "==> GitHub-Release"

    # Getaggt wird HEAD. Das stimmt nur, wenn der Build aus genau diesem
    # Commit stammt: main, nichts Uncommittetes, nichts nach dem Build
    # geaendert, und auf GitHub derselbe Stand.
    local branch
    branch="$(git rev-parse --abbrev-ref HEAD 2>/dev/null || true)"
    if [[ "$branch" != "main" ]]; then
        echo "Kein Release: gebaut auf '$branch', Releases gibt es nur von main."
        return 0
    fi
    if [[ -n "$(git status --porcelain -- src include platformio.ini version.txt)" ]]; then
        echo "Kein Release: uncommittete Aenderungen in der Firmware."
        return 0
    fi
    if [[ -n "$newer" ]]; then
        echo "Kein Release: $(basename "$newer") ist neuer als der Build."
        return 0
    fi
    if ! git fetch -q --tags origin main; then
        echo "Kein Release: GitHub nicht erreichbar."
        return 0
    fi
    if [[ "$(git rev-parse HEAD)" != "$(git rev-parse origin/main)" ]]; then
        echo "Kein Release: main ist nicht gepusht oder liegt hinter origin/main."
        return 0
    fi

    # Ein Release je Firmware-Version. Das Web-Update mit --force laedt
    # dieselbe Nummer oft mehrmals hoch; dabei soll nichts Neues entstehen.
    local existing
    existing="$(git tag --list "FW_v${VERSION}_for_bambuddy_v*" | head -1)"
    if [[ -n "$existing" ]]; then
        echo "Kein neues Release: fuer $VERSION gibt es schon $existing."
        return 0
    fi

    local tested tag prev notes
    tested="$(sed -nE 's/.*#define BB_TESTED_VERSION "([^"]+)".*/\1/p' src/bambuddy_version.h)"
    if [[ -z "$tested" ]]; then
        echo "Kein Release: BB_TESTED_VERSION in src/bambuddy_version.h nicht gefunden."
        return 0
    fi
    tag="FW_v${VERSION}_for_bambuddy_v${tested}"
    prev="$(git tag --list 'FW_v*' --sort=-creatordate | head -1)"

    if ! git tag "$tag" HEAD; then
        echo "Tag $tag konnte nicht angelegt werden." >&2
        return 0
    fi
    if ! git push -q origin "refs/tags/$tag"; then
        # Sonst hielte der naechste Lauf die Version fuer veroeffentlicht.
        git tag -d "$tag" >/dev/null
        echo "Tag $tag konnte nicht gepusht werden." >&2
        return 0
    fi
    echo "Tag:           $tag"

    notes="Firmware $VERSION, getestet gegen Bambuddy v$tested. Build-Kennung \`$build_id\`."

    if command -v gh >/dev/null 2>&1 && gh auth status >/dev/null 2>&1; then
        local args=(release create "$tag" --title "$tag" --verify-tag --latest
            --generate-notes --notes "$notes")
        [[ -n "$prev" ]] && args+=(--notes-start-tag "$prev")
        if gh "${args[@]}"; then
            return 0
        fi
        echo "gh konnte das Release nicht anlegen." >&2
    else
        echo "gh ist nicht angemeldet (einmalig: gh auth login)."
    fi

    # Ohne gh: Tag steht, das Release ist dann ein Klick im Browser.
    local repo
    repo="$(git remote get-url origin | sed -E 's#^(https://github\.com/|git@github\.com:)##; s#\.git$##')"
    echo "Release im Browser anlegen (Tag und Titel sind vorbelegt):"
    echo "  https://github.com/$repo/releases/new?tag=$tag&title=$tag"
    [[ -n "$prev" ]] && echo "  Dort \"Previous tag\" = $prev waehlen und \"Generate release notes\" klicken."
    return 0
}

# --- Hochladen -----------------------------------------------------------
#
# Dasselbe, was das Formular im Browser schickt: ein Multipart-POST auf
# /update. Der Feldname spielt keine Rolle, das Geraet nimmt den einzigen
# Teil der Anfrage — er heisst hier trotzdem "firmware", damit ein Blick in
# den Serial-Log dasselbe zeigt wie beim Weg ueber die Seite.
echo
echo "==> Upload nach http://$upload_host/update"

if ! curl --fail --show-error --progress-bar \
    --connect-timeout 5 --max-time 600 \
    -F "firmware=@$TARGET" \
    "http://$upload_host/update"; then
    echo >&2
    echo "Upload fehlgeschlagen." >&2
    echo "Laeuft das Web-Update? Einstellungen -> FIRMWARE, dort steht die Adresse." >&2
    exit 1
fi
echo

# --- Nachsehen, was jetzt laeuft -----------------------------------------
#
# Das Geraet startet nach dem letzten Byte neu und braucht ein paar Sekunden,
# bis Netzwerk und Webserver wieder stehen. Die Build-Kennung von der Seite
# gegen die der hochgeladenen Datei zu halten ist die einzige Antwort auf die
# Frage, die nach jedem Update kommt: laeuft das neue Abbild wirklich?
echo "==> Warte auf den Neustart"

for _ in $(seq 1 20); do
    sleep 3
    page="$(curl -s --connect-timeout 3 --max-time 5 "http://$upload_host/" || true)"
    [[ -z "$page" ]] && continue

    running="$(printf '%s' "$page" |
        sed -n 's/.*Build-Kennung<\/td><td>\([0-9a-f]*\)<.*/\1/p' | head -1)"
    [[ -z "$running" ]] && continue

    if [[ "$running" == "$build_id" ]]; then
        echo "Laeuft: $build_id — das ist die soeben hochgeladene Fassung."
        [[ $do_release -eq 1 ]] && publish_release
        exit 0
    fi

    echo "Das Geraet meldet Build $running, erwartet war $build_id." >&2
    echo "Der Upload kam an, aber gebootet wurde etwas anderes." >&2
    exit 1
done

echo "Das Geraet hat sich innerhalb einer Minute nicht zurueckgemeldet." >&2
echo "Der Upload war erfolgreich; sieh am Display nach, ob es neu gestartet ist." >&2
exit 1
