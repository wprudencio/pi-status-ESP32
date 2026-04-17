#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include <SPI.h>
#include <WiFi.h>
#include <ESPAsyncWebServer.h>
#include <Adafruit_NeoPixel.h>
#include <time.h>

// WiFi Credentials - Change these!
#define WIFI_SSID     ""
#define WIFI_PASSWORD ""

// NTP Config
#define NTP_SERVER    "pool.ntp.org"
#define GMT_OFFSET    -3 * 3600   // GMT-3 (Brazil)
#define DST_OFFSET    0

// TFT Pins
#define TFT_CS   4
#define TFT_DC   8
#define TFT_RST  9
#define TFT_MOSI 7
#define TFT_SCLK 6

// LED Pin
#define LED_PIN   10
#define LED_COUNT 1

// Screen dimensions (rotation 1 = landscape)
#define SW 160
#define SH 128

// Colors - Refined dark retro palette
#define BG           0x1080  // Dark teal background
#define DIM          0x2945  // Muted mid-tone
#define DARK_ACCENT  0x18A2  // Very dim for track/decorations
#define LABEL_DIM    0x632C  // Warm dim for secondary text
#define COLOR_WHITE  0xFFFF  // White for clock

// Mode colors
#define COLOR_WORKING 0xFFE0  // Amber yellow
#define COLOR_IDLE    0xB5B6  // Soft blue-gray
#define COLOR_DONE    0x07E0  // Bright green

// ========== STATE ==========
String currentMode = "standby";
uint16_t appColor = COLOR_IDLE;
volatile bool wifiConnected = false;

// Deferred web request processing
volatile bool pendingEvent = false;
String pendingState = "";

// Real clock (NTP synced)
int clockH = 0, clockM = 0;
unsigned long lastClockUpdate = 0;
const unsigned long clockInterval = 1000;
const unsigned long ntpResyncInterval = 600000;
unsigned long lastNtpSync = 0;

// Stopwatch (session timer)
int swMins = 0, swSecs = 0;
unsigned long lastSwTick = 0;

// Done time capture
int doneMins = 0, doneSecs = 0;

// WiFi reconnection
const unsigned long wifiCheckInterval = 30000;  // Check every 30s
unsigned long lastWifiCheck = 0;  // 0 = check immediately on first loop
bool wasWifiConnected = false;

// Progress animation
float progressPos = 0.0;
int progressDir = 1;
unsigned long lastAnimUpdate = 0;
const int animInterval = 40;  // ~25fps

// Standby pulse counter
float pulsePhase = 0.0;

// LED
Adafruit_NeoPixel led(LED_COUNT, LED_PIN, NEO_GRB + NEO_KHZ800);
volatile bool pendingLedBlink = false;

// Web Server
AsyncWebServer server(80);
bool serverStarted = false;

Adafruit_ST7735 tft = Adafruit_ST7735(TFT_CS, TFT_DC, TFT_RST);

// ========== GRADIENT BAR CONFIG ==========
#define TRACK_X    16
#define TRACK_Y    100      // Below status, near bottom
#define TRACK_H    6
#define TRACK_W    (SW - 32)  // 128px

// ========== COLOR HELPERS ==========

// Linear interpolation between two RGB565 colors
uint16_t lerpColor(uint16_t c1, uint16_t c2, float t) {
  if (t <= 0.0f) return c1;
  if (t >= 1.0f) return c2;

  int r1 = (c1 >> 11) & 0x1F;
  int g1 = (c1 >> 5) & 0x3F;
  int b1 = c1 & 0x1F;
  int r2 = (c2 >> 11) & 0x1F;
  int g2 = (c2 >> 5) & 0x3F;
  int b2 = c2 & 0x1F;

  int r = r1 + (int)((r2 - r1) * t);
  int g = g1 + (int)((g2 - g1) * t);
  int b = b1 + (int)((b2 - b1) * t);

  return (uint16_t)((r << 11) | (g << 5) | b);
}

// ========== NTP ==========

