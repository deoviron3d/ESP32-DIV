#include "config.h"
#include "WifiExtra.h"
#include "WifiGhost.h"

#include <freertos/FreeRTOS.h>
#include <freertos/portmacro.h>
#include <esp_system.h>
#include <esp_attr.h>
#include <esp_wifi.h>
#include <nvs_flash.h>

#ifndef FEATURE_TEXT
#define FEATURE_TEXT ORANGE
#endif

namespace {

static portMUX_TYPE s_monitorMux = portMUX_INITIALIZER_UNLOCKED;
// Keep the bounded tracker and graph history out of scarce internal DRAM.
// Both are session-only and are reset when their screens are opened.
RTC_DATA_ATTR static wifi_ghost::Tracker s_ghostTracker;
static volatile bool s_ghostEnabled = false;
static bool s_ghostReady = false;
static uint8_t s_ghostChannel = 1;
static uint32_t s_ghostLastHopMs = 0;
static uint32_t s_ghostLastDrawMs = 0;

static volatile uint32_t s_rfFrameCount = 0;
static volatile int32_t s_rfRssiSum = 0;
static volatile int8_t s_rfLastRssi = -127;
static volatile uint8_t s_rfLastChannel = 0;
RTC_DATA_ATTR static uint8_t s_rfSamples[48]{};
static uint8_t s_rfSampleHead = 0;
static uint32_t s_rfLastSampleMs = 0;
static uint32_t s_rfLastDrawMs = 0;
static bool s_rfReady = false;
static bool s_rfEnabled = false;
static uint8_t s_rfChannel = 1;
static uint32_t s_rfLastHopMs = 0;
static uint32_t s_rfLastRate = 0;
static int8_t s_rfAverageRssi = -127;

static void drawPassiveHeader(const char* title) {
  featureClearContent(TFT_BLACK);
  drawStatusBar(currentBatteryVoltage, true);
  tft.setTextFont(2);
  tft.setTextSize(1);
  tft.setTextColor(FEATURE_TEXT, TFT_BLACK);
  tft.setCursor(6, 30);
  tft.print(title);
}

static bool ensurePassiveWifi() {
  esp_err_t nvs = nvs_flash_init();
  if (nvs == ESP_ERR_NVS_NO_FREE_PAGES || nvs == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    if (nvs_flash_erase() != ESP_OK) return false;
    nvs = nvs_flash_init();
  }
  if (nvs != ESP_OK && nvs != ESP_ERR_INVALID_STATE) return false;

  wifi_mode_t mode = WIFI_MODE_NULL;
  const esp_err_t getMode = esp_wifi_get_mode(&mode);
  if (getMode == ESP_ERR_WIFI_NOT_INIT) {
    tcpip_adapter_init();
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    if (esp_wifi_init(&cfg) != ESP_OK) return false;
    if (esp_wifi_set_storage(WIFI_STORAGE_RAM) != ESP_OK) return false;
    if (esp_wifi_set_mode(WIFI_MODE_NULL) != ESP_OK) return false;
    if (esp_wifi_start() != ESP_OK) return false;
  } else if (getMode == ESP_OK) {
    if (esp_wifi_set_mode(WIFI_MODE_NULL) != ESP_OK) return false;
  } else {
    return false;
  }

  wifi_promiscuous_filter_t filter{};
  filter.filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT;
  if (esp_wifi_set_promiscuous_filter(&filter) != ESP_OK) return false;
  return esp_wifi_set_channel(1, WIFI_SECOND_CHAN_NONE) == ESP_OK;
}

static void ghostPromiscuousCallback(void* buffer, wifi_promiscuous_pkt_type_t type) {
  if (!s_ghostEnabled || type != WIFI_PKT_MGMT || !buffer) return;
  const wifi_promiscuous_pkt_t* packet =
      static_cast<const wifi_promiscuous_pkt_t*>(buffer);
  const uint16_t length = packet->rx_ctrl.sig_len;
  if (length > 250) return;

  portENTER_CRITICAL(&s_monitorMux);
  s_ghostTracker.observe(packet->payload, length,
                         static_cast<uint8_t>(packet->rx_ctrl.channel),
                         static_cast<int8_t>(packet->rx_ctrl.rssi), millis());
  portEXIT_CRITICAL(&s_monitorMux);
}

static void rfActivityCallback(void* buffer, wifi_promiscuous_pkt_type_t type) {
  if (!s_rfEnabled || type != WIFI_PKT_MGMT || !buffer) return;
  const wifi_promiscuous_pkt_t* packet =
      static_cast<const wifi_promiscuous_pkt_t*>(buffer);
  if (packet->rx_ctrl.sig_len < 2 || packet->rx_ctrl.sig_len > 250) return;

  // Deliberately aggregate only: no addresses, SSIDs, packet contents, or
  // per-device records are retained by the activity graph.
  portENTER_CRITICAL(&s_monitorMux);
  if (s_rfFrameCount != UINT32_MAX) ++s_rfFrameCount;
  s_rfRssiSum += packet->rx_ctrl.rssi;
  s_rfLastRssi = static_cast<int8_t>(packet->rx_ctrl.rssi);
  s_rfLastChannel = static_cast<uint8_t>(packet->rx_ctrl.channel);
  portEXIT_CRITICAL(&s_monitorMux);
}

static bool startPassiveCapture(void (*callback)(void*, wifi_promiscuous_pkt_type_t)) {
  pauseBackgroundRadioTasks();
  if (!ensurePassiveWifi()) return false;
  if (esp_wifi_set_promiscuous_rx_cb(callback) != ESP_OK) return false;
  return esp_wifi_set_promiscuous(true) == ESP_OK;
}

static void stopPassiveCapture() {
  s_ghostEnabled = false;
  s_rfEnabled = false;
  esp_wifi_set_promiscuous(false);
  // Leave the Wi-Fi driver initialised but with capture disabled. The standard
  // app Wi-Fi scanner can reconfigure it when the user opens that tool.
}

static void drawGhostScreen(const wifi_ghost::Snapshot& s, bool paused) {
  featureClearContent(TFT_BLACK);
  drawStatusBar(currentBatteryVoltage, true);
  tft.setTextFont(2);
  tft.setTextSize(1);
  tft.setTextColor(FEATURE_TEXT, TFT_BLACK);
  tft.setCursor(6, 30);
  tft.print("Ghost Detector");

  tft.setTextFont(1);
  tft.setTextColor(UI_TEXT, TFT_BLACK);
  tft.setCursor(6, 58);
  tft.printf("%s  2.4 GHz ch %u", paused ? "Paused" : "Passive scan",
             static_cast<unsigned>(s_ghostChannel));
  tft.setCursor(6, 78);
  tft.printf("Beacons: %lu   Probe responses: %lu",
             static_cast<unsigned long>(s.beaconFrames),
             static_cast<unsigned long>(s.probeResponseFrames));
  tft.setCursor(6, 96);
  tft.printf("Hidden SSID APs: %u", static_cast<unsigned>(s.hiddenApCount));
  tft.setCursor(6, 114);
  tft.printf("Probe requests: %lu (aggregate only)",
             static_cast<unsigned long>(s.probeRequestFrames));
  tft.setCursor(6, 132);
  tft.printf("Short-lived candidates: %u",
             static_cast<unsigned>(s.transientCandidates));
  tft.setCursor(6, 150);
  tft.printf("Tracked AP observations: %u/8",
             static_cast<unsigned>(s.trackedApCount));
  tft.setCursor(6, 168);
  tft.printf("Last signal: %d dBm  ch %u",
             static_cast<int>(s.lastRssi), static_cast<unsigned>(s.lastChannel));
  tft.setTextColor(UI_DIM_TEXT, TFT_BLACK);
  tft.setCursor(6, 194);
  tft.print("No MAC addresses or SSIDs are saved.");
  tft.setCursor(6, 210);
  tft.print("Candidates are not proof of a rogue AP.");
  tft.setCursor(6, 226);
  tft.print("Probe requests come from client devices.");
  setTouchNavLabels("Exit", nullptr, paused ? "Resume" : "Pause", nullptr, "Hop");
  redrawTouchButtonBar();
}

static void drawRfActivityScreen(bool paused, uint32_t frames,
                                 int8_t averageRssi, int8_t lastRssi,
                                 uint8_t lastChannel) {
  featureClearContent(TFT_BLACK);
  drawStatusBar(currentBatteryVoltage, true);
  tft.setTextFont(2);
  tft.setTextSize(1);
  tft.setTextColor(FEATURE_TEXT, TFT_BLACK);
  tft.setCursor(6, 30);
  tft.print("RF Activity Monitor");

  tft.setTextFont(1);
  tft.setTextColor(UI_TEXT, TFT_BLACK);
  tft.setCursor(6, 58);
  tft.printf("%s  aggregate 2.4 GHz traffic", paused ? "Paused" : "Monitoring");
  tft.setCursor(6, 76);
  tft.printf("Frames / 0.5s: %lu", static_cast<unsigned long>(frames));
  tft.setCursor(132, 76);
  tft.printf("Avg RSSI: %d dBm", static_cast<int>(averageRssi));
  tft.setCursor(6, 92);
  tft.printf("Last: %d dBm  channel %u", static_cast<int>(lastRssi),
             static_cast<unsigned>(lastChannel));

  const int left = 8;
  const int top = 102;
  const int width = 224;
  const int height = 98;
  const int base = top + height;
  tft.drawRect(left, top, width, height, UI_LINE);
  tft.drawFastHLine(left + 1, base - 1, width - 2, UI_LINE);
  tft.drawFastHLine(left + 1, top + height / 2, width - 2, UI_LINE);

  for (int i = 0; i < 48; ++i) {
    const int index = (s_rfSampleHead + i) % 48;
    const int signal = static_cast<int>(s_rfSamples[index]);
    const int barHeight = signal > 100 ? 95 : signal;
    const int x = left + 2 + i * 4;
    const int y = base - 2 - barHeight;
    if (barHeight > 0) {
      tft.drawFastVLine(x, y, barHeight, UI_ICON);
    }
  }

  tft.setTextColor(UI_DIM_TEXT, TFT_BLACK);
  tft.setCursor(6, 214);
  tft.print("RSSI / frame-rate variation across channels.");
  tft.setCursor(6, 230);
  tft.print("Not a human detector or location estimate.");
  tft.setCursor(6, 246);
  tft.print("No device identifiers or packet contents stored.");
  setTouchNavLabels("Exit", nullptr, paused ? "Resume" : "Pause", nullptr, "Hop");
  redrawTouchButtonBar();
}

}  // namespace

