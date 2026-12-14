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

// Sincronizzazione data (DD-MM-YY) e ora dal telefono
bool dataOraSincronizzata = false;
String dataCorrente = "Giorno_1";
unsigned long secondiGiornoBase = 0;
unsigned long millisAlSync = 0;

// Elenco dei MAC già salvati
std::set<String> macVisti;

const char* INTESTAZIONE_CSV = "Giorno,Ora,Latitudine,Longitudine,Numero,Secondi,Ciclo,MAC,Nome,RSSI,Distanza_Stimata,Tipo_Dispositivo\n";

String getOraCorrente() {
  if (!dataOraSincronizzata) return "N/D";
  unsigned long trascorsi = (millis() - millisAlSync) / 1000;
  unsigned long totaleSecondi = (secondiGiornoBase + trascorsi) % 86400;
  int ore = totaleSecondi / 3600;
  int minuti = (totaleSecondi % 3600) / 60;
  int secondi = totaleSecondi % 60;

  char buf[10];
  sprintf(buf, "%02d:%02d:%02d", ore, minuti, secondi);
  return String(buf);
}

String stimaDistanza(int rssi) {
  if (rssi >= -50) return "Molto vicino (<1m)";
  if (rssi >= -65) return "Vicino (1-3m)";
  if (rssi >= -80) return "Medio (3-8m)";
  return "Lontano (>8m)";
}

String identificaDispositivo(BLEAdvertisedDevice& device, String mac, String nome) {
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

  String nomeLower = nome;
  nomeLower.toLowerCase();
  if (nomeLower.indexOf("iphone") != -1 || nomeLower.indexOf("ipad") != -1 ||
      nomeLower.indexOf("macbook") != -1 || nomeLower.indexOf("airpods") != -1) {
    return "Apple (da Nome)";
  }
  if (nomeLower.indexOf("galaxy") != -1 || nomeLower.indexOf("samsung") != -1) {
    return "Samsung (da Nome)";
  }
  if (nomeLower.indexOf("pixel") != -1 || nomeLower.indexOf("redmi") != -1 ||
      nomeLower.indexOf("huawei") != -1 || nomeLower.indexOf("oneplus") != -1) {
    return "Android (da Nome)";
  }

  if (mac.length() >= 2) {
    char secondoCarattere = tolower(mac.charAt(1));
    if (secondoCarattere == '2' || secondoCarattere == '6' ||
        secondoCarattere == 'a' || secondoCarattere == 'e') {
      return "Smartphone/PC (MAC casuale)";
    }
  }

  return "Dispositivo fisso/Accessorio";
}

