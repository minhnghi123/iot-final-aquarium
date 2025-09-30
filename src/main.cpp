#include <Arduino.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <WiFi.h>
#include <ESPAsyncWebServer.h>
#include <ArduinoJson.h>

// ==== CẤU HÌNH =====
#define ONE_WIRE_BUS 4   // DATA của DS18B20 nối vào GPIO4

// WiFi credentials - THAY ĐỔI THEO WIFI CỦA BẠN
const char* ssid = "TDMU";
const char* password = "";

// Khai báo OneWire & DallasTemperature
OneWire oneWire(ONE_WIRE_BUS);
DallasTemperature sensors(&oneWire);

// Web Server
AsyncWebServer server(80);

// Biến lưu dữ liệu hiện tại
float currentTemperature = 0.0;
bool sensorConnected = false;
unsigned long lastReadTime = 0;

void printAddress(DeviceAddress deviceAddress) {
  for (uint8_t i = 0; i < 8; i++) {
    if (deviceAddress[i] < 16) Serial.print("0");
    Serial.print(deviceAddress[i], HEX);
  }
}

void setupWiFi() {
  WiFi.begin(ssid, password);
  Serial.print("Connecting to WiFi");
  
  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 20) {
    delay(500);
    Serial.print(".");
    attempts++;
  }
  
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println();
    Serial.println("WiFi connected!");
    Serial.print("IP address: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println();
    Serial.println("WiFi connection failed!");
  }
}

void setupWebServer() {
  // Enable CORS for all routes
  DefaultHeaders::Instance().addHeader("Access-Control-Allow-Origin", "*");
  DefaultHeaders::Instance().addHeader("Access-Control-Allow-Methods", "GET, POST, PUT, DELETE, OPTIONS");
  DefaultHeaders::Instance().addHeader("Access-Control-Allow-Headers", "Content-Type");

  // API endpoint để lấy dữ liệu nhiệt độ
  server.on("/api/temperature", HTTP_GET, [](AsyncWebServerRequest *request){
    DynamicJsonDocument doc(200);
    
    doc["temperature"] = currentTemperature;
    doc["connected"] = sensorConnected;
    doc["timestamp"] = millis();
    doc["lastRead"] = lastReadTime;
    doc["deviceIP"] = WiFi.localIP().toString();
    
    String response;
    serializeJson(doc, response);
    request->send(200, "application/json", response);
  });

  // API endpoint để lấy thông tin hệ thống
  server.on("/api/status", HTTP_GET, [](AsyncWebServerRequest *request){
    DynamicJsonDocument doc(300);
    
    doc["uptime"] = millis();
    doc["freeHeap"] = ESP.getFreeHeap();
    doc["wifiRSSI"] = WiFi.RSSI();
    doc["sensorCount"] = sensors.getDeviceCount();
    doc["chipModel"] = ESP.getChipModel();
    
    String response;
    serializeJson(doc, response);
    request->send(200, "application/json", response);
  });

  // Simple web interface cho debug
  server.on("/", HTTP_GET, [](AsyncWebServerRequest *request){
    String html = "<!DOCTYPE html><html><head><title>ESP32 Aquarium Monitor</title>";
    html += "<meta charset='utf-8'><meta name='viewport' content='width=device-width, initial-scale=1'>";
    html += "<style>body{font-family:Arial;padding:20px;background:#f0f0f0}";
    html += ".card{background:white;padding:20px;border-radius:10px;margin:10px 0;box-shadow:0 2px 5px rgba(0,0,0,0.1)}";
    html += ".temp{font-size:2em;color:#2196F3;font-weight:bold}</style></head><body>";
    html += "<h1>🐠 ESP32 Aquarium Monitor</h1>";
    html += "<div class='card'><h3>Nhiệt độ hiện tại</h3>";
    html += "<div class='temp'>" + String(currentTemperature, 1) + "°C</div>";
    html += "<p>Trạng thái: " + String(sensorConnected ? "✅ Kết nối" : "❌ Lỗi") + "</p></div>";
    html += "<div class='card'><h3>API Endpoints</h3>";
    html += "<p><a href='/api/temperature'>/api/temperature</a> - Dữ liệu nhiệt độ</p>";
    html += "<p><a href='/api/status'>/api/status</a> - Thông tin hệ thống</p></div>";
    html += "<div class='card'><p>Để kết nối với React app, sử dụng IP: <strong>" + WiFi.localIP().toString() + "</strong></p></div>";
    html += "<script>setInterval(()=>location.reload(),5000)</script></body></html>";
    
    request->send(200, "text/html", html);
  });

  server.begin();
  Serial.println("Web server started!");
}

void readTemperature() {
  sensors.requestTemperatures();
  uint8_t count = sensors.getDeviceCount();
  
  if (count > 0) {
    float tempC = sensors.getTempCByIndex(0); // Lấy sensor đầu tiên
    if (tempC != DEVICE_DISCONNECTED_C) {
      currentTemperature = tempC;
      sensorConnected = true;
      lastReadTime = millis();
      Serial.printf("Temperature: %.2f°C\n", tempC);
    } else {
      sensorConnected = false;
      Serial.println("Sensor disconnected!");
    }
  } else {
    sensorConnected = false;
    Serial.println("No sensors found!");
  }
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\n=== ESP32-S3 Aquarium Monitor with WiFi ===");
  Serial.printf("OneWire bus pin: %d\n", ONE_WIRE_BUS);

  // Khởi động sensor
  sensors.begin();
  uint8_t count = sensors.getDeviceCount();
  Serial.printf("Found %d sensor(s)\n", count);

  // Scan bus để liệt kê các device
  Serial.println(">> Danh sách thiết bị:");
  DeviceAddress addr;
  for (uint8_t i = 0; i < count; i++) {
    if (sensors.getAddress(addr, i)) {
      Serial.printf("\n[Sensor %d]\n", i);
      Serial.print(" - Address: ");
      printAddress(addr);
      Serial.println();

      int res = sensors.getResolution(addr);
      Serial.printf(" - Resolution: %d bit\n", res);

      float tempC = sensors.getTempC(addr);
      if (tempC == DEVICE_DISCONNECTED_C) {
        Serial.println(" - Initial Temp: ERROR (disconnected)");
      } else {
        Serial.printf(" - Initial Temp: %.2f °C\n", tempC);
      }
    } else {
      Serial.printf("Không lấy được địa chỉ cho device index %d\n", i);
    }
  }

  // Kiểm tra chế độ parasite power (nếu sensor chỉ dùng 2 dây thì true)
  if (sensors.isParasitePowerMode()) {
    Serial.println("\n>> NOTE: Sensors are running in Parasite Power Mode");
  } else {
    Serial.println("\n>> Sensors have their own VCC (Normal Power)");
  }

  // Khởi động WiFi và Web Server
  setupWiFi();
  if (WiFi.status() == WL_CONNECTED) {
    setupWebServer();
  }
  
  Serial.println("Setup completed!");
}

void loop() {
  // Đọc nhiệt độ mỗi 2 giây
  static unsigned long lastRead = 0;
  if (millis() - lastRead > 2000) {
    readTemperature();
    lastRead = millis();
  }
  
  // Kiểm tra WiFi connection
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi disconnected, attempting to reconnect...");
    setupWiFi();
  }
  
  delay(100);
}
