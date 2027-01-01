'use strict';
const form = document.querySelector('form');
const fields = form.elements;
const button = form.querySelector('button');
const test = document.querySelector('#test');
const statusText = form.querySelector('output');
const broker = document.querySelector('#broker');
const encoder = new TextEncoder();

function updateSource() {
  broker.hidden = broker.disabled = !fields.src.checked;
}
fields.src.onchange = updateSource;
updateSource();
test.disabled = button.disabled = !navigator.serial;
statusText.textContent = button.disabled
  ? 'Öffne diese Seite über HTTPS in Chrome oder Edge am Computer.' : '';

function settings() {
  const data = Object.fromEntries(new FormData(form));
  data.src = fields.src.checked;
  data.pid = Number(data.pid);
  data.mport = data.src ? Number(data.mport) : 1883;
  for (const input of form.querySelectorAll('input[maxlength]')) {
    const value = data[input.name] ?? '';
    if (encoder.encode(value).length > input.maxLength || (input.required && !input.matches(':disabled') && !value.trim())) {
      input.focus();
      throw new Error('Bitte das markierte Feld prüfen. Umlaute zählen als mehrere Bytes.');
    }
    data[input.name] = value;
  }
  return JSON.stringify(data);
}

async function exchange(reader, writer, message, expected) {
  const decoder = new TextDecoder();
  let buffer = '';
  const timer = setTimeout(() => reader.cancel().catch(() => {}), expected === 'READY' ? 10000 : 45000);
  try {
    await writer.write(encoder.encode(message + '\n'));
    for (;;) {
      const {value, done} = await reader.read();
      if (done) throw new Error('Keine Bestätigung. Prüfe Anschluss und Firmware-Version am Display.');
      const lines = (buffer + decoder.decode(value, {stream:true})).split('\n');
      buffer = lines.pop().slice(-80);
      for (const line of lines) {
        const reply = line.trim();
        if (expected === 'TEST' && reply.startsWith('BB1 TEST ')) return report(reply);
        if (reply === 'BB1 ' + expected) return;
        if (reply === 'BB1 BUSY') throw new Error('Das Display ist beschäftigt. Schließe offene Dialoge und versuche es erneut.');
        if (reply === 'BB1 CANCEL') throw new Error('Nicht bestätigt. Die Einstellungen bleiben unverändert.');
        if (reply === 'BB1 KEY') throw new Error('Gib den API-Key für diese Serveradresse ein.');
        if (reply === 'BB1 INVALID') throw new Error('Eingaben ungültig. Bitte Felder prüfen.');
        if (reply === 'BB1 STORAGE') throw new Error('Speicherfehler. Die bisherige Konfiguration bleibt aktiv.');
      }
    }
  } finally {
    clearTimeout(timer);
  }
}

function report(reply) {
  const [, , wifi, printer, mqtt, camera] = reply.split(' ');
  if (wifi === 'WIFI') throw new Error('WLAN nicht verbunden. Warte kurz und prüfe das WLAN am Display.');
  const api = {
    OK: 'Bambuddy antwortet, Drucker online',
    OFFLINE: 'Bambuddy antwortet, Drucker offline',
    CONFIG: 'Bambuddy-Einstellungen unvollständig',
    SERVER: 'Keine erfolgreiche Antwort von Bambuddy',
    FORMAT: 'Unerwartete Antwort von Bambuddy',
    MISSING: 'Drucker oder API-Pfad nicht gefunden',
    AUTH: 'Zugriff verweigert, API-Key und Berechtigungen prüfen'
  };
  const labels = {OK:'erfolgreich', SKIP:'nicht eingerichtet', FAIL:'fehlgeschlagen'};
  if (wifi !== 'ONLINE' || !Object.hasOwn(api, printer) ||
      !Object.hasOwn(labels, mqtt) || !Object.hasOwn(labels, camera))
    throw new Error('Ungültige Testantwort.');
  statusText.className = printer === 'OK' && mqtt !== 'FAIL' && camera !== 'FAIL' ? 'ok' : '';
  return ['WLAN verbunden', api[printer], 'MQTT-Verbindung: ' + labels[mqtt],
          'Kamerabild: ' + labels[camera]].join('\n');
}

async function connect(event) {
  const testing = event.currentTarget === test;
  event.preventDefault();
  if (button.disabled) return;
  test.disabled = button.disabled = true;
  statusText.className = '';
  let port, reader, writer;
  try {
    const json = testing ? null : settings();
    port = await navigator.serial.requestPort();
    await port.open({baudRate:115200});
    reader = port.readable.getReader();
    writer = port.writable.getWriter();
    statusText.textContent = 'Display wird erkannt …';
    await exchange(reader, writer, 'BB1?', 'READY');
    if (testing) {
      statusText.textContent = 'Prüfe WLAN, Drucker, MQTT und Kamera …';
      statusText.textContent = await exchange(reader, writer, 'BB1 TEST', 'TEST');
      return;
    }
    statusText.textContent = 'Bitte innerhalb von 30 Sekunden auf dem Display bestätigen …';
    await exchange(reader, writer, 'BB1 ' + json, 'SAVED');
    form.reset();
    updateSource();
    statusText.className = 'ok';
    statusText.textContent = 'Gespeichert. Warte auf den Neustart und klicke dann auf „Verbindung prüfen“.';
  } catch (error) {
    statusText.textContent = error.name === 'NotFoundError' ? 'Auswahl abgebrochen.'
      : error.name === 'Error' ? error.message : 'USB nicht verfügbar. Installer schließen und erneut versuchen.';
  } finally {
    reader?.releaseLock();
    writer?.releaseLock();
    if (port) await port.close().catch(() => {});
    test.disabled = button.disabled = false;
  }
}
form.onsubmit = connect;
test.onclick = connect;
