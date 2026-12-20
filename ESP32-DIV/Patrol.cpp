#include "config.h"
#include "Patrol.h"
#include <Preferences.h>
#include <ctype.h>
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
  // ALPR, cameras, in-car video, fleet routers/radios, and MDT hardware.
  {"Flock", "Flock"}, {"Flock", "FLOCK"}, {"Flock", "FlockOS"}, {"Flock", "flock-safety"},
  {"Elight", "Elight"}, {"Jenoptik", "Jenoptik"}, {"Redflex", "Redflex"},
  {"Sensys", "Sensys"}, {"Vitronic", "Vitronic"}, {"Kapsch", "Kapsch"},
  {"Conduent", "Conduent"}, {"TransCore", "TransCore"}, {"Neology", "Neology"},
  {"Vigilant", "Vigilant"}, {"Genetec", "Genetec"},
  {"Axon", "Axon"}, {"Axon", "AXON"}, {"Axon", "Evidence"},
  {"WatchGuard", "WatchGuard"}, {"WatchGuard", "WGVideo"},
  {"DigitalAlly", "DigitalAlly"}, {"DigitalAlly", "Digital Ally"},
  {"Reveal", "Reveal"}, {"Utility", "Utility Inc"}, {"Wolfcom", "Wolfcom"},
  {"Cradlepoint", "Cradlepoint"}, {"Cradlepoint", "CBA8"},
  {"Sierra", "Sierra Wireless"}, {"Sierra", "AirLink"},
  {"Digi", "Digi"}, {"CalAmp", "CalAmp"}, {"CalAmp", "LMDirect"},
  {"Motorola", "Motorola"}, {"Motorola", "APX"}, {"Motorola", "MOTOROLA"},
  {"L3Harris", "L3Harris"}, {"L3Harris", "Harris"},
  {"MDT", "MDT"}, {"MDT", "-MDT"}, {"Toughbook", "Toughbook"},
  {"Getac", "Getac"}, {"Panasonic", "Panasonic"}, {"Dell", "Latitude"},
};
const Sig kBle[] = {
  {"Flock", "Flock"}, {"Flock X3", "X3"}, {"Flock Raven", "Raven"},
  {"Flock", "FLOCK"}, {"Flock", "FlockOS"},
  {"Axon cam", "Axon"}, {"Axon cam", "AXON"}, {"Axon cam", "AB3"},
  {"Axon cam", "Body"}, {"Axon cam", "AxonBody"},
  {"WatchGuard", "WatchGuard"}, {"DigitalAlly", "DigitalAlly"},
  {"Reveal", "Reveal"}, {"Wolfcom", "Wolfcom"},
  {"Motorola", "Motorola"}, {"Motorola", "APX"},
  {"Getac", "Getac"}, {"Toughbook", "Toughbook"},
};
struct Oui { const char* label; uint8_t b[3]; };
// Vendor-prefix entries are heuristic clues, not verified device identities.
const Oui kOui[] = {
  {"Axon OUI", {0x00, 0x25, 0xDF}}, {"Sierra OUI", {0x00, 0x14, 0x3E}},
  {"Sierra OUI", {0x00, 0xA0, 0xF8}}, {"Cradlepoint OUI", {0x00, 0x30, 0x44}},
  {"Cradlepoint OUI", {0x00, 0x1C, 0x7F}}, {"Motorola OUI", {0x00, 0x0C, 0xE5}},
  {"Motorola OUI", {0x00, 0x15, 0x70}}, {"Getac OUI", {0x00, 0x0B, 0x6B}},
  {"Panasonic OUI", {0x00, 0x80, 0xF0}}, {"Digi OUI", {0x00, 0x40, 0x9D}},
  {"CalAmp OUI", {0x00, 0x0A, 0xF5}}, {"L3Harris OUI", {0x00, 0x1D, 0x6F}},
  {"Flock OUI", {0xEC, 0x1B, 0xBD}}, {"Flock OUI", {0x38, 0x8B, 0x59}},
};
constexpr uint8_t kExtMax = 24;
struct ExtText { char label[18]; char needle[24]; };
struct ExtOui { char label[18]; uint8_t b[3]; };
ExtText s_extSsid[kExtMax]{};
ExtOui s_extOui[kExtMax]{};
uint8_t s_extSsidN = 0, s_extOuiN = 0;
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
#ifndef PATROL_WIDE
#define PATROL_WIDE 1
#endif
#ifndef PATROL_SG_RISE
#define PATROL_SG_RISE 12
#endif
#ifndef PATROL_24_PCT
#define PATROL_24_PCT 40
#endif
#if PATROL_WIDE
// Patrol uses the optional third nRF24 footprint and the board's configured CC1101.
RF24 s_patrolNrf(NRF24_SCAN_CE, NRF24_SCAN_CSN, 8000000);
bool s_ccReady = false;
bool s_nrfReady = false;
uint8_t s_wideCycle = 0;
int16_t s_sgFloor[4] = {-95, -95, -95, -95};
const uint32_t kPatrolSgHz[] = {315000000UL, 433920000UL, 868350000UL, 915000000UL};
const uint8_t kPatrol24Channels[] = {2, 12, 22, 32, 42, 52, 62, 72, 82};
#endif
Preferences s_preferences;
bool s_preferencesOpen = false;

