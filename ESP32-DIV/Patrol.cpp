#include "config.h"
#include "Patrol.h"
#include <Preferences.h>
#include <string.h>

#ifndef FEATURE_TEXT
#define FEATURE_TEXT ORANGE
#endif

namespace WifiScan {
void pauseBackgroundWifiScan();
void resumeBackgroundWifiScan();
}

#ifndef PATROL_LED_PIN
#define PATROL_LED_PIN 2
#endif

namespace {
struct Sig { const char* label; const char* needle; };
const Sig kSsid[] = {
  {"Flock ALPR", "Flock"}, {"Flock ALPR", "FLOCK"},
  {"Axon", "Axon"}, {"Axon", "AXON"},
  {"WatchGuard", "WatchGuard"}, {"Cradlepoint", "Cradlepoint"},
  {"Sierra", "Sierra Wireless"}, {"AirLink", "AirLink"},
  {"Motorola", "Motorola"}, {"Motorola", "APX"},
  {"L3Harris", "L3Harris"}, {"MDT", "MDT"}, {"MDT", "-MDT"},
  {"Toughbook", "Toughbook"}, {"Getac", "Getac"},
};
const Sig kBle[] = {
  {"Flock", "Flock"}, {"Flock X3", "X3"}, {"Flock Raven", "Raven"},
  {"Axon cam", "Axon"}, {"Axon cam", "AB3"}, {"Axon cam", "Body"},
  {"Motorola", "Motorola"}, {"Motorola", "APX"},
};
struct Oui { const char* label; uint8_t b[3]; };
const Oui kOui[] = {
  {"Flock OUI", {0xEC, 0x1B, 0xBD}}, {"Axon OUI", {0x00, 0x25, 0xDF}},
  {"Sierra OUI", {0x00, 0x14, 0x3E}}, {"Cradlepoint OUI", {0x00, 0x30, 0x44}},
  {"Motorola OUI", {0x00, 0x0C, 0xE5}}, {"Getac OUI", {0x00, 0x0B, 0x6B}},
  {"Panasonic OUI", {0x00, 0x80, 0xF0}},
};
struct Hit { char label[18]; char detail[20]; int8_t rssi; };
Hit s_log[5]{};
uint8_t s_logN = 0;
uint8_t s_score = 0;
uint8_t s_threshold = 4;
bool s_mute = false;
bool s_alert = false;
uint32_t s_alertEnd = 0;
uint32_t s_blink = 0;
bool s_bleReady = false;
Preferences s_preferences;
bool s_preferencesOpen = false;

void addScore(uint8_t amount) {
  s_score = static_cast<uint8_t>(min(10, static_cast<int>(s_score) + amount));
}

void pushHit(const char* label, const char* detail, int8_t rssi) {
  for (uint8_t i = 0; i < s_logN; ++i) {
    if (strcmp(s_log[i].label, label) == 0) {
      s_log[i].rssi = rssi;
      return;
    }
  }
  const uint8_t count = min(static_cast<int>(s_logN) + 1, 5);
  for (uint8_t i = count - 1; i > 0; --i) s_log[i] = s_log[i - 1];
  strncpy(s_log[0].label, label, sizeof(s_log[0].label) - 1);
  s_log[0].label[sizeof(s_log[0].label) - 1] = '\0';
  strncpy(s_log[0].detail, detail, sizeof(s_log[0].detail) - 1);
  s_log[0].detail[sizeof(s_log[0].detail) - 1] = '\0';
  s_log[0].rssi = rssi;
  s_logN = count;
}

void drawHeader() {
  tft.fillScreen(TFT_BLACK);
  drawStatusBar(currentBatteryVoltage, true);
  tft.setTextFont(2);
  tft.setTextSize(1);
  tft.setTextColor(FEATURE_TEXT, TFT_BLACK);
  tft.setCursor(6, 30);
  tft.print("Patrol Scan");
  tft.setTextFont(1);
  tft.setTextColor(UI_DIM_TEXT, TFT_BLACK);
  tft.setCursor(6, 54);
  tft.printf("Score %u / threshold %u%s", s_score, s_threshold, s_mute ? "  mute" : "");
}

void drawBody() {
  const int bottom = touchNavContentBottomY();
  tft.fillRect(0, 72, tft.width(), max(0, bottom - 72), TFT_BLACK);
  tft.setTextFont(1);
  tft.setTextSize(1);
  tft.setTextColor(s_alert ? UI_WARN : UI_OK, TFT_BLACK);
  tft.setCursor(6, 76);
  tft.print(s_alert ? "MATCH ACTIVITY" : "Monitoring");
  const int width = constrain(static_cast<int>(s_score) * 20, 0, 200);
  tft.fillRect(6, 96, min(200, tft.width() - 12), 9, UI_LINE);
  if (width > 0) tft.fillRect(6, 96, min(width, tft.width() - 12), 9, s_alert ? UI_WARN : FEATURE_TEXT);
  for (uint8_t i = 0; i < s_logN; ++i) {
    const int y = 118 + i * 18;
    if (y + 14 >= bottom) break;
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.setCursor(6, y);
    tft.printf("%s  %s  %d dBm", s_log[i].label, s_log[i].detail, static_cast<int>(s_log[i].rssi));
  }
}

void scanBle() {
  if (!s_bleReady) return;
  BLEScan* scanner = BLEDevice::getScan();
  if (!scanner) return;
  scanner->setActiveScan(false);
  scanner->setInterval(100);
  scanner->setWindow(99);
  BLEScanResults results = scanner->start(1, false);
  for (int i = 0; i < results.getCount(); ++i) {
    BLEAdvertisedDevice device = results.getDevice(i);
    if (!device.haveName()) continue;
    const String name = device.getName().c_str();
    for (const Sig& sig : kBle) {
      if (name.indexOf(sig.needle) >= 0) {
        pushHit(sig.label, "BLE name", static_cast<int8_t>(device.getRSSI()));
        addScore(3);
        break; // one score contribution per advertised device
      }
    }
  }
  scanner->clearResults();
}

void scanWifi() {
  // Explicitly request passive scans: do not send probe requests.
  const int count = WiFi.scanNetworks(false, true, true, 120, 0);
  if (count < 0) return;
  for (int i = 0; i < count && i < 32; ++i) {
    const String ssid = WiFi.SSID(i);
    const uint8_t* bssid = WiFi.BSSID(i);
    bool matched = false;
    for (const Sig& sig : kSsid) {
      if (ssid.length() && ssid.indexOf(sig.needle) >= 0) {
        pushHit(sig.label, "SSID pattern", static_cast<int8_t>(WiFi.RSSI(i)));
        addScore(3);
        matched = true;
        break;
      }
    }
    if (!matched && bssid) {
      for (const Oui& oui : kOui) {
        if (memcmp(bssid, oui.b, sizeof(oui.b)) == 0) {
          char prefix[7];
          snprintf(prefix, sizeof(prefix), "%02X%02X%02X", bssid[0], bssid[1], bssid[2]);
          pushHit(oui.label, prefix, static_cast<int8_t>(WiFi.RSSI(i)));
          addScore(1);
          break;
        }
      }
    }
  }
  WiFi.scanDelete();
}

void updateAlert() {
  const bool wasAlert = s_alert;
  s_alert = s_score >= s_threshold;
  if (s_alert) {
    s_alertEnd = millis() + 5000;
    if (millis() - s_blink >= 125) {
      s_blink = millis();
      const bool on = ((millis() / 125) & 1u) != 0;
#if PATROL_LED_PIN >= 0
      digitalWrite(PATROL_LED_PIN, on ? HIGH : LOW);
#endif
#if defined(BUZZER_PIN) && BUZZER_PIN >= 0
      if (on && !s_mute) tone(BUZZER_PIN, 2600, 50);
#endif
      setBrightness(on ? BKL_LEVEL_MAX : BKL_LEVEL_MIN);
    }
  } else {
#if PATROL_LED_PIN >= 0
    digitalWrite(PATROL_LED_PIN, LOW);
#endif
    setBrightness(settings().brightness);
    if (millis() > s_alertEnd && s_logN) s_logN = 0;
  }
  if (wasAlert != s_alert) drawHeader();
}
}  // namespace