void syncNTP() {
  configTime(GMT_OFFSET, DST_OFFSET, NTP_SERVER);
  struct tm timeinfo;
  if (getLocalTime(&timeinfo)) {
    clockH = timeinfo.tm_hour;
    clockM = timeinfo.tm_min;
    Serial.printf("NTP synced: %02d:%02d\n", clockH, clockM);
  } else {
    Serial.println("NTP sync failed");
  }
}

// ========== DRAWING HELPERS ==========

void drawCornerAccents() {
  int m = 4;
  int len = 8;

  tft.drawFastHLine(m, m, len, appColor);
  tft.drawFastVLine(m, m, len, appColor);
  tft.drawFastHLine(SW - m - len, m, len, appColor);
  tft.drawFastVLine(SW - m - 1, m, len, appColor);
  tft.drawFastHLine(m, SH - m - 1, len, appColor);
  tft.drawFastVLine(m, SH - m - len, len, appColor);
  tft.drawFastHLine(SW - m - len, SH - m - 1, len, appColor);
  tft.drawFastVLine(SW - m - 1, SH - m - len, len, appColor);
}

void drawTopBar() {
  // Thin separator line
  tft.drawFastHLine(8, 24, SW - 16, DARK_ACCENT);

  // Mode label - centered, colored
  tft.setTextSize(1);
  tft.setTextColor(appColor);

  String label;
  if (currentMode == "standby") label = "STANDBY";
  else if (currentMode == "inprogress") label = "WORKING";
  else if (currentMode == "completed") label = "DONE";

  int tw = label.length() * 6;
  tft.setCursor((SW - tw) / 2, 13);
  tft.print(label);

  // Clock - left side, always visible, white
  tft.fillRect(10, 12, 30, 9, BG);
  tft.setTextColor(COLOR_WHITE);
  tft.setCursor(10, 13);
  if (clockH < 10) tft.print("0");
  tft.print(clockH);
  tft.print(":");
  if (clockM < 10) tft.print("0");
  tft.print(clockM);

  // WiFi indicator - green circle
  if (wifiConnected) {
    tft.fillCircle(SW - 16, 14, 3, COLOR_DONE);
  } else {
    tft.fillCircle(SW - 16, 14, 3, 0xF800);
  }
}

void drawCenterContent() {
  // Clear center area (below top bar to above progress bar)
  tft.fillRect(0, 26, SW, 72, BG);

  // "Pi" - size 3, centered
  tft.setTextSize(3);
  tft.setTextColor(appColor);
  int piW = 2 * 18;
  tft.setCursor((SW - piW) / 2, 32);
  tft.print("Pi");

  // Small decorative divider
  int divW = 20;
  tft.drawFastHLine((SW - divW) / 2, 54, divW, DARK_ACCENT);

  // Status word - size 2, centered
  tft.setTextSize(2);
  tft.setTextColor(appColor);
  int statusW = currentMode.length() * 12;
  tft.setCursor((SW - statusW) / 2, 62);
  tft.print(currentMode);

  // Stopwatch below status
  if (currentMode != "standby") {
    tft.setTextSize(1);
    tft.setTextColor(appColor);

    int dm = (currentMode == "completed") ? doneMins : swMins;
    int ds = (currentMode == "completed") ? doneSecs : swSecs;

    String timeStr = "";
    if (dm < 10) timeStr += "0";
    timeStr += String(dm);
    timeStr += ":";
    if (ds < 10) timeStr += "0";
    timeStr += String(ds);

    int ttw = timeStr.length() * 6;
    tft.setCursor((SW - ttw) / 2, 86);
    tft.print(timeStr);
  }
}

