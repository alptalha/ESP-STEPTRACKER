#include <Wire.h>
#include <WiFi.h>
#include <WebServer.h>
#include <math.h>

const char* ssid = "ESP32_AP";
const char* password = "12345678";

WebServer server(80);

const int MPU_ADDR = 0x68;
bool stepDetected = false;
int16_t ax_raw, ay_raw, az_raw;
float ax, ay, az;

// Modlar
enum Mode {IDLE, CALIBRATING, RUNNING};
Mode mode = IDLE;

// Adım sayma
float baseline = 0;
float threshold = 0.15;  // düşük eşik
float tolerance = 0.05;  // düşük tolerans
float MIN_Z = 0.75;      // bacakta daha duyarlı
unsigned long lastStepTime = 0;
int stepCount = 0;
const unsigned long STEP_DEBOUNCE = 200;  // daha hassas

// Kalibrasyon
unsigned long calStartTime = 0;
const unsigned long CAL_DURATION = 15000; // 15 saniye
float calSum = 0;
int calSamples = 0;
float calMax = 0;

// Web sayfası
String indexPage = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
<meta charset='utf-8'>
<title>ESP32 Step Counter</title>
</head>
<body>
<h2>Adım Sayıcı Kontrol</h2>
<button onclick="location.href='/calibrate'">Kalibre Et</button>
<h3>Veriler</h3>
<div id="data">Yükleniyor...</div>

<script>
function updateData() {
  fetch('/data')
    .then(response => response.text())
    .then(text => { document.getElementById('data').innerHTML = text; });
}
setInterval(updateData, 200);
updateData();
</script>
</body>
</html>
)rawliteral";

void handleRoot() { server.send(200, "text/html", indexPage); }

void handleCalibrate() {
  if(mode == IDLE) {
    mode = CALIBRATING;
    calStartTime = millis();
    calSum = 0;
    calSamples = 0;
    calMax = 0;
    stepCount = 0;
    stepDetected = false;
  }
  server.sendHeader("Location", "/");
  server.send(303);
}

void handleData() {
  float mag = sqrt(ax*ax + ay*ay + az*az);
  float calories = stepCount * 0.04; // basit tahmini kalori
  String data = "AX: " + String(ax,2) + "<br>" +
                "AY: " + String(ay,2) + "<br>" +
                "AZ: " + String(az,2) + "<br>" +
                "Toplam ivme: " + String(mag,2) + "<br>" +
                "Adım: " + String(stepCount) + "<br>" +
                "Kalori (kcal): " + String(calories,2) + "<br>" +
                "Threshold: " + String(threshold,2) + "<br>" +
                "Baseline: " + String(baseline,2) + "<br>" +
                "Mod: " + (mode==IDLE?"Bekleme":mode==CALIBRATING?"Kalibrasyon":"Çalışıyor");
  server.send(200, "text/html", data);
}

void setup() {
  Serial.begin(115200);
  Wire.begin(14,12);

  WiFi.softAP(ssid, password);
  Serial.println("ESP32 AP Başlatıldı");

  server.on("/", handleRoot);
  server.on("/calibrate", handleCalibrate);
  server.on("/data", handleData);
  server.begin();

  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x6B);
  Wire.write(0);
  Wire.endTransmission(true);
}

void loop() {
  server.handleClient();

  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x3B);
  Wire.endTransmission(false);
  Wire.requestFrom(MPU_ADDR, 6, true);

  ax_raw = Wire.read()<<8 | Wire.read();
  ay_raw = Wire.read()<<8 | Wire.read();
  az_raw = Wire.read()<<8 | Wire.read();

  ax = ax_raw / 16384.0;
  ay = ay_raw / 16384.0;
  az = az_raw / 16384.0;

  float mag = sqrt(ax*ax + ay*ay + az*az);

  if(mode == CALIBRATING){
    calSum += mag;
    if(mag > calMax) calMax = mag;
    calSamples++;

    if(millis() - calStartTime >= CAL_DURATION){
      baseline = calSum / calSamples;
      threshold = (calMax - baseline) * 0.15;
      if(threshold < 0.1) threshold = 0.1;
      mode = RUNNING; // otomatik geçiş
      stepDetected = false;
    }
  } 
  else if(mode == RUNNING){
    if(!stepDetected && mag > (baseline + threshold + tolerance) && az > MIN_Z
       && millis() - lastStepTime > STEP_DEBOUNCE) {
      stepCount++;
      stepDetected = true;
      lastStepTime = millis();
    } 
    else if(stepDetected && (mag < (baseline + tolerance) || az < MIN_Z)){
      stepDetected = false;
    }

    baseline = baseline*0.99 + mag*0.01;
    float candidateThreshold = mag - baseline;
    if(candidateThreshold > threshold) threshold = threshold*0.99 + candidateThreshold*0.01;
  }
}
