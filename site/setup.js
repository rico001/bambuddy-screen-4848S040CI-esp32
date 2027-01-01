'use strict';
const form = document.querySelector('#config');
const wifi = document.querySelector('#wifi');
const join = document.querySelector('#join');
const results = document.querySelector('#results');
const openNetwork = document.querySelector('#openNetwork');
const reveal = document.querySelector('#reveal');
const fields = form.elements;
const button = form.querySelector('button');
const test = document.querySelector('#test');
const statusText = document.querySelector('output');
const broker = document.querySelector('#broker');
const encoder = new TextEncoder();

function updateSource() {
  broker.hidden = broker.disabled = !fields.src.checked;
}
fields.src.onchange = updateSource;
updateSource();
const unsupported = navigator.serial ? '' : 'Öffne diese Seite über HTTPS in Chrome oder Edge am Computer.';
const nav = document.querySelectorAll('[data-page]');
function page(index) {
  document.querySelectorAll('.usb section').forEach((el, i) => el.hidden = index !== i);
  nav.forEach(el => {
    if (+el.dataset.page === index) el.setAttribute('aria-current', 'step');
    else el.removeAttribute('aria-current');
  });
  statusText.className = '';
  statusText.textContent = unsupported;
  results.replaceChildren();
  window.scrollTo(0, 0);
}
nav.forEach(el => el.onclick = () => page(+el.dataset.page));
function busy(value) {
  nav.forEach(el => el.disabled = value);
  test.disabled = button.disabled = join.disabled = value || !!unsupported;
  for (const set of document.querySelectorAll('form fieldset')) set.disabled = value;
  if (!value) updateSource();
}
reveal.onchange = () => wifi.elements.password.type = reveal.checked ? 'text' : 'password';
openNetwork.onchange = () => {
  const pw = wifi.elements.password;
  pw.disabled = openNetwork.checked;
  pw.required = !pw.disabled;
  if (pw.disabled) pw.value = '';
};
page(0);
busy(false);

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

// Improv Serial v1. The binary checksum can itself be a newline.
const magic = encoder.encode('IMPROV');
function sum(bytes) {
  return bytes.reduce((n, b) => (n + b) & 255, 0);
}
function wifiFrame(name, password) {
  const ssid = encoder.encode(name);
  const pw = encoder.encode(password);
  if (!ssid.length || ssid.length > 32 || pw.length > 64)
    throw new Error('Maximal 32 Bytes für den WLAN-Namen und 64 für das Passwort. Umlaute zählen mehrfach.');
  if (pw.length && (pw.length < 8 || (pw.length === 64 && !/^[0-9a-f]{64}$/i.test(password))))
    throw new Error('Prüfe den WLAN-Schlüssel. Er benötigt 8 bis 63 Bytes oder 64 Hex-Zeichen.');
  const args = [ssid.length, ...ssid, pw.length, ...pw];
  const bytes = [...magic, 1, 3, args.length+2, 1, args.length, ...args];
  return Uint8Array.from([...bytes, sum(bytes), 10]);
}

async function provision(reader, writer, frame) {
  const timer = setTimeout(() => reader.cancel().catch(() => {}), 65000);
  const buf = [];
  try {
    await writer.write(frame);
    for (;;) {
      const {value, done} = await reader.read();
      if (done) throw new Error('Keine WLAN-Bestätigung. Prüfe den Status am Display.');
      for (const byte of value) {
        buf.push(byte);
        while (buf.length && !magic.every((b,i) => i >= buf.length || b === buf[i])) buf.shift();
        if (buf.length < 9 || buf.length < 10 + buf[8]) continue;
        const packet = buf.splice(0);
        if (packet[6] !== 1 || sum(packet.slice(0,-1)) !== packet.at(-1)) continue;
        const type = packet[7], code = packet[9];
        if (type === 2 && code) throw new Error('WLAN fehlgeschlagen. Prüfe Name und Passwort. Bestätige den Wechsel am Display.');
        if (type === 1 && code === 3) statusText.textContent = 'Das Display verbindet sich mit dem WLAN …';
        if (type === 4 && packet[8] >= 2 && code === 1) return;
      }
    }
  } finally {
    clearTimeout(timer);
    frame.fill(0);
  }
}

async function connect(event) {
  event.preventDefault();
  const testing = event.currentTarget === test;
  const joining = event.currentTarget === wifi;
  if (button.disabled) return;
  statusText.className = '';
  results.replaceChildren();
  let port, reader, writer, frame;
  try {
    if (joining) frame = wifiFrame(wifi.elements.ssid.value, wifi.elements.password.value);
    const json = testing || joining ? null : settings();
    busy(true);
    statusText.textContent = 'Wähle den USB-Anschluss des Displays …';
    port = await navigator.serial.requestPort();
    await port.open({baudRate:115200});
    reader = port.readable.getReader();
    writer = port.writable.getWriter();
    statusText.textContent = 'Display wird erkannt …';
    await exchange(reader, writer, 'BB1?', 'READY');
    if (joining) {
      statusText.textContent = 'WLAN-Wechsel in 30 Sekunden am Display bestätigen.';
      await provision(reader, writer, frame);
      wifi.reset();
      reveal.onchange();
      openNetwork.onchange();
      document.querySelector('#skip').textContent = 'Weiter zu Bambuddy →';
      statusText.className = 'ok';
      statusText.textContent = 'WLAN verbunden.';
    } else if (testing) {
      statusText.textContent = 'Prüfe WLAN, Drucker, MQTT und Kamera …';
      const lines = await exchange(reader, writer, 'BB1 TEST', 'TEST');
      for (const text of lines.split('\n')) {
        const item = document.createElement('li');
        item.textContent = text;
        results.append(item);
      }
      statusText.textContent = statusText.className === 'ok' ? 'Verbindungstest erfolgreich.' : 'Prüfe die Hinweise oben.';
    } else {
      statusText.textContent = 'Jetzt am Display bestätigen …';
      await exchange(reader, writer, 'BB1 ' + json, 'SAVED');
      form.reset();
      page(2);
      statusText.className = 'ok';
      statusText.textContent = 'Gespeichert. Das Display startet neu.';
    }
  } catch (error) {
    statusText.textContent = error.name === 'NotFoundError' ? 'Auswahl abgebrochen.'
      : error.name === 'Error' ? error.message : 'USB nicht verfügbar. Installer schließen und erneut versuchen.';
  } finally {
    frame?.fill(0);
    reader?.releaseLock();
    writer?.releaseLock();
    if (port) await port.close().catch(() => {});
    busy(false);
  }
}
form.onsubmit = wifi.onsubmit = test.onclick = connect;