void drawProgressBar() {
  // Clear track area
  tft.fillRect(TRACK_X, TRACK_Y, TRACK_W, TRACK_H, BG);

  if (currentMode == "standby") {
    // Soft breathing glow from center
    pulsePhase += 0.06;
    float breath = (sin(pulsePhase) + 1.0f) * 0.5f;  // 0.0 to 1.0

    for (int x = 0; x < TRACK_W; x++) {
      float centerDist = abs(x - TRACK_W / 2) / (float)(TRACK_W / 2);
      float brightness = breath * (1.0f - centerDist * 0.8f);
      uint16_t col = lerpColor(DARK_ACCENT, DIM, brightness);
      tft.drawFastVLine(TRACK_X + x, TRACK_Y, TRACK_H, col);
    }

  } else if (currentMode == "inprogress") {
    // Gradient comet sweep
    float speed = 1.5f;
    progressPos += progressDir * speed;

    if (progressPos >= TRACK_W - 1) {
      progressPos = TRACK_W - 1;
      progressDir = -1;
    } else if (progressPos <= 0) {
      progressPos = 0;
      progressDir = 1;
    }

    int headX = (int)progressPos;

    for (int x = 0; x < TRACK_W; x++) {
      // Distance from head, accounting for direction
      float dist;
      if (progressDir > 0) {
        dist = (float)(headX - x);
      } else {
        dist = (float)(x - headX);
      }

      uint16_t col;

      if (dist >= -4 && dist < 0) {
        // Leading edge glow
        float t = 1.0f + (dist / 4.0f);
        col = lerpColor(DARK_ACCENT, appColor, t);
      } else if (dist >= 0 && dist < 3) {
        // Bright core
        col = appColor;
      } else if (dist >= 3 && dist < 40) {
        // Trailing gradient fade
        float t = (dist - 3) / 37.0f;
        col = lerpColor(appColor, DARK_ACCENT, t);
      } else {
        // Dim track background
        col = DARK_ACCENT;
      }

      tft.drawFastVLine(TRACK_X + x, TRACK_Y, TRACK_H, col);
    }

  } else if (currentMode == "completed") {
    // Full gradient bar - brighter center, softer edges
    for (int x = 0; x < TRACK_W; x++) {
      float edgeDist = abs(x - TRACK_W / 2) / (float)(TRACK_W / 2);
      uint16_t col = lerpColor(appColor, DIM, edgeDist * 0.35f);
      tft.drawFastVLine(TRACK_X + x, TRACK_Y, TRACK_H, col);
    }
  }
}

// ========== REFRESH UI ==========

void refreshUI() {
  tft.fillScreen(BG);
  drawCornerAccents();
  drawTopBar();
  drawCenterContent();
  drawProgressBar();
}

// ========== TIME ==========

void updateClock() {
  if (millis() - lastClockUpdate >= clockInterval) {
    lastClockUpdate = millis();

    struct tm timeinfo;
    if (getLocalTime(&timeinfo)) {
      int newH = timeinfo.tm_hour;
      int newM = timeinfo.tm_min;
      if (newH != clockH || newM != clockM) {
        clockH = newH;
        clockM = newM;
        drawTopBar();
      }
    }
  }

  if (wifiConnected && millis() - lastNtpSync > ntpResyncInterval) {
    lastNtpSync = millis();
    syncNTP();
  }
}

void updateStopwatch() {
  if (currentMode != "inprogress") return;

  if (millis() - lastSwTick >= 1000) {
    lastSwTick = millis();
    swSecs++;

    if (swSecs >= 60) {
      swSecs = 0;
      swMins++;
      if (swMins >= 60) swMins = 0;
    }
    drawCenterContent();
  }
}

// ========== WEB SERVER ==========

void handlePost(AsyncWebServerRequest *request) {
  String newState = "";

  // 1. Check POST body param (form-urlencoded)
  if (request->hasParam("event", true)) {
    newState = request->getParam("event", true)->value();
  }
  // 2. Check query string param (?event=...)
  else if (request->hasParam("event", false)) {
    newState = request->getParam("event", false)->value();
  }
  // 3. Fallback: raw body content
  else if (request->contentLength() > 0) {
    newState = request->arg(0);
  }
  // 4. URL path like /status/agent_start
  else {
    String path = request->url();
    if (path.startsWith("/status/")) {
      newState = path.substring(8);
    }
  }

  if (newState.length() == 0) {
    request->send(400, "text/plain", "Missing 'event' parameter");
    return;
  }

  newState.toLowerCase();
  Serial.printf("Event: %s\n", newState.c_str());

  // Map external agent terms to internal states
  if (newState == "agent_start") newState = "inprogress";
  else if (newState == "agent_end") newState = "completed";
  else if (newState == "session_start") newState = "standby";

  if (newState == "inprogress" || newState == "standby" || newState == "completed") {
    pendingState = newState;
    pendingEvent = true;
  }

  request->send(200, "text/plain", "OK");
}