void loadSsidExtensions() {
  s_extSsidN = 0;
  if (!isSDCardAvailable()) return;
  File file = SD.open("/patrol/ssid.txt", FILE_READ);
  if (!file) return;
  while (file.available() && s_extSsidN < kExtMax) {
    String line = file.readStringUntil('\n');
    line.trim();
    if (!line.length() || line[0] == '#') continue;
    const int separator = line.indexOf('|');
    if (separator <= 0) continue;
    String label = line.substring(0, separator);
    String needle = line.substring(separator + 1);
    label.trim(); needle.trim();
    if (!label.length() || !needle.length()) continue;
    ExtText& entry = s_extSsid[s_extSsidN++];
    snprintf(entry.label, sizeof(entry.label), "%s", label.c_str());
    snprintf(entry.needle, sizeof(entry.needle), "%s", needle.c_str());
  }
  file.close();
}

void loadOuiExtensions() {
  s_extOuiN = 0;
  if (!isSDCardAvailable()) return;
  File file = SD.open("/patrol/oui.txt", FILE_READ);
  if (!file) return;
  while (file.available() && s_extOuiN < kExtMax) {
    String line = file.readStringUntil('\n');
    line.trim();
    if (!line.length() || line[0] == '#') continue;
    const int separator = line.indexOf('|');
    if (separator <= 0) continue;
    String label = line.substring(0, separator);
    String hex = line.substring(separator + 1);
    label.trim(); hex.trim();
    if (!label.length() || hex.length() != 6) continue;
    bool valid = true;
    for (uint8_t i = 0; i < 6; ++i) {
      if (!isxdigit(static_cast<unsigned char>(hex[i]))) { valid = false; break; }
    }
    if (!valid) continue;
    ExtOui& entry = s_extOui[s_extOuiN++];
    snprintf(entry.label, sizeof(entry.label), "%s", label.c_str());
    for (uint8_t i = 0; i < 3; ++i) {
      char byteText[3] = {hex[2 * i], hex[2 * i + 1], '\0'};
      entry.b[i] = static_cast<uint8_t>(strtoul(byteText, nullptr, 16));
    }
  }
  file.close();
}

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
#if PATROL_WIDE
  tft.setTextColor(UI_DIM_TEXT, TFT_BLACK);
  tft.setCursor(max(6, tft.width() - 70), 54);
  tft.printf("%s%s", s_ccReady ? "SG " : "", s_nrfReady ? "24" : "");
#endif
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
    if (!matched && ssid.length()) {
      for (uint8_t k = 0; k < s_extSsidN; ++k) {
        if (ssid.indexOf(s_extSsid[k].needle) >= 0) {
          pushHit(s_extSsid[k].label, "SSID extension", static_cast<int8_t>(WiFi.RSSI(i)));
          addScore(3);
          matched = true;
          break;
        }
      }
    }
    if (!matched && bssid) {
      for (const Oui& oui : kOui) {
        if (memcmp(bssid, oui.b, sizeof(oui.b)) == 0) {
          char prefix[7];
          snprintf(prefix, sizeof(prefix), "%02X%02X%02X", bssid[0], bssid[1], bssid[2]);
          pushHit(oui.label, prefix, static_cast<int8_t>(WiFi.RSSI(i)));
          addScore(1);
          matched = true;
          break;
        }
      }
      if (!matched) {
        for (uint8_t k = 0; k < s_extOuiN; ++k) {
          if (memcmp(bssid, s_extOui[k].b, sizeof(s_extOui[k].b)) == 0) {
            char prefix[7];
            snprintf(prefix, sizeof(prefix), "%02X%02X%02X", bssid[0], bssid[1], bssid[2]);
            pushHit(s_extOui[k].label, prefix, static_cast<int8_t>(WiFi.RSSI(i)));
            addScore(1);
            break;
          }
        }
      }
    }
  }
  WiFi.scanDelete();
}

