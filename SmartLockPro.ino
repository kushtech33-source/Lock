/*
  ===================================================================
  CCTV Auto Dialer Smart Lock Pro - ESP32 Firmware
  ===================================================================
  Features:
   - 10 Phone Auto Call (sequential dialing on tamper alert)
   - SMS Alert via SIM900A (2G GSM)
   - Telegram Message Alert
   - WhatsApp Message Alert (via CallMeBot free API)
   - Local HTTP API for Android App control (Lock/Unlock/Arm/Disarm)
   - Door Tamper Alert via Reed Switch
   - WiFi (primary) + GSM (backup) alert paths

  Board: ESP32 DevKit (WROOM-32). No external libraries needed -
  only the built-in ESP32 Arduino core libraries are used.

  IMPORTANT HARDWARE NOTE:
  SIM900A needs its OWN 5V/2A (or higher) power supply. Do NOT power
  it from the ESP32 board's 5V pin - it cannot supply enough current
  during calls/SMS and the module will reset/brownout.
  Connect ESP32 GND, SIM900A GND, and the external supply GND together
  (common ground is mandatory).
  ===================================================================
*/

#include <WiFi.h>
#include <WebServer.h>
#include <WiFiClientSecure.h>
#include <Preferences.h>

// ---------------- USER CONFIG - EDIT THESE ----------------
const char* WIFI_SSID     = "YOUR_WIFI_SSID";
const char* WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";

const char* TELEGRAM_BOT_TOKEN = "YOUR_TELEGRAM_BOT_TOKEN";
const char* TELEGRAM_CHAT_ID   = "YOUR_TELEGRAM_CHAT_ID";

// CallMeBot free WhatsApp API (see README for setup steps)
const char* CALLMEBOT_PHONE  = "91XXXXXXXXXX"; // with country code, no +
const char* CALLMEBOT_APIKEY = "YOUR_CALLMEBOT_APIKEY";

// Default phone numbers for SMS + auto-call (can be edited later from the app)
String defaultNumbers = "+91XXXXXXXXXX,+91XXXXXXXXXX";
// ------------------------------------------------------------------

// ---------------- PIN CONFIG ----------------
#define REED_SWITCH_PIN 27   // One leg to this pin, other leg to GND
#define RELAY_LOCK_PIN  26   // Relay IN pin controlling the lock
#define SIM900_RX_PIN   16   // ESP32 RX2  <- SIM900A TX
#define SIM900_TX_PIN   17   // ESP32 TX2  -> SIM900A RX (via voltage divider if needed)
// ----------------------------------------------

HardwareSerial sim900(2);
WebServer server(80);
Preferences prefs;

String phoneNumbers[10];
int numPhones = 0;

bool systemArmed   = true;
bool doorOpen       = false;
bool lockEngaged    = true;
unsigned long lastTamperAlert  = 0;
const unsigned long TAMPER_COOLDOWN = 30000; // 30 sec between repeat alerts
const unsigned long RING_TIMEOUT    = 25000; // ring each number for max 25 sec

// ---------------- WiFi ----------------
void connectWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) {
    delay(300);
  }
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("WiFi connected: " + WiFi.localIP().toString());
  } else {
    Serial.println("WiFi NOT connected - running on GSM backup only");
  }
}

// ---------------- Phone number storage ----------------
void splitNumbers(String source) {
  numPhones = 0;
  int start = 0, idx;
  while ((idx = source.indexOf(',', start)) != -1 && numPhones < 10) {
    String n = source.substring(start, idx);
    n.trim();
    if (n.length() >= 5) phoneNumbers[numPhones++] = n;
    start = idx + 1;
  }
  if (start < (int)source.length() && numPhones < 10) {
    String n = source.substring(start);
    n.trim();
    if (n.length() >= 5) phoneNumbers[numPhones++] = n;
  }
}

void loadPhoneNumbers() {
  String stored = prefs.getString("numbers", defaultNumbers);
  splitNumbers(stored);
}

void savePhoneNumbers() {
  String combined = "";
  for (int i = 0; i < numPhones; i++) {
    combined += phoneNumbers[i];
    if (i < numPhones - 1) combined += ",";
  }
  prefs.putString("numbers", combined);
}