void caricaMacEsistenti() {
  macVisti.clear();
  if (!LittleFS.exists("/dati.csv")) return;

  File file = LittleFS.open("/dati.csv", FILE_READ);
  if (!file) return;

  if (file.available()) file.readStringUntil('\n');

  while (file.available()) {
    String riga = file.readStringUntil('\n');
    int pos = -1;
    for (int k = 0; k < 7; k++) {
      pos = riga.indexOf(',', pos + 1);
      if (pos == -1) break;
    }
    int fineMac = (pos != -1) ? riga.indexOf(',', pos + 1) : -1;
    if (pos != -1 && fineMac != -1) {
      String mac = riga.substring(pos + 1, fineMac);
      mac.trim();
      if (mac.length() > 0) macVisti.insert(mac);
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

void handleTime() {
  if (server.hasArg("d") && server.hasArg("h") && server.hasArg("m") && server.hasArg("s")) {
    dataCorrente = server.arg("d");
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

void handleRoot() {
  String html = "<!DOCTYPE html><html><head><meta charset='UTF-8'><meta name='viewport' content='width=device-width, initial-scale=1'>";
  html += "<style>body{font-family:-apple-system,sans-serif;padding:18px;max-width:520px;margin:auto;line-height:1.4;color:#111;}";
  html += ".card{background:#f4f4f6;padding:15px;border-radius:10px;margin-bottom:14px;}";
  html += "h3{margin:0 0 8px 0;font-size:17px;}";
  html += "button{width:100%;padding:14px;font-size:15px;margin-top:8px;border:none;border-radius:8px;cursor:pointer;font-weight:600;}";
  html += ".dl{background:#007bff;color:white;}.merge{background:#28a745;color:white;}.del{background:#dc3545;color:white;}";
  html += "input[type=file]{width:100%;margin-top:6px;font-size:14px;}";
  html += "#statoMerge{margin-top:8px;font-size:13px;font-weight:600;color:#222;}</style></head><body>";

  html += "<h2>Scanner ESP32</h2>";

  // Sezione 1: Stato e Avvio Raccolta
  html += "<div class='card'>";
  html += "<h3>1. Raccolta Dati</h3>";
  html += "<div>Data e Ora: <b id='oraEsp'>" + dataCorrente + " " + getOraCorrente() + "</b></div>";

  if (LittleFS.exists("/dati.csv")) {
    File f = LittleFS.open("/dati.csv", FILE_READ);
    html += "<div style='margin-top:4px;'>Dispositivi unici: <b>" + String(macVisti.size()) + "</b> (" + String(f.size()) + " byte)</div>";
    f.close();
  }
  html += "<a href='/clear' onclick=\"return confirm('Azzerare i dati e iniziare una nuova raccolta?')\"><button class='del'>Azzera e inizia nuova raccolta</button></a>";
  html += "<a href='/download'><button class='dl'>Scarica solo dati.csv (senza GPS)</button></a>";
  html += "</div>";

  // Sezione 2: Unione diretta con GPX dal telefono
  html += "<div class='card'>";
  html += "<h3>2. Unisci con GPX e Scarica</h3>";
  html += "<div style='font-size:13px;color:#444;'>A fine giro seleziona il file .gpx salvato da Open GPX Tracker per inserire automaticamente Latitudine e Longitudine:</div>";
  html += "<input type='file' id='gpxFile' accept='.gpx'>";
  html += "<button class='merge' onclick='unisciGpx()'>Unisci GPX e scarica dati_completi.csv</button>";
  html += "<div id='statoMerge'></div>";
  html += "</div>";

  // JavaScript: sincronizza DD-MM-YY e unisce CSV dell'ESP32 + GPX del telefono direttamente nel browser
  html += "<script>";
  html += "window.addEventListener('load', function(){";
  html += "  let d = new Date();";
  html += "  let gg = String(d.getDate()).padStart(2,'0');";
  html += "  let mm = String(d.getMonth()+1).padStart(2,'0');";
  html += "  let aa = String(d.getFullYear()).slice(-2);";
  html += "  let giorno = gg + '-' + mm + '-' + aa;";
  html += "  let h = d.getHours(), m = d.getMinutes(), s = d.getSeconds();";
  html += "  fetch('/time?d=' + giorno + '&h=' + h + '&m=' + m + '&s=' + s).then(() => {";
  html += "    document.getElementById('oraEsp').innerText = giorno + ' ' + String(h).padStart(2,'0') + ':' + String(m).padStart(2,'0') + ':' + String(s).padStart(2,'0') + ' (OK)';";
  html += "  }).catch(e => {});";
  html += "});";

  html += "function unisciGpx(){";
  html += "  const fileInput = document.getElementById('gpxFile').files[0];";
  html += "  const stato = document.getElementById('statoMerge');";
  html += "  if(!fileInput){ stato.innerText = 'Seleziona prima un file .gpx'; return; }";
  html += "  stato.innerText = 'Elaborazione in corso...';";
  html += "  Promise.all([fetch('/download').then(r => r.text()), fileInput.text()]).then(([csvText, gpxText]) => {";
  html += "    const xml = new DOMParser().parseFromString(gpxText, 'text/xml');";
  html += "    const trkpts = xml.getElementsByTagName('trkpt');";
  html += "    const punti = [];";
  html += "    for(let pt of trkpts){";
  html += "      const lat = parseFloat(pt.getAttribute('lat')).toFixed(6);";
  html += "      const lon = parseFloat(pt.getAttribute('lon')).toFixed(6);";
  html += "      const t = pt.getElementsByTagName('time')[0];";
  html += "      if(t){ const dt = new Date(t.textContent.trim()); punti.push({sec: dt.getHours()*3600 + dt.getMinutes()*60 + dt.getSeconds(), lat, lon}); }";
  html += "    }";
  html += "    if(punti.length === 0){ stato.innerText = 'Il file GPX non contiene coordinate.'; return; }";
  html += "    const righe = csvText.trim().split(/\\r?\\n/);";
  html += "    const out = [righe[0]]; let abbinati = 0;";
  html += "    for(let i = 1; i < righe.length; i++){";
  html += "      if(!righe[i].trim()) continue;";
  html += "      const cols = righe[i].split(',');";
  html += "      if(cols[1] && cols[1].includes(':')){";
  html += "        const [h, m, s] = cols[1].split(':').map(Number);";
  html += "        const secCsv = h*3600 + m*60 + s;";
  html += "        let best = null, minDiff = Infinity;";
  html += "        for(let p of punti){ const diff = Math.abs(p.sec - secCsv); if(diff < minDiff){ minDiff = diff; best = p; } }";
  html += "        if(best && minDiff <= 60){ cols[2] = best.lat; cols[3] = best.lon; abbinati++; }";
  html += "      }";
  html += "      out.push(cols.join(','));";
  html += "    }";
  html += "    const blob = new Blob([out.join('\\n')], {type: 'text/csv;charset=utf-8;'});";
  html += "    const a = document.createElement('a'); a.href = URL.createObjectURL(blob); a.download = 'dati_completi.csv'; a.click();";
  html += "    stato.innerText = 'Completato! Abbinati ' + abbinati + ' su ' + (righe.length - 1) + ' dispositivi.';";
  html += "  }).catch(err => { stato.innerText = 'Errore: ' + err; });";
  html += "}";
  html += "</script></body></html>";

  server.send(200, "text/html", html);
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
  String ora = getOraCorrente();

  digitalWrite(ledPin, HIGH);
  BLEScanResults* foundDevices = pBLEScan->start(scanTime, false);
  int count = foundDevices->getCount();

  for (int i = 0; i < count; i++) {
    BLEAdvertisedDevice device = foundDevices->getDevice(i);
    String mac = device.getAddress().toString().c_str();

    if (macVisti.find(mac) == macVisti.end()) {
      macVisti.insert(mac);
      int numeroProgressivo = macVisti.size();

      int rssi = device.getRSSI();
      String nome = device.haveName() ? device.getName().c_str() : "Sconosciuto";
      nome.replace(",", " ");
      nome.replace("\n", " ");

      String distanza = stimaDistanza(rssi);
      String tipo = identificaDispositivo(device, mac, nome);

      String riga = dataCorrente + "," +
                    ora + "," +
                    "N/D,N/D," +
                    String(numeroProgressivo) + "," +
                    String(secondi) + "," +
                    String(cicloScansione) + "," +
                    mac + "," +
                    nome + "," +
                    String(rssi) + "," +
                    distanza + "," +
                    tipo + "\n";
      appendFile("/dati.csv", riga.c_str());
    }
  }

  pBLEScan->clearResults();
  digitalWrite(ledPin, LOW);

  unsigned long pausa = millis();
  while (millis() - pausa < 2000) {
    server.handleClient();
    delay(10);
  }
}