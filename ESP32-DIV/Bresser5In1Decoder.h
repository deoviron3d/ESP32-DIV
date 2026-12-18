#pragma once
#include <stddef.h>
#include <stdint.h>

// Hardware-independent Bresser 5-in-1 payload decoder.
// Derived from Matthias Prinke's BresserWeatherSensorReceiver (MIT).
// Upstream: https://github.com/matthias-bs/BresserWeatherSensorReceiver
// License notice is preserved in third_party/BresserWeatherSensorReceiver/LICENSE.
namespace bresser5in1 {

enum Status : uint8_t { INVALID = 0, PARITY_ERROR, CHECKSUM_ERROR, OK };

struct Reading {
  uint8_t sensorId = 0;
  uint8_t sensorType = 0;
  bool startup = false;
  bool batteryOk = false;
  bool temperatureOk = false;
  bool humidityOk = false;
  bool windOk = false;
  bool rainOk = false;
  float temperatureC = 0.0f;
  uint8_t humidityPercent = 0;
  float windDirectionDeg = 0.0f;
  float windGustMps = 0.0f;
  float windAverageMps = 0.0f;
  float rainMm = 0.0f;
};

inline bool isBcdDigit(uint8_t digit) { return digit <= 9; }

inline Status decode(const uint8_t* msg, size_t size, Reading& out) {
  if (!msg || size != 26) return INVALID;

  // Each of the first 13 bytes is the bitwise inverse of its partner.
  for (size_t i = 0; i < 13; ++i) {
    if (static_cast<uint8_t>(msg[i] ^ msg[i + 13]) != 0xff) return PARITY_ERROR;
  }

  // The first byte of the second half is the population count of the remaining
  // 12 payload bytes (matches the upstream decoder).
  uint8_t bitsSet = 0;
  for (size_t i = 14; i < 26; ++i) {
    uint8_t value = msg[i];
    while (value) {
      bitsSet = static_cast<uint8_t>(bitsSet + (value & 1u));
      value >>= 1;
    }
  }
  if (bitsSet != msg[13]) return CHECKSUM_ERROR;

  Reading r{};
  r.sensorId = msg[14];
  r.sensorType = msg[15] & 0x7f;
  r.startup = (msg[15] & 0x80u) == 0;
  r.batteryOk = (msg[25] & 0x80u) == 0;

  const uint8_t tempOnes = msg[20] & 0x0f;
  const uint8_t tempTens = (msg[20] >> 4) & 0x0f;
  const uint8_t tempHundreds = msg[21] & 0x0f;
  r.temperatureOk = isBcdDigit(tempOnes) && isBcdDigit(tempTens) &&
                    isBcdDigit(tempHundreds);
  if (r.temperatureOk) {
    int tempRaw = tempOnes + tempTens * 10 + tempHundreds * 100;
    if (msg[25] & 0x0f) tempRaw = -tempRaw;
    r.temperatureC = static_cast<float>(tempRaw) * 0.1f;
  }

  const uint8_t humidityOnes = msg[22] & 0x0f;
  const uint8_t humidityTens = (msg[22] >> 4) & 0x0f;
  r.humidityOk = isBcdDigit(humidityOnes) && isBcdDigit(humidityTens);
  if (r.humidityOk) r.humidityPercent = humidityOnes + humidityTens * 10;

  const int directionRaw = ((msg[17] >> 4) & 0x0f) * 225;
  const int gustRaw = ((msg[17] & 0x0f) << 8) | msg[16];
  const int windRaw = (msg[18] & 0x0f) + ((msg[18] >> 4) & 0x0f) * 10 +
                      (msg[19] & 0x0f) * 100;
  r.windDirectionDeg = static_cast<float>(directionRaw) * 0.1f;
  r.windGustMps = static_cast<float>(gustRaw) * 0.1f;
  r.windAverageMps = static_cast<float>(windRaw) * 0.1f;

  const int rainRaw = (msg[23] & 0x0f) + ((msg[23] >> 4) & 0x0f) * 10 +
                      (msg[24] & 0x0f) * 100 + ((msg[24] >> 4) & 0x0f) * 1000;
  r.rainMm = static_cast<float>(rainRaw) * 0.1f;

  // The Professional Rain Gauge reports type 0x39, 0x3A, or 0x3B.
  if (r.sensorType >= 0x39 && r.sensorType <= 0x3b) {
    r.rainMm *= 2.5f;
    r.humidityOk = false;
    r.windOk = false;
  } else {
    r.windOk = true;
  }
  r.rainOk = true;
  out = r;
  return OK;
}

}  // namespace bresser5in1
