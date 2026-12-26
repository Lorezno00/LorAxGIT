#include <Arduino.h>
#include <LittleFS.h>
#include <BLEDevice.h>
#include <BLEScan.h>
#include <BLEAdvertisedDevice.h>
#include <WiFi.h>
#include <WebServer.h>
#include <set>

// Credenziali Wi-Fi dell'ESP32
const char* ssid = "ESP32_DataLogger";
const char* password = "password123";

// LED blu integrato sulla scheda ELEGOO ESP32
const int ledPin = 2;

WebServer server(80);
BLEScan* pBLEScan;
int scanTime = 5;
unsigned long cicloScansione = 0;

// Limite di sicurezza per la RAM
const size_t MAX_MAC_IN_RAM = 3000;

// Sincronizzazione data (DD-MM-YY) e ora dal telefono
bool dataOraSincronizzata = false;
char dataCorrente[16] = "Giorno_1";
unsigned long secondiGiornoBase = 0;
unsigned long millisAlSync = 0;

// Elenco dei MAC visti in RAM (uint64_t invece di String per risparmiare RAM)
std::set<uint64_t> macVisti;
uint32_t totaleDispositiviSalvati = 0;

// Intestazione CSV senza colonna MAC
const char* INTESTAZIONE_CSV = "Giorno,Ora,Latitudine,Longitudine,Numero,Secondi,Ciclo,Nome,RSSI,Distanza_Stimata,Tipo_Dispositivo\n";

