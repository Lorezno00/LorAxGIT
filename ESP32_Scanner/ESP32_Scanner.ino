#include <Arduino.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <BLEDevice.h>
#include <BLEScan.h>
#include <BLEAdvertisedDevice.h>
#include <WiFi.h>
#include <WebServer.h>

// Credenziali Wi-Fi dell'ESP32
const char* ssid = "ESP32_DataLogger";
const char* password = "password123";

// LED blu integrato sulla scheda ELEGOO ESP32
const int ledPin = 2;

WebServer server(80);
Preferences prefs;
BLEScan* pBLEScan;

const int scanTime = 5;
unsigned long cicloScansione = 0;

// Limite raggio (~20m in campo aperto) e durata sessione (10 minuti)
const int MIN_RSSI = -85;
const unsigned long DURATA_SESSIONE_MS = 10UL * 60UL * 1000UL;
bool raccoltaAttiva = true;
unsigned long inizioRaccoltaMs = 0;

// Sincronizzazione data (DD-MM-YY) e ora
bool dataOraSincronizzata = false;
char dataCorrente[16] = "N/D";
unsigned long secondiGiornoBase = 0;
unsigned long millisAlSync = 0;
uint32_t totaleRigheSalvate = 0;

// Intestazione CSV grezza su LittleFS (senza Lat/Lon N/D per risparmiare spazio)
const char* INTESTAZIONE_CSV = "Giorno,Ora,Numero,Secondi,Ciclo,MAC,Nome,RSSI,Distanza_Stimata,Tipo_Dispositivo\n";

void salvaOraInPrefs() {
  prefs.putString("data", dataCorrente);
  prefs.putULong("secBase", secondiGiornoBase);
  prefs.putBool("synced", true);
}

void caricaOraDaPrefs() {
  if (prefs.getBool("synced", false)) {
    String d = prefs.getString("data", "N/D");
    strncpy(dataCorrente, d.c_str(), sizeof(dataCorrente) - 1);
    dataCorrente[sizeof(dataCorrente) - 1] = '\0';
    secondiGiornoBase = prefs.getULong("secBase", 0);
    millisAlSync = millis();
    dataOraSincronizzata = true;
  }
}

void getOraCorrente(char* buf, size_t len) {
  if (!dataOraSincronizzata) {
    snprintf(buf, len, "N/D");
    return;
  }
  unsigned long trascorsi = (millis() - millisAlSync) / 1000;
  unsigned long totaleSecondi = (secondiGiornoBase + trascorsi) % 86400;
  int ore = totaleSecondi / 3600;
  int minuti = (totaleSecondi % 3600) / 60;
  int secondi = totaleSecondi % 60;
  snprintf(buf, len, "%02d:%02d:%02d", ore, minuti, secondi);
}

const char* stimaDistanza(int rssi) {
  if (rssi >= -50) return "Molto vicino (<1m)";
  if (rssi >= -65) return "Vicino (1-3m)";
  if (rssi >= -80) return "Medio (3-8m)";
  return "Lontano (>8m)";
}

const char* identificaDispositivo(BLEAdvertisedDevice& device, const char* macStr, const char* nome) {
  if (device.haveManufacturerData()) {
    auto mData = device.getManufacturerData();
    size_t len = mData.length();
    const uint8_t* raw = (const uint8_t*)mData.c_str();
    if (len >= 2) {
      uint16_t companyId = raw[0] | (raw[1] << 8);
      if (companyId == 0x004C) return "Apple (iPhone/Mac/Watch)";
      if (companyId == 0x0075) return "Samsung (Android)";
      if (companyId == 0x00E0) return "Google / Android";
      if (companyId == 0x0006) return "Microsoft / Windows";
      if (companyId == 0x038F) return "Xiaomi (Android)";
      if (companyId == 0x0157) return "Huawei / Honor";
      if (companyId == 0x0087) return "Garmin (Smartwatch)";
      if (companyId == 0x00D2) return "Bose / Audio";
    }
  }

  if (strcasestr(nome, "iphone") || strcasestr(nome, "ipad") ||
      strcasestr(nome, "macbook") || strcasestr(nome, "airpods")) {
    return "Apple (da Nome)";
  }
  if (strcasestr(nome, "galaxy") || strcasestr(nome, "samsung")) {
    return "Samsung (da Nome)";
  }
  if (strcasestr(nome, "pixel") || strcasestr(nome, "redmi") ||
      strcasestr(nome, "huawei") || strcasestr(nome, "oneplus")) {
    return "Android (da Nome)";
  }

  if (strlen(macStr) >= 2) {
    char secondo = tolower(macStr[1]);
    if (secondo == '2' || secondo == '6' || secondo == 'a' || secondo == 'e') {
      return "Smartphone/PC (MAC casuale)";
    }
  }

  return "Dispositivo fisso/Accessorio";
}

