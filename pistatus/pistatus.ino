#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include <SPI.h>
#include <WiFi.h>
#include <ESPAsyncWebServer.h>
#include <Adafruit_NeoPixel.h>

// WiFi Credentials - Change these!
#define WIFI_SSID     ""
#define WIFI_PASSWORD ""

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
#define DARK_ACCENT  0x18A2  // Dim accent for lines/decorations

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

// WiFi reconnection
const unsigned long wifiCheckInterval = 30000;  // Check every 30s
unsigned long lastWifiCheck = 0;  // 0 = check immediately on first loop

// LED
Adafruit_NeoPixel led(LED_COUNT, LED_PIN, NEO_GRB + NEO_KHZ800);
volatile bool pendingLedBlink = false;

// Web Server
AsyncWebServer server(80);
bool serverStarted = false;

Adafruit_ST7735 tft = Adafruit_ST7735(TFT_CS, TFT_DC, TFT_RST);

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

  // WiFi indicator - green circle
  if (wifiConnected) {
    tft.fillCircle(SW - 16, 14, 3, COLOR_DONE);
  } else {
    tft.fillCircle(SW - 16, 14, 3, 0xF800);
  }
}

void drawCenterContent() {
  // Clear center area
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

}

// ========== REFRESH UI ==========

void refreshUI() {
  tft.fillScreen(BG);
  drawCornerAccents();
  drawTopBar();
  drawCenterContent();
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

  currentMode = newState;

  if (newState == "inprogress") appColor = COLOR_WORKING;
  else if (newState == "standby") appColor = COLOR_IDLE;
  else if (newState == "completed") appColor = COLOR_DONE;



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
    startServerIfNeeded();
    refreshUI();
  }
}

void loop() {
  processPendingEvent();
  runPendingLedBlink();
  checkWiFiReconnect();
}