// ---------------- URL encode helper ----------------
String urlEncode(const String &str) {
  String encoded = "";
  char c;
  for (unsigned int i = 0; i < str.length(); i++) {
    c = str.charAt(i);
    if (isalnum(c)) {
      encoded += c;
    } else if (c == ' ') {
      encoded += "%20";
    } else {
      char buf[4];
      sprintf(buf, "%%%02X", (unsigned char)c);
      encoded += buf;
    }
  }
  return encoded;
}

// ---------------- Telegram Alert ----------------
void sendTelegramMessage(const String &text) {
  WiFiClientSecure client;
  client.setInsecure();
  if (!client.connect("api.telegram.org", 443)) {
    Serial.println("Telegram connect failed");
    return;
  }
  String url = "/bot" + String(TELEGRAM_BOT_TOKEN) + "/sendMessage?chat_id=" +
               String(TELEGRAM_CHAT_ID) + "&text=" + urlEncode(text);
  client.println("GET " + url + " HTTP/1.1");
  client.println("Host: api.telegram.org");
  client.println("Connection: close");
  client.println();
  unsigned long t = millis();
  while (client.connected() && millis() - t < 4000) {
    while (client.available()) client.read();
  }
  client.stop();
}

// ---------------- WhatsApp Alert (via CallMeBot) ----------------
void sendWhatsAppMessage(const String &text) {
  WiFiClientSecure client;
  client.setInsecure();
  if (!client.connect("api.callmebot.com", 443)) {
    Serial.println("CallMeBot connect failed");
    return;
  }
  String url = "/whatsapp.php?phone=" + String(CALLMEBOT_PHONE) +
               "&text=" + urlEncode(text) + "&apikey=" + String(CALLMEBOT_APIKEY);
  client.println("GET " + url + " HTTP/1.1");
  client.println("Host: api.callmebot.com");
  client.println("Connection: close");
  client.println();
  unsigned long t = millis();
  while (client.connected() && millis() - t < 4000) {
    while (client.available()) client.read();
  }
  client.stop();
}

// ---------------- SIM900A helpers ----------------
bool sim900SendCmd(const String &cmd, const String &expected, unsigned long timeout) {
  while (sim900.available()) sim900.read(); // flush
  sim900.println(cmd);
  String response = "";
  unsigned long start = millis();
  while (millis() - start < timeout) {
    while (sim900.available()) response += (char)sim900.read();
    if (response.indexOf(expected) >= 0) return true;
  }
  return false;
}

void initSIM900() {
  delay(3000); // let module boot
  sim900SendCmd("AT", "OK", 2000);
  sim900SendCmd("AT+CMGF=1", "OK", 2000); // SMS text mode
}

void sendSMS(const String &number, const String &text) {
  if (number.length() < 5) return;
  sim900SendCmd("AT+CMGF=1", "OK", 1500);
  while (sim900.available()) sim900.read();
  sim900.print("AT+CMGS=\"");
  sim900.print(number);
  sim900.println("\"");
  delay(500);
  sim900.print(text);
  delay(200);
  sim900.write(26); // Ctrl+Z -> send
  delay(4000);
}

void makeCall(const String &number) {
  if (number.length() < 5) return;
  while (sim900.available()) sim900.read();
  sim900.print("ATD");
  sim900.print(number);
  sim900.println(";");
}

void hangUp() {
  sim900.println("ATH");
  delay(1500);
}

// ---------------- Auto dial sequence (up to 10 numbers) ----------------
void autoDialSequence() {
  for (int i = 0; i < numPhones; i++) {
    Serial.println("Dialing: " + phoneNumbers[i]);
    makeCall(phoneNumbers[i]);

    unsigned long start = millis();
    bool callEnded = false;
    String resp = "";
    while (millis() - start < RING_TIMEOUT && !callEnded) {
      while (sim900.available()) resp += (char)sim900.read();
      if (resp.indexOf("BUSY") >= 0 || resp.indexOf("NO CARRIER") >= 0 ||
          resp.indexOf("NO ANSWER") >= 0) {
        callEnded = true;
      }
    }
    hangUp();
    delay(2000);
  }
}