// ========== PROCESS PENDING EVENT ==========

void processPendingEvent() {
  if (!pendingEvent) return;
  pendingEvent = false;

  String newState = pendingState;
  Serial.printf("Processing event: %s\n", newState.c_str());

  if (newState == "completed" && currentMode == "inprogress") {
    doneMins = swMins;
    doneSecs = swSecs;
  }

  if (newState == "inprogress") {
    swMins = 0;
    swSecs = 0;
    lastSwTick = millis();
  }

  currentMode = newState;

  if (newState == "inprogress") appColor = COLOR_WORKING;
  else if (newState == "standby") appColor = COLOR_IDLE;
  else if (newState == "completed") appColor = COLOR_DONE;

  progressPos = 0;
  progressDir = 1;
  pulsePhase = 0;

  if (newState == "completed") {
    pendingLedBlink = true;
  }

  refreshUI();
}

// ========== LED BLINK ==========

void runPendingLedBlink() {
  if (!pendingLedBlink) return;
  pendingLedBlink = false;
  for (int i = 0; i < 3; i++) {
    led.setPixelColor(0, led.Color(0, 255, 0));
    led.show();
    delay(80);
    led.setPixelColor(0, 0);
    led.show();
    delay(80);
  }
}

// ========== WIFI ==========


void startServerIfNeeded() {
  if (!serverStarted) {
    server.on("/status", HTTP_POST, handlePost);
  server.on("/status", HTTP_GET, handlePost);  // Also accept GET for curl/browser testing
    server.begin();
    serverStarted = true;
    Serial.println("Async POST Server started on /status");
  }
}

void connectWiFi() {
  Serial.println("Connecting to WiFi...");
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 40) {
    delay(250);
    Serial.print(".");
    attempts++;
  }

  Serial.println();
  if (WiFi.status() == WL_CONNECTED) {
    wifiConnected = true;
    Serial.println("WiFi connected!");
    Serial.print("IP Address: ");
    Serial.println(WiFi.localIP());
    refreshUI();
  } else {
    Serial.println("WiFi failed, will retry in background.");
  }
}

void checkWiFiReconnect() {
  if (!wifiConnected) {
    // Not connected — retry periodically
    if (millis() - lastWifiCheck < wifiCheckInterval) return;
    lastWifiCheck = millis();

    Serial.println("Attempting WiFi reconnect...");
    connectWiFi();

    if (wifiConnected) {
      syncNTP();
      lastNtpSync = millis();
      startServerIfNeeded();
      refreshUI();
    }
    return;
  }

  // Currently connected — check if still up
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi connection lost!");
    wifiConnected = false;
    refreshUI();
  }
}

// ========== SETUP & LOOP ==========

void setup() {
  Serial.begin(115200);

  // WiFi config — set once before connecting
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);              // No WiFi sleep = faster connect & stable
  WiFi.setAutoReconnect(true);        // ESP32 handles reconnect internally
  WiFi.persistent(true);              // Save credentials to flash

  SPI.begin(TFT_SCLK, -1, TFT_MOSI, TFT_CS);
  tft.initR(INITR_BLACKTAB);
  tft.setRotation(3);
  tft.fillScreen(BG);

  led.begin();
  led.show();
  refreshUI();

  connectWiFi();

  if (wifiConnected) {
    syncNTP();
    lastNtpSync = millis();
    startServerIfNeeded();
    refreshUI();
  }
}

void loop() {
  processPendingEvent();
  runPendingLedBlink();
  checkWiFiReconnect();
  updateClock();
  updateStopwatch();

  // Only animate in standby and inprogress modes
  if (currentMode != "completed" && millis() - lastAnimUpdate > animInterval) {
    lastAnimUpdate = millis();
    drawProgressBar();
  }
}