void contaRigheEsistenti() {
  totaleRigheSalvate = 0;
  if (!LittleFS.exists("/dati.csv")) return;
  File file = LittleFS.open("/dati.csv", FILE_READ);
  if (!file) return;
  if (file.available()) file.readStringUntil('\n');
  while (file.available()) {
    if (file.readStringUntil('\n').length() > 5) {
      totaleRigheSalvate++;
    }
  }
  file.close();
}

void appendFile(const char* path, const char* message) {
  File file = LittleFS.open(path, FILE_APPEND);
  if (!file) return;
  file.print(message);
  file.close();
}

void handleStatus() {
  char ora[10];
  getOraCorrente(ora, sizeof(ora));
  size_t fileSize = 0;
  if (LittleFS.exists("/dati.csv")) {
    File f = LittleFS.open("/dati.csv", FILE_READ);
    fileSize = f.size();
    f.close();
  }
  unsigned long rimastiSec = 0;
  if (raccoltaAttiva && (millis() - inizioRaccoltaMs < DURATA_SESSIONE_MS)) {
    rimastiSec = (DURATA_SESSIONE_MS - (millis() - inizioRaccoltaMs)) / 1000UL;
  }
  char json[220];
  snprintf(json, sizeof(json),
    "{\"data\":\"%s\",\"ora\":\"%s\",\"synced\":%s,\"attiva\":%s,\"rimasti\":%lu,\"righe\":%lu,\"byte\":%lu,\"heap\":%lu}",
    dataCorrente,
    ora,
    dataOraSincronizzata ? "true" : "false",
    raccoltaAttiva ? "true" : "false",
    (unsigned long)rimastiSec,
    (unsigned long)totaleRigheSalvate,
    (unsigned long)fileSize,
    (unsigned long)ESP.getFreeHeap());
  server.send(200, "application/json", json);
}

void handleTime() {
  if (server.hasArg("d") && server.hasArg("h") && server.hasArg("m") && server.hasArg("s")) {
    strncpy(dataCorrente, server.arg("d").c_str(), sizeof(dataCorrente) - 1);
    dataCorrente[sizeof(dataCorrente) - 1] = '\0';
    int h = server.arg("h").toInt();
    int m = server.arg("m").toInt();
    int s = server.arg("s").toInt();
    secondiGiornoBase = (unsigned long)h * 3600UL + (unsigned long)m * 60UL + (unsigned long)s;
    millisAlSync = millis();
    dataOraSincronizzata = true;
    salvaOraInPrefs();
    server.send(200, "text/plain", "OK");
  } else {
    server.send(400, "text/plain", "Parametri mancanti");
  }
}