namespace Patrol {
void setup() {
#if PATROL_LED_PIN >= 0
  pinMode(PATROL_LED_PIN, OUTPUT);
  digitalWrite(PATROL_LED_PIN, LOW);
#endif
  if (!s_preferencesOpen) {
    s_preferencesOpen = s_preferences.begin("patrol", false);
  }
  if (s_preferencesOpen) {
    s_threshold = constrain(s_preferences.getUChar("thr", 4), 1, 10);
    s_mute = s_preferences.getBool("mute", false);
  }
  s_score = 0;
  s_logN = 0;
  s_alert = false;
  s_alertEnd = 0;

  WifiScan::pauseBackgroundWifiScan();
  pauseBackgroundRadioTasks();
  WiFi.mode(WIFI_STA);
  WiFi.disconnect(false, false);
  s_bleReady = ensureBleStackReady();
  drawHeader();
  drawBody();
  setTouchNavLabels("Exit", "Thr-", "Mute", "Thr+", nullptr);
  redrawTouchButtonBar();
}

void loop() {
  updateStatusBar();
  maintainTouchNavBar();
  if (feature_exit_requested || isButtonPressedEdge(BTN_LEFT)) {
    feature_exit_requested = true;
    return;
  }
  if (isButtonPressedEdge(BTN_UP)) {
    s_threshold = min(10, static_cast<int>(s_threshold) + 1);
    drawHeader();
    drawBody();
  }
  if (isButtonPressedEdge(BTN_DOWN)) {
    s_threshold = max(1, static_cast<int>(s_threshold) - 1);
    drawHeader();
    drawBody();
  }
  if (isButtonPressedEdge(BTN_SELECT)) {
    s_mute = !s_mute;
    drawHeader();
  }

  scanBle();
  scanWifi();
  if (s_score) --s_score;
  updateAlert();
  drawBody();
  delay(10);
}

void exit() {
  if (s_preferencesOpen) {
    s_preferences.putUChar("thr", s_threshold);
    s_preferences.putBool("mute", s_mute);
    s_preferences.end();
    s_preferencesOpen = false;
  }
#if PATROL_LED_PIN >= 0
  digitalWrite(PATROL_LED_PIN, LOW);
#endif
  setBrightness(settings().brightness);
  if (BLEDevice::getScan()) {
    BLEDevice::getScan()->stop();
    BLEDevice::getScan()->clearResults();
  }
  WiFi.scanDelete();
  WiFi.mode(WIFI_OFF);
  WifiScan::resumeBackgroundWifiScan();
  restoreSdAfterSharedSpi();
}
}  // namespace Patrol