// ---------------- Tamper handler ----------------
void handleTamper() {
  unsigned long now = millis();
  if (now - lastTamperAlert < TAMPER_COOLDOWN) return;
  lastTamperAlert = now;

  String msg = "Smart Lock Pro Alert: Door opened/tampered without authorization!";

  bool wifiOk = (WiFi.status() == WL_CONNECTED);
  if (wifiOk) {
    sendTelegramMessage(msg);
    sendWhatsAppMessage(msg);
  }

  for (int i = 0; i < numPhones; i++) {
    sendSMS(phoneNumbers[i], msg);
  }

  autoDialSequence();
}

// ---------------- HTTP API for Android App ----------------
void setupWebServer() {
  server.on("/status", HTTP_GET, []() {
    String json = "{";
    json += "\"door\":\"" + String(doorOpen ? "open" : "closed") + "\",";
    json += "\"lock\":\"" + String(lockEngaged ? "locked" : "unlocked") + "\",";
    json += "\"armed\":" + String(systemArmed ? "true" : "false") + ",";
    json += "\"numbers\":" + String(numPhones) + ",";
    json += "\"wifi\":\"" + String(WiFi.status() == WL_CONNECTED ? "connected" : "disconnected") + "\"";
    json += "}";
    server.send(200, "application/json", json);
  });

  server.on("/lock", HTTP_GET, []() {
    lockEngaged = true;
    digitalWrite(RELAY_LOCK_PIN, HIGH); // adjust HIGH/LOW per your relay+lock wiring
    server.send(200, "text/plain", "Locked");
  });

  server.on("/unlock", HTTP_GET, []() {
    lockEngaged = false;
    digitalWrite(RELAY_LOCK_PIN, LOW);
    server.send(200, "text/plain", "Unlocked");
  });

  server.on("/arm", HTTP_GET, []() {
    systemArmed = true;
    server.send(200, "text/plain", "Armed");
  });

  server.on("/disarm", HTTP_GET, []() {
    systemArmed = false;
    server.send(200, "text/plain", "Disarmed");
  });

  server.on("/testcall", HTTP_GET, []() {
    if (numPhones > 0) {
      makeCall(phoneNumbers[0]);
      server.send(200, "text/plain", "Calling " + phoneNumbers[0]);
    } else {
      server.send(200, "text/plain", "No numbers saved");
    }
  });

  server.on("/setnumbers", HTTP_POST, []() {
    String body = server.arg("plain");
    splitNumbers(body);
    savePhoneNumbers();
    server.send(200, "text/plain", "Saved " + String(numPhones) + " number(s)");
  });

  server.begin();
}

// ---------------- Setup & Loop ----------------
void setup() {
  Serial.begin(115200);
  sim900.begin(9600, SERIAL_8N1, SIM900_RX_PIN, SIM900_TX_PIN);

  pinMode(REED_SWITCH_PIN, INPUT_PULLUP);
  pinMode(RELAY_LOCK_PIN, OUTPUT);
  digitalWrite(RELAY_LOCK_PIN, HIGH); // default: locked

  prefs.begin("smartlock", false);
  loadPhoneNumbers();

  connectWiFi();
  setupWebServer();
  initSIM900();

  if (WiFi.status() == WL_CONNECTED) {
    sendTelegramMessage("Smart Lock Pro is online and armed.");
  }
}

void loop() {
  server.handleClient();

  // Debounced reed switch read
  static unsigned long lastDebounce = 0;
  static bool lastRaw = false;
  bool raw = (digitalRead(REED_SWITCH_PIN) == HIGH); // HIGH = circuit open = door open

  if (raw != lastRaw) {
    lastDebounce = millis();
    lastRaw = raw;
  }
  if (millis() - lastDebounce > 100) {
    if (raw != doorOpen) {
      doorOpen = raw;
      if (doorOpen && systemArmed) {
        handleTamper();
      }
    }
  }

  // Periodic WiFi reconnect attempt (every 30 sec while disconnected)
  if (WiFi.status() != WL_CONNECTED) {
    static unsigned long lastAttempt = 0;
    if (millis() - lastAttempt > 30000) {
      lastAttempt = millis();
      connectWiFi();
    }
  }
}