#if PATROL_WIDE
void scanPatrolSubGHz() {
  for (uint8_t i = 0; i < ARRAY_SIZE(kPatrolSgHz); ++i) {
    ELECHOUSE_cc1101.setMHZ(kPatrolSgHz[i] / 1000000.0f);
    ELECHOUSE_cc1101.SetRx();
    delay(3);
    const int16_t rssi = static_cast<int16_t>(ELECHOUSE_cc1101.getRssi());
    const int16_t priorFloor = s_sgFloor[i];
    s_sgFloor[i] = rssi < priorFloor
        ? static_cast<int16_t>((priorFloor * 3 + rssi) / 4)
        : static_cast<int16_t>((priorFloor * 31 + rssi) / 32);
    if (rssi > priorFloor + PATROL_SG_RISE) {
      char detail[12];
      snprintf(detail, sizeof(detail), "%lu.%02lu MHz",
          static_cast<unsigned long>(kPatrolSgHz[i] / 1000000UL),
          static_cast<unsigned long>((kPatrolSgHz[i] / 10000UL) % 100UL));
      pushHit("Sub-GHz", detail, static_cast<int8_t>(rssi));
      addScore(1);
    }
  }
  ELECHOUSE_cc1101.setSidle();
}

void scanPatrol24GHz() {
  uint8_t carriers = 0;
  for (uint8_t channel : kPatrol24Channels) {
    s_patrolNrf.setChannel(channel);
    s_patrolNrf.startListening();
    delayMicroseconds(200);
    if (s_patrolNrf.testCarrier()) ++carriers;
    s_patrolNrf.stopListening();
  }
  if (carriers * 100 / ARRAY_SIZE(kPatrol24Channels) >= PATROL_24_PCT) {
    char detail[12];
    snprintf(detail, sizeof(detail), "%u/%u ch", carriers,
        static_cast<unsigned>(ARRAY_SIZE(kPatrol24Channels)));
    pushHit("2.4 GHz", detail, -60);
    addScore(1);
  }
}
#endif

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
  loadSsidExtensions();
  loadOuiExtensions();
#if PATROL_WIDE
  reclaimSharedSpiBus();
  pinMode(CC1101_CS, OUTPUT);
  digitalWrite(CC1101_CS, HIGH);
  ELECHOUSE_cc1101.setSpiPin(CC1101_SCK, CC1101_MISO, CC1101_MOSI, CC1101_CS);
  ELECHOUSE_cc1101.setGDO(CC1101_GDO0, CC1101_GDO2);
  ELECHOUSE_cc1101.Init();
  s_ccReady = ELECHOUSE_cc1101.getCC1101();
  if (s_ccReady) {
    ELECHOUSE_cc1101.setCCMode(0);
    ELECHOUSE_cc1101.setModulation(0);
    ELECHOUSE_cc1101.setRxBW(500.0);
  }
  SPI.begin(NRF24_SPI_SCK, NRF24_SPI_MISO, NRF24_SPI_MOSI, NRF24_SPI_SS);
  s_nrfReady = s_patrolNrf.begin();
  if (s_nrfReady) {
    s_patrolNrf.setAutoAck(false);
    s_nrfReady = s_patrolNrf.setDataRate(RF24_1MBPS);
  }
  if (!s_nrfReady) s_patrolNrf.powerDown();
#endif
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
#if PATROL_WIDE
  // Rotate long SPI-based sweeps so neither monopolizes the UI scan cycle.
  if ((s_wideCycle & 1u) == 0 && s_ccReady) scanPatrolSubGHz();
  if ((s_wideCycle & 1u) != 0 && s_nrfReady) scanPatrol24GHz();
  ++s_wideCycle;
#endif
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
#if PATROL_WIDE
  if (s_ccReady) ELECHOUSE_cc1101.setSidle();
  if (s_nrfReady) s_patrolNrf.powerDown();
  s_ccReady = false;
  s_nrfReady = false;
#endif
  WifiScan::resumeBackgroundWifiScan();
  restoreSdAfterSharedSpi();
}
}  // namespace Patrol