// Converte i 6 byte del MAC address in un numero intero uint64_t
uint64_t macToUint64(const uint8_t* mac) {
  uint64_t val = 0;
  for (int i = 0; i < 6; i++) {
    val = (val << 8) | mac[i];
  }
  return val;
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
    String mData = device.getManufacturerData();
    if (mData.length() >= 2) {
      uint16_t companyId = (uint8_t)mData[0] | ((uint8_t)mData[1] << 8);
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

  // Confronto case-insensitive senza allocare nuove String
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

// Al riavvio conta solo le righe esistenti per non far ripartire la numerazione da 1
void caricaMacEsistenti() {
  macVisti.clear();
  totaleDispositiviSalvati = 0;
  if (!LittleFS.exists("/dati.csv")) return;

  File file = LittleFS.open("/dati.csv", FILE_READ);
  if (!file) return;

  if (file.available()) file.readStringUntil('\n'); // Salta intestazione
  while (file.available()) {
    if (file.readStringUntil('\n').length() > 5) {
      totaleDispositiviSalvati++;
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

// Endpoint leggero JSON per aggiornare lo stato nella pagina web
void handleStatus() {
  char ora[10];
  getOraCorrente(ora, sizeof(ora));
  size_t fileSize = 0;
  if (LittleFS.exists("/dati.csv")) {
    File f = LittleFS.open("/dati.csv", FILE_READ);
    fileSize = f.size();
    f.close();
  }
  char json[160];
  snprintf(json, sizeof(json),
    "{\"data\":\"%s\",\"ora\":\"%s\",\"dispositivi\":%lu,\"byte\":%u,\"heap\":%u}",
    dataCorrente, ora, totaleDispositiviSalvati, fileSize, ESP.getFreeHeap());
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
    server.send(200, "text/plain", "OK");
  } else {
    server.send(400, "text/plain", "Parametri mancanti");
  }
}

// Pagina HTML salvata in memoria Flash (PROGMEM) per non occupare RAM
const char HTML_PAGE[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html><head><meta charset='UTF-8'><meta name='viewport' content='width=device-width, initial-scale=1'>
<style>body{font-family:-apple-system,sans-serif;padding:18px;max-width:520px;margin:auto;line-height:1.4;color:#111;}
.card{background:#f4f4f6;padding:15px;border-radius:10px;margin-bottom:14px;}
h3{margin:0 0 8px 0;font-size:17px;}
button{width:100%;padding:14px;font-size:15px;margin-top:8px;border:none;border-radius:8px;cursor:pointer;font-weight:600;}
.dl{background:#007bff;color:white;}.merge{background:#28a745;color:white;}.del{background:#dc3545;color:white;}
input[type=file]{width:100%;margin-top:6px;font-size:14px;}
#statoMerge{margin-top:8px;font-size:13px;font-weight:600;color:#222;}</style></head><body>
<h2>Scanner ESP32</h2>
<div class='card'>
<h3>1. Raccolta Dati</h3>
<div>Data e Ora: <b id='oraEsp'>Caricamento...</b></div>
<div style='margin-top:4px;'>Dispositivi unici: <b id='numDisp'>-</b> (<span id='dimFile'>-</span> byte)</div>
<div style='margin-top:4px;font-size:12px;color:#555;'>RAM libera: <span id='ramLibera'>-</span> byte</div>
<a href='/clear' onclick="return confirm('Azzerare i dati e iniziare una nuova raccolta?')"><button class='del'>Azzera e inizia nuova raccolta</button></a>
<a href='/download'><button class='dl'>Scarica solo dati.csv (senza GPS)</button></a>
</div>
<div class='card'>
<h3>2. Unisci con GPX e Scarica</h3>
<div style='font-size:13px;color:#444;'>A fine giro seleziona il file .gpx salvato da Open GPX Tracker per inserire automaticamente Latitudine e Longitudine:</div>
<input type='file' id='gpxFile' accept='.gpx'>
<button class='merge' onclick='unisciGpx()'>Unisci GPX e scarica dati_completi.csv</button>
<div id='statoMerge'></div>
</div>
<script>
window.addEventListener('load', function(){
  let d = new Date();
  let gg = String(d.getDate()).padStart(2,'0');
  let mm = String(d.getMonth()+1).padStart(2,'0');
  let aa = String(d.getFullYear()).slice(-2);
  let giorno = gg + '-' + mm + '-' + aa;
  let h = d.getHours(), m = d.getMinutes(), s = d.getSeconds();
  fetch('/time?d=' + giorno + '&h=' + h + '&m=' + m + '&s=' + s).then(() => {
    aggiornaStato();
  }).catch(e => {});
});
function aggiornaStato(){
  fetch('/status').then(r => r.json()).then(st => {
    document.getElementById('oraEsp').innerText = st.data + ' ' + st.ora + ' (OK)';
    document.getElementById('numDisp').innerText = st.dispositivi;
    document.getElementById('dimFile').innerText = st.byte;
    document.getElementById('ramLibera').innerText = st.heap;
  });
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
    for(let pt of trkpts){
      const lat = parseFloat(pt.getAttribute('lat')).toFixed(6);
      const lon = parseFloat(pt.getAttribute('lon')).toFixed(6);
      const t = pt.getElementsByTagName('time')[0];
      if(t){ const dt = new Date(t.textContent.trim()); punti.push({sec: dt.getHours()*3600 + dt.getMinutes()*60 + dt.getSeconds(), lat, lon}); }
    }
    if(punti.length === 0){ stato.innerText = 'Il file GPX non contiene coordinate.'; return; }
    const righe = csvText.trim().split(/\r?\n/);
    const out = [righe[0]]; let abbinati = 0;
    for(let i = 1; i < righe.length; i++){
      if(!righe[i].trim()) continue;
      const cols = righe[i].split(',');
      if(cols[1] && cols[1].includes(':')){
        const [h, m, s] = cols[1].split(':').map(Number);
        const secCsv = h*3600 + m*60 + s;
        let best = null, minDiff = Infinity;
        for(let p of punti){ const diff = Math.abs(p.sec - secCsv); if(diff < minDiff){ minDiff = diff; best = p; } }
        if(best && minDiff <= 60){ cols[2] = best.lat; cols[3] = best.lon; abbinati++; }
      }
      out.push(cols.join(','));
    }
    const blob = new Blob([out.join('\n')], {type: 'text/csv;charset=utf-8;'});
    const a = document.createElement('a'); a.href = URL.createObjectURL(blob); a.download = 'dati_completi.csv'; a.click();
    stato.innerText = 'Completato! Abbinati ' + abbinati + ' su ' + (righe.length - 1) + ' dispositivi.';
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
  macVisti.clear();
  totaleDispositiviSalvati = 0;
  appendFile("/dati.csv", INTESTAZIONE_CSV);
  cicloScansione = 0;
  server.sendHeader("Location", "/");
  server.send(303);
}

void setup() {
  Serial.begin(115200);
  pinMode(ledPin, OUTPUT);

  if (!LittleFS.begin(true)) {
    while (true) {
      digitalWrite(ledPin, HIGH); delay(100);
      digitalWrite(ledPin, LOW); delay(100);
    }
  }

  if (!LittleFS.exists("/dati.csv")) {
    appendFile("/dati.csv", INTESTAZIONE_CSV);
  } else {
    caricaMacEsistenti();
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
}

void loop() {
  server.handleClient();
  cicloScansione++;
  unsigned long secondi = millis() / 1000;
  char ora[10];
  getOraCorrente(ora, sizeof(ora));

  digitalWrite(ledPin, HIGH);
  BLEScanResults* foundDevices = pBLEScan->start(scanTime, false);
  int count = foundDevices->getCount();

  // Apertura unica del file per tutto il ciclo di scansione
  File file;
  bool fileAperto = false;

  for (int i = 0; i < count; i++) {
    BLEAdvertisedDevice device = foundDevices->getDevice(i);
    uint64_t macNum = macToUint64((const uint8_t*)device.getAddress().getNative());

    if (macVisti.find(macNum) == macVisti.end()) {
      // Protezione anti-crash: se si raggiunge il limite o la RAM scende troppo, svuota solo la cache
      if (macVisti.size() >= MAX_MAC_IN_RAM || ESP.getFreeHeap() < 25000) {
        macVisti.clear();
      }

      macVisti.insert(macNum);
      totaleDispositiviSalvati++;

      if (!fileAperto) {
        file = LittleFS.open("/dati.csv", FILE_APPEND);
        fileAperto = (bool)file;
      }

      if (fileAperto) {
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

        int rssi = device.getRSSI();
        const char* distanza = stimaDistanza(rssi);
        const char* tipo = identificaDispositivo(device, macStr, nome);

        // Buffer statico con snprintf senza la colonna MAC
        char riga[256];
        snprintf(riga, sizeof(riga), "%s,%s,N/D,N/D,%lu,%lu,%lu,%s,%d,%s,%s\n",
                 dataCorrente, ora, totaleDispositiviSalvati, secondi, cicloScansione,
                 nome, rssi, distanza, tipo);
        file.print(riga);
      }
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