namespace WifiExtra {

void ghostSetup() {
  drawPassiveHeader("Ghost Detector");
  s_ghostEnabled = false;
  s_ghostReady = false;
  s_ghostChannel = 1;
  s_ghostLastHopMs = millis();
  s_ghostLastDrawMs = 0;
  portENTER_CRITICAL(&s_monitorMux);
  s_ghostTracker.reset((static_cast<uint64_t>(esp_random()) << 32) | esp_random());
  portEXIT_CRITICAL(&s_monitorMux);

  if (!startPassiveCapture(ghostPromiscuousCallback)) {
    showFeatureUnavailable("Ghost Detector", "2.4 GHz Wi-Fi capture unavailable.");
    return;
  }
  s_ghostEnabled = true;
  s_ghostReady = true;
  esp_wifi_set_channel(s_ghostChannel, WIFI_SECOND_CHAN_NONE);
  setTouchNavLabels("Exit", nullptr, "Pause", nullptr, "Hop");
  redrawTouchButtonBar();
}

void ghostLoop() {
  updateStatusBar();
  maintainTouchNavBar();
  if (!s_ghostReady || feature_exit_requested) return;
  if (isButtonPressedEdge(BTN_LEFT)) {
    feature_exit_requested = true;
    return;
  }
  if (isButtonPressedEdge(BTN_SELECT)) {
    s_ghostEnabled = !s_ghostEnabled;
    esp_wifi_set_promiscuous(s_ghostEnabled);
  }
  if (isButtonPressedEdge(BTN_RIGHT) && s_ghostEnabled) {
    s_ghostChannel = (s_ghostChannel >= 13) ? 1 : static_cast<uint8_t>(s_ghostChannel + 1);
    esp_wifi_set_promiscuous(false);
    esp_wifi_set_channel(s_ghostChannel, WIFI_SECOND_CHAN_NONE);
    esp_wifi_set_promiscuous(true);
    s_ghostLastHopMs = millis();
  }
  const uint32_t now = millis();
  if (s_ghostEnabled && now - s_ghostLastHopMs >= 280) {
    s_ghostChannel = (s_ghostChannel >= 13) ? 1 : static_cast<uint8_t>(s_ghostChannel + 1);
    esp_wifi_set_promiscuous(false);
    esp_wifi_set_channel(s_ghostChannel, WIFI_SECOND_CHAN_NONE);
    esp_wifi_set_promiscuous(true);
    s_ghostLastHopMs = now;
  }
  if (now - s_ghostLastDrawMs >= 500) {
    wifi_ghost::Snapshot snapshot{};
    portENTER_CRITICAL(&s_monitorMux);
    snapshot = s_ghostTracker.snapshot(now);
    portEXIT_CRITICAL(&s_monitorMux);
    drawGhostScreen(snapshot, !s_ghostEnabled);
    s_ghostLastDrawMs = now;
  }
  delay(10);
}

void ghostExit() {
  stopPassiveCapture();
  s_ghostReady = false;
}

void rfActivitySetup() {
  drawPassiveHeader("RF Activity Monitor");
  s_rfEnabled = false;
  s_rfReady = false;
  s_rfChannel = 1;
  s_rfLastHopMs = millis();
  s_rfLastSampleMs = millis();
  s_rfLastDrawMs = 0;
  s_rfSampleHead = 0;
  memset(s_rfSamples, 0, sizeof(s_rfSamples));
  portENTER_CRITICAL(&s_monitorMux);
  s_rfFrameCount = 0;
  s_rfRssiSum = 0;
  s_rfLastRssi = -127;
  s_rfLastChannel = 0;
  portEXIT_CRITICAL(&s_monitorMux);

  if (!startPassiveCapture(rfActivityCallback)) {
    showFeatureUnavailable("RF Activity Monitor", "2.4 GHz Wi-Fi capture unavailable.");
    return;
  }
  s_rfEnabled = true;
  s_rfReady = true;
  esp_wifi_set_channel(s_rfChannel, WIFI_SECOND_CHAN_NONE);
  setTouchNavLabels("Exit", nullptr, "Pause", nullptr, "Hop");
  redrawTouchButtonBar();
}

void rfActivityLoop() {
  updateStatusBar();
  maintainTouchNavBar();
  if (!s_rfReady || feature_exit_requested) return;
  if (isButtonPressedEdge(BTN_LEFT)) {
    feature_exit_requested = true;
    return;
  }
  if (isButtonPressedEdge(BTN_SELECT)) {
    s_rfEnabled = !s_rfEnabled;
    esp_wifi_set_promiscuous(s_rfEnabled);
  }
  if (isButtonPressedEdge(BTN_RIGHT) && s_rfEnabled) {
    s_rfChannel = (s_rfChannel >= 13) ? 1 : static_cast<uint8_t>(s_rfChannel + 1);
    esp_wifi_set_promiscuous(false);
    esp_wifi_set_channel(s_rfChannel, WIFI_SECOND_CHAN_NONE);
    esp_wifi_set_promiscuous(true);
    s_rfLastHopMs = millis();
  }
  const uint32_t now = millis();
  if (s_rfEnabled && now - s_rfLastHopMs >= 280) {
    s_rfChannel = (s_rfChannel >= 13) ? 1 : static_cast<uint8_t>(s_rfChannel + 1);
    esp_wifi_set_promiscuous(false);
    esp_wifi_set_channel(s_rfChannel, WIFI_SECOND_CHAN_NONE);
    esp_wifi_set_promiscuous(true);
    s_rfLastHopMs = now;
  }
  if (now - s_rfLastSampleMs >= 500) {
    uint32_t frames = 0;
    int32_t rssiSum = 0;
    portENTER_CRITICAL(&s_monitorMux);
    frames = s_rfFrameCount;
    rssiSum = s_rfRssiSum;
    s_rfFrameCount = 0;
    s_rfRssiSum = 0;
    portEXIT_CRITICAL(&s_monitorMux);

    s_rfLastRate = frames;
    s_rfAverageRssi = frames ? static_cast<int8_t>(rssiSum / static_cast<int32_t>(frames)) : -127;
    // Map RSSI (-100..-20 dBm) to a 0..96 pixel plot. This is an activity
    // visual only; it cannot infer people, distance, or a physical location.
    int level = (s_rfAverageRssi <= -100) ? 0 :
                s_rfAverageRssi >= -20 ? 96 :
                (static_cast<int>(s_rfAverageRssi) + 100) * 96 / 80;
    s_rfSamples[s_rfSampleHead] = static_cast<uint8_t>(level);
    s_rfSampleHead = static_cast<uint8_t>((s_rfSampleHead + 1) % 48);
    s_rfLastSampleMs = now;
  }
  if (now - s_rfLastDrawMs >= 500) {
    int8_t lastRssi;
    uint8_t lastChannel;
    portENTER_CRITICAL(&s_monitorMux);
    lastRssi = s_rfLastRssi;
    lastChannel = s_rfLastChannel;
    portEXIT_CRITICAL(&s_monitorMux);
    drawRfActivityScreen(!s_rfEnabled, s_rfLastRate, s_rfAverageRssi,
                         lastRssi, lastChannel);
    s_rfLastDrawMs = now;
  }
  delay(10);
}

void rfActivityExit() {
  stopPassiveCapture();
  s_rfReady = false;
}

}  // namespace WifiExtra