const char HTML_PAGE[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html><head><meta charset='UTF-8'><meta name='viewport' content='width=device-width, initial-scale=1'>
<style>body{font-family:-apple-system,sans-serif;padding:18px;max-width:520px;margin:auto;line-height:1.4;color:#111;}
.card{background:#f4f4f6;padding:15px;border-radius:10px;margin-bottom:14px;}
h3{margin:0 0 8px 0;font-size:17px;}
button{width:100%;padding:14px;font-size:15px;margin-top:8px;border:none;border-radius:8px;cursor:pointer;font-weight:600;}
.dl{background:#007bff;color:white;}.merge{background:#28a745;color:white;}.del{background:#dc3545;color:white;}
input[type=file]{width:100%;margin-top:6px;font-size:14px;}
.info{margin-top:8px;font-size:13px;font-weight:600;color:#222;}</style></head><body>
<h2>Scanner ESP32</h2>
<div class='card'>
<h3>1. Raccolta Dati (max 10 min | RSSI &ge; -85 dBm)</h3>
<div>Data e Ora: <b id='oraEsp'>Caricamento...</b></div>
<div style='margin-top:4px;'>Stato: <b id='statoRaccolta'>-</b> | Tempo rimasto: <b id='tempoRimasto'>-</b></div>
<div style='margin-top:4px;'>Righe grezze salvate: <b id='numRighe'>-</b> (<span id='dimFile'>-</span> byte)</div>
<div style='margin-top:4px;font-size:12px;color:#555;'>RAM libera: <span id='ramLibera'>-</span> byte</div>
<a href='/clear' onclick="return confirm('Azzerare i dati e iniziare una nuova raccolta da 10 minuti?')"><button class='del'>Azzera e inizia nuova raccolta</button></a>
<button class='dl' onclick='scaricaPulito()'>Scarica CSV deduplicato + RECAP</button>
<div id='statoDl' class='info'></div>
</div>
<div class='card'>
<h3>2. Unisci con GPX e Scarica</h3>
<div style='font-size:13px;color:#444;'>Seleziona il file .gpx per inserire Latitudine e Longitudine (con controllo data+ora) e il RECAP finale:</div>
<input type='file' id='gpxFile' accept='.gpx'>
<button class='merge' onclick='unisciGpx()'>Unisci GPX e scarica dati_completi.csv</button>
<div id='statoMerge' class='info'></div>
</div>
<script>
window.addEventListener('load', function(){
  let d = new Date();
  let gg = String(d.getDate()).padStart(2,'0');
  let mm = String(d.getMonth()+1).padStart(2,'0');
  let aa = String(d.getFullYear()).slice(-2);
  let giorno = gg + '-' + mm + '-' + aa;
  fetch('/time?d=' + giorno + '&h=' + d.getHours() + '&m=' + d.getMinutes() + '&s=' + d.getSeconds())
    .then(() => aggiornaStato()).catch(() => aggiornaStato());
  setInterval(aggiornaStato, 5000);
});

function aggiornaStato(){
  fetch('/status').then(r => r.json()).then(st => {
    document.getElementById('oraEsp').innerText = st.data + ' ' + st.ora + (st.synced ? ' (OK)' : ' (In attesa)');
    document.getElementById('statoRaccolta').innerText = st.attiva ? 'ATTIVA' : 'TERMINATA (10m)';
    let min = String(Math.floor(st.rimasti / 60)).padStart(2,'0');
    let sec = String(st.rimasti % 60).padStart(2,'0');
    document.getElementById('tempoRimasto').innerText = min + ':' + sec;
    document.getElementById('numRighe').innerText = st.righe;
    document.getElementById('dimFile').innerText = st.byte;
    document.getElementById('ramLibera').innerText = st.heap;
  }).catch(() => {});
}

function parseCsvTimestamp(giorno, ora){
  if(!giorno || !ora || !giorno.includes('-') || !ora.includes(':')) return NaN;
  const [gg, mm, aa] = giorno.split('-').map(Number);
  const [h, m, s] = ora.split(':').map(Number);
  return new Date(2000 + aa, mm - 1, gg, h, m, s).getTime();
}

function elaboraEDeduplica(csvText, aggiungiGps, puntiGpx){
  const righe = csvText.trim().split(/\r?\n/);
  const seen = new Set();
  const dati = [];
  const distCount = {};
  const tipoCount = {};
  let abbinati = 0;

  for(let i = 1; i < righe.length; i++){
    if(!righe[i].trim()) continue;
    const cols = righe[i].split(',');
    if(cols.length < 10) continue;
    const mac = cols[5].trim();
    if(seen.has(mac)) continue;
    seen.add(mac);

    let lat = 'N/D', lon = 'N/D';
    if(aggiungiGps && puntiGpx && puntiGpx.length > 0){
      const tsCsv = parseCsvTimestamp(cols[0].trim(), cols[1].trim());
      if(!isNaN(tsCsv)){
        let best = null, minDiff = Infinity;
        for(const p of puntiGpx){
          const diff = Math.abs(p.ts - tsCsv);
          if(diff < minDiff){ minDiff = diff; best = p; }
        }
        if(best && minDiff <= 60000){ lat = best.lat; lon = best.lon; abbinati++; }
      }
    }

    const dist = cols[8].trim();
    const tipo = cols[9].trim();
    distCount[dist] = (distCount[dist] || 0) + 1;
    tipoCount[tipo] = (tipoCount[tipo] || 0) + 1;

    if(aggiungiGps){
      dati.push([cols[0], cols[1], lat, lon, dati.length + 1, cols[3], cols[4], cols[5], cols[6], cols[7], cols[8], cols[9]].join(','));
    } else {
      cols[2] = dati.length + 1;
      dati.push(cols.join(','));
    }
  }

  const tot = dati.length || 1;
  const distRecap = Object.entries(distCount).map(([k, v]) => `${Math.round(v * 100 / tot)}% ${k}`).join(' | ');
  const tipoRecap = Object.entries(tipoCount).map(([k, v]) => `${Math.round(v * 100 / tot)}% ${k}`).join(' | ');

  const header = aggiungiGps
    ? 'Giorno,Ora,Latitudine,Longitudine,Numero,Secondi,Ciclo,MAC,Nome,RSSI,Distanza_Stimata,Tipo_Dispositivo'
    : 'Giorno,Ora,Numero,Secondi,Ciclo,MAC,Nome,RSSI,Distanza_Stimata,Tipo_Dispositivo';

  const recapRow = aggiungiGps
    ? `RECAP,TOTALE=${dati.length},,,,,,,"",-,${distRecap},${tipoRecap}`
    : `RECAP,TOTALE=${dati.length},,,,,"",-,${distRecap},${tipoRecap}`;

  return { csv: [header, ...dati, recapRow].join('\n'), unici: dati.length, grezze: Math.max(0, righe.length - 1), abbinati };
}

function scaricaFile(testo, nomeFile){
  const blob = new Blob([testo], {type: 'text/csv;charset=utf-8;'});
  const a = document.createElement('a');
  a.href = URL.createObjectURL(blob);
  a.download = nomeFile;
  a.click();
}

function scaricaPulito(){
  const stato = document.getElementById('statoDl');
  stato.innerText = 'Elaborazione e deduplicazione in corso...';
  fetch('/download').then(r => r.text()).then(csvText => {
    const res = elaboraEDeduplica(csvText, false, null);
    scaricaFile(res.csv, 'dati_puliti.csv');
    stato.innerText = `Scaricato! ${res.unici} unici su ${res.grezze} righe grezze.`;
  }).catch(err => { stato.innerText = 'Errore: ' + err; });
}

function unisciGpx(){
  const fileInput = document.getElementById('gpxFile').files[0];
  const stato = document.getElementById('statoMerge');
  if(!fileInput){ stato.innerText = 'Seleziona prima un file .gpx'; return; }
  stato.innerText = 'Elaborazione in corso...';
  Promise.all([fetch('/download').then(r => r.text()), fileInput.text()]).then(([csvText, gpxText]) => {
    const xml = new DOMParser().parseFromString(gpxText, 'text/xml');
    const trkpts = xml.getElementsByTagName('trkpt');
    const punti = [];
    for(const pt of trkpts){
      const lat = parseFloat(pt.getAttribute('lat')).toFixed(6);
      const lon = parseFloat(pt.getAttribute('lon')).toFixed(6);
      const t = pt.getElementsByTagName('time')[0];
      if(t){
        const ts = Date.parse(t.textContent.trim());
        if(!isNaN(ts)) punti.push({ts, lat, lon});
      }
    }
    if(punti.length === 0){ stato.innerText = 'Il file GPX non contiene coordinate valide.'; return; }
    const res = elaboraEDeduplica(csvText, true, punti);
    scaricaFile(res.csv, 'dati_completi.csv');
    stato.innerText = `Completato! ${res.unici} unici (${res.abbinati} con GPS).`;
  }).catch(err => { stato.innerText = 'Errore: ' + err; });
}
</script></body></html>
)rawliteral";

void handleRoot() {
  server.send_P(200, "text/html", HTML_PAGE);
}

void handleDownload() {
  if (LittleFS.exists("/dati.csv")) {
    File file = LittleFS.open("/dati.csv", FILE_READ);
    server.sendHeader("Content-Disposition", "attachment; filename=dati.csv");
    server.streamFile(file, "text/csv");
    file.close();
  } else {
    server.send(404, "text/plain", "File non trovato");
  }
}

void handleClear() {
  LittleFS.remove("/dati.csv");
  totaleRigheSalvate = 0;
  cicloScansione = 0;
  appendFile("/dati.csv", INTESTAZIONE_CSV);
  inizioRaccoltaMs = millis();
  raccoltaAttiva = true;
  server.sendHeader("Location", "/");
  server.send(303);
}

void setup() {
  Serial.begin(115200);
  pinMode(ledPin, OUTPUT);

  prefs.begin("scanner", false);
  caricaOraDaPrefs();

  if (!LittleFS.begin(true)) {
    while (true) {
      digitalWrite(ledPin, HIGH); delay(100);
      digitalWrite(ledPin, LOW); delay(100);
    }
  }

  if (!LittleFS.exists("/dati.csv")) {
    appendFile("/dati.csv", INTESTAZIONE_CSV);
  } else {
    contaRigheEsistenti();
  }

  WiFi.softAP(ssid, password);

  server.on("/", handleRoot);
  server.on("/status", handleStatus);
  server.on("/time", handleTime);
  server.on("/download", handleDownload);
  server.on("/clear", handleClear);
  server.begin();

  BLEDevice::init("");
  pBLEScan = BLEDevice::getScan();
  pBLEScan->setActiveScan(true);
  pBLEScan->setInterval(100);
  pBLEScan->setWindow(99);

  inizioRaccoltaMs = millis();
  raccoltaAttiva = true;
}

void loop() {
  server.handleClient();

  if (raccoltaAttiva && (millis() - inizioRaccoltaMs >= DURATA_SESSIONE_MS)) {
    raccoltaAttiva = false;
    digitalWrite(ledPin, LOW);
  }

  if (!raccoltaAttiva) {
    delay(20);
    return;
  }

  // Non scrive righe finche' data e ora non sono valide
  if (!dataOraSincronizzata) {
    delay(100);
    return;
  }

  cicloScansione++;
  unsigned long secondi = millis() / 1000;
  char ora[10];
  getOraCorrente(ora, sizeof(ora));

  digitalWrite(ledPin, HIGH);
  BLEScanResults* foundDevices = pBLEScan->start(scanTime, false);
  int count = foundDevices->getCount();

  File file;
  bool fileAperto = false;

  for (int i = 0; i < count; i++) {
    BLEAdvertisedDevice device = foundDevices->getDevice(i);
    int rssi = device.getRSSI();

    // Filtro raggio massimo ~20m
    if (rssi < MIN_RSSI) continue;

    if (!fileAperto) {
      file = LittleFS.open("/dati.csv", FILE_APPEND);
      fileAperto = (bool)file;
    }

    if (fileAperto) {
      totaleRigheSalvate++;

      char macStr[18];
      strncpy(macStr, device.getAddress().toString().c_str(), sizeof(macStr) - 1);
      macStr[sizeof(macStr) - 1] = '\0';

      char nome[48];
      if (device.haveName()) {
        strncpy(nome, device.getName().c_str(), sizeof(nome) - 1);
        nome[sizeof(nome) - 1] = '\0';
        for (char* p = nome; *p; p++) {
          if (*p == ',' || *p == '\n' || *p == '\r') *p = ' ';
        }
      } else {
        strcpy(nome, "Sconosciuto");
      }

      const char* distanza = stimaDistanza(rssi);
      const char* tipo = identificaDispositivo(device, macStr, nome);

      char riga[256];
      snprintf(riga, sizeof(riga), "%s,%s,%lu,%lu,%lu,%s,%s,%d,%s,%s\n",
               dataCorrente, ora, (unsigned long)totaleRigheSalvate,
               secondi, cicloScansione, macStr, nome, rssi, distanza, tipo);
      file.print(riga);
    }
  }

  if (fileAperto) {
    file.close();
  }

  pBLEScan->clearResults();
  digitalWrite(ledPin, LOW);

  unsigned long pausa = millis();
  while (millis() - pausa < 2000) {
    server.handleClient();
    delay(10);
  }
}
