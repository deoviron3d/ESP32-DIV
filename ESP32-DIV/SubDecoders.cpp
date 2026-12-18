#include "config.h"
#include "Cc1101Probe.h"
#include "SubDecoders.h"
#include "TST507Decoder.h"
#include "Bresser5In1Decoder.h"

#ifndef FEATURE_TEXT
#define FEATURE_TEXT ORANGE
#endif

namespace SubDecoders {
namespace {

Kind s_kind = TPMS;
const uint32_t kFreq[] = { 315000000, 433920000, 915000000 };
const uint8_t kFreqN = ARRAY_SIZE(kFreq);
uint8_t s_fi = 0;
bool s_run = false;
bool s_ready = false;
uint8_t s_overflows = 0;

static constexpr uint8_t kTst507PacketLength = 16;
static constexpr uint8_t kBresser5In1PacketLength = 26;

float selectedFrequencyMHz() {
  if (s_kind == TPMS) return 433.92f;
  if (s_kind == WEATHER) return 868.30f;
  return kFreq[s_fi] / 1000000.0f;
}

void drawFreq() {
  tft.fillRect(0, 60, tft.width(), 24, TFT_BLACK);
  tft.setTextFont(2);
  tft.setTextSize(1);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.setCursor(6, 64);
  tft.printf("%.2f MHz", selectedFrequencyMHz());
}

void show(const char* s, uint16_t color = TFT_GREEN) {
  tft.fillRect(0, 120, tft.width(), 48, TFT_BLACK);
  tft.setTextFont(2);
  tft.setTextSize(1);
  tft.setTextColor(color, TFT_BLACK);
  tft.setCursor(6, 124);
  tft.print(s);
}

void showTwoLines(const char* first, const char* second,
                  uint16_t color = TFT_GREEN) {
  tft.fillRect(0, 120, tft.width(), 48, TFT_BLACK);
  tft.setTextFont(2);
  tft.setTextSize(1);
  tft.setTextColor(color, TFT_BLACK);
  tft.setCursor(6, 122);
  tft.print(first);
  tft.setTextFont(1);
  tft.setCursor(6, 148);
  tft.print(second);
}

void updateNav() {
  const char* frequencyAction = (s_kind == TPMS || s_kind == WEATHER) ? nullptr : "Freq";
  setTouchNavLabels("Exit", nullptr, s_run ? "Stop" : "Start", nullptr,
                    frequencyAction);
  redrawTouchButtonBar();
}

bool initRadio() {
  reclaimSharedSpiBus();
  holdSdInactiveOnSharedSpi();
  if (!cc1101Probe()) return false;

  ELECHOUSE_cc1101.setSpiPin(CC1101_SCK, CC1101_MISO, CC1101_MOSI, CC1101_CS);
  ELECHOUSE_cc1101.setGDO(CC1101_GDO0, CC1101_GDO2);
  ELECHOUSE_cc1101.Init();
  ELECHOUSE_cc1101.setCCMode(1);

  if (s_kind == TPMS) {
    // TST-507 profile from cterwilliger/tst_tpms (MIT):
    // 433.92 MHz OOK, 19.2 kbaud, 50 kHz deviation, 125 kHz RX BW,
    // 16-byte fixed packet, 16/16 sync AA A9, hardware CRC off.
    ELECHOUSE_cc1101.setModulation(2); // ASK/OOK
    ELECHOUSE_cc1101.setMHZ(433.92f);
    ELECHOUSE_cc1101.setDRate(19.2f);
    ELECHOUSE_cc1101.setDeviation(50.0f);
    ELECHOUSE_cc1101.setRxBW(125.0f);
    ELECHOUSE_cc1101.setSyncWord(0xAA, 0xA9);
    ELECHOUSE_cc1101.setSyncMode(2);
    ELECHOUSE_cc1101.setCrc(false);
    ELECHOUSE_cc1101.setLengthConfig(0); // fixed length
    ELECHOUSE_cc1101.setPacketLength(kTst507PacketLength);
  } else if (s_kind == WEATHER) {
    // Bresser 5-in-1 profile from BresserWeatherSensorReceiver (MIT):
    // 868.300 MHz 2-FSK, 8.21 kbaud, 57.136 kHz deviation,
    // 270 kHz RX BW, AA 2D sync, 26-byte fixed payload.
    ELECHOUSE_cc1101.setModulation(0); // 2-FSK
    ELECHOUSE_cc1101.setMHZ(868.300f);
    ELECHOUSE_cc1101.setDRate(8.21f);
    ELECHOUSE_cc1101.setDeviation(57.136f);
    ELECHOUSE_cc1101.setRxBW(270.0f);
    ELECHOUSE_cc1101.setSyncWord(0xAA, 0x2D);
    ELECHOUSE_cc1101.setSyncMode(3); // 30/32-bit sync qualifier for AA preamble + 2D sync
    ELECHOUSE_cc1101.setCrc(false);
    ELECHOUSE_cc1101.setLengthConfig(0); // fixed length
    ELECHOUSE_cc1101.setPacketLength(kBresser5In1PacketLength);
  } else {
    // Generic channel sweep remains a raw receive/diagnostic mode. No
    // protocol-specific decoding is claimed for meter/contact/relay labels.
    ELECHOUSE_cc1101.setModulation(2);
    ELECHOUSE_cc1101.setMHZ(selectedFrequencyMHz());
    ELECHOUSE_cc1101.setCrc(false);
  }

  ELECHOUSE_cc1101.SetRx();
  return true;
}

void renderTst507(const uint8_t* packet) {
  TST507::Reading reading{};
  if (!TST507::decodeRawFrame(packet, reading)) {
    show("TST-507 packet rejected", UI_WARN);
    return;
  }
  char line1[48], line2[48];
  snprintf(line1, sizeof(line1), "ID %06lX  %.1f psi",
           static_cast<unsigned long>(reading.sensorId),
           static_cast<double>(reading.pressurePsi));
  snprintf(line2, sizeof(line2), "Temperature: %d C",
           static_cast<int>(reading.temperatureC));
  showTwoLines(line1, line2);
}

void renderBresser5In1(const uint8_t* packet) {
  bresser5in1::Reading reading{};
  const bresser5in1::Status status =
      bresser5in1::decode(packet, kBresser5In1PacketLength, reading);
  if (status != bresser5in1::OK) {
    show(status == bresser5in1::PARITY_ERROR ? "Bresser parity rejected" :
         status == bresser5in1::CHECKSUM_ERROR ? "Bresser checksum rejected" :
         "Bresser frame invalid", UI_WARN);
    return;
  }

  char line1[48], line2[48];
  if (reading.windOk) {
    snprintf(line1, sizeof(line1), "ID %02X  %.1fC  %u%%",
             reading.sensorId, static_cast<double>(reading.temperatureC),
             static_cast<unsigned>(reading.humidityPercent));
    snprintf(line2, sizeof(line2), "Wind %.1fm/s  Rain %.1fmm",
             static_cast<double>(reading.windAverageMps),
             static_cast<double>(reading.rainMm));
  } else {
    snprintf(line1, sizeof(line1), "Rain gauge ID %02X", reading.sensorId);
    snprintf(line2, sizeof(line2), "Rain total: %.1f mm",
             static_cast<double>(reading.rainMm));
  }
  showTwoLines(line1, line2);
}

}  // namespace

void setup(Kind k) {
  static const char* const kNames[] = {
      "TST-507 TPMS", "Bresser 5-in-1", "Smart Meter (raw)",
      "Contact Sensor (raw)", "Relay Monitor (raw)"};
  s_kind = k;
  s_fi = 0;
  s_run = false;
  s_ready = false;
  s_overflows = 0;

  pauseBackgroundRadioTasks();
  if (!initRadio()) {
    showFeatureUnavailable(kNames[s_kind], "CC1101 not found.");
    return;
  }
  s_ready = true;

  featureClearContent(TFT_BLACK);
  drawStatusBar(currentBatteryVoltage, true);
  tft.setTextFont(2);
  tft.setTextSize(1);
  tft.setTextColor(FEATURE_TEXT, TFT_BLACK);
  tft.setCursor(6, 30);
  tft.print(kNames[s_kind]);
  drawFreq();
  tft.setTextFont(1);
  tft.setTextColor(UI_DIM_TEXT, TFT_BLACK);
  tft.setCursor(6, 92);
  if (s_kind == TPMS) {
    tft.print("TST-507 OOK; checksum-verified");
  } else if (s_kind == WEATHER) {
    tft.print("Bresser 5-in-1; parity + checksum");
  } else {
    tft.print("Raw receive only; protocol unverified");
  }
  show("Idle - press Start", UI_DIM_TEXT);
  updateNav();
}

void loop() {
  updateStatusBar();
  maintainTouchNavBar();

  if (feature_exit_requested) return;
  if (isButtonPressedEdge(BTN_LEFT)) {
    feature_exit_requested = true;
    return;
  }
  if (!s_ready) {
    delay(15);
    return;
  }

  if (isButtonPressedEdge(BTN_RIGHT) && s_kind != TPMS && s_kind != WEATHER) {
    s_fi = (s_fi + 1) % kFreqN;
    ELECHOUSE_cc1101.setSidle();
    ELECHOUSE_cc1101.setMHZ(selectedFrequencyMHz());
    ELECHOUSE_cc1101.SetRx();
    drawFreq();
  }
  if (isButtonPressedEdge(BTN_SELECT)) {
    s_run = !s_run;
    updateNav();
    show(s_run ? "Listening..." : "Paused", s_run ? TFT_WHITE : UI_DIM_TEXT);
  }
  if (!s_run) {
    delay(15);
    return;
  }

  const uint8_t status = ELECHOUSE_cc1101.SpiReadStatus(CC1101_RXBYTES);
  if (status & 0x80) {
    if (++s_overflows >= 5) {
      s_run = false;
      s_ready = false;
      updateNav();
      show("RX FIFO fault", UI_WARN);
      return;
    }
    ELECHOUSE_cc1101.setSidle();
    ELECHOUSE_cc1101.SpiStrobe(CC1101_SFRX);
    ELECHOUSE_cc1101.SetRx();
    delay(5);
    return;
  }
  s_overflows = 0;
  const uint8_t available = status & 0x7F;
  const uint8_t required = s_kind == TPMS ? kTst507PacketLength :
                           s_kind == WEATHER ? kBresser5In1PacketLength : 0;
  if (required && available < required) {
    delay(5);
    return;
  }
  if (!available) {
    delay(10);
    return;
  }

  uint8_t buf[32] = {};
  uint8_t packetLength = required ? required : min(available, (uint8_t)sizeof(buf));
  if (packetLength > sizeof(buf)) packetLength = sizeof(buf);
  for (uint8_t i = 0; i < packetLength; ++i) {
    buf[i] = ELECHOUSE_cc1101.SpiReadReg(CC1101_RXFIFO);
  }

  switch (s_kind) {
    case TPMS:
      if (packetLength == kTst507PacketLength) renderTst507(buf);
      break;
    case WEATHER:
      if (packetLength == kBresser5In1PacketLength) renderBresser5In1(buf);
      break;
    default: {
      char message[48];
      snprintf(message, sizeof(message), "Raw frame: %u byte(s)",
               static_cast<unsigned>(packetLength));
      show(message, UI_DIM_TEXT);
      break;
    }
  }
  delay(5);
}

void exit() {
  s_run = false;
  if (s_ready) {
    ELECHOUSE_cc1101.setSidle();
    s_ready = false;
  }
  pinMode(CC1101_CS, OUTPUT);
  digitalWrite(CC1101_CS, HIGH);
  restoreSdAfterSharedSpi();
}

}  // namespace SubDecoders
