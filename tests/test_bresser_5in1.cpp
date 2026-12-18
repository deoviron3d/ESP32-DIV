#include <cassert>
#include <cmath>
#include <cstdint>
#include "../ESP32-DIV/Bresser5In1Decoder.h"

int main() {
  // Published upstream sample (WeatherSensorDecoders.cpp).
  const uint8_t sample[26] = {
    0xEA,0xEC,0x7F,0xEB,0x5F,0xEE,0xEF,0xFA,0xFE,0x76,0xBB,0xFA,0xFF,
    0x15,0x13,0x80,0x14,0xA0,0x11,0x10,0x05,0x01,0x89,0x44,0x05,0x00
  };
  bresser5in1::Reading r{};
  assert(bresser5in1::decode(sample, sizeof(sample), r) == bresser5in1::OK);
  assert(r.sensorId == 0x13);
  assert(r.sensorType == 0x00);
  assert(!r.startup); // sample's startup flag bit is set
  assert(r.batteryOk);
  assert(r.temperatureOk && std::fabs(r.temperatureC - 10.5f) < 0.01f);
  assert(r.humidityOk && r.humidityPercent == 89);
  assert(r.windOk && std::fabs(r.windDirectionDeg - 225.0f) < 0.01f);
  assert(std::fabs(r.windGustMps - 2.0f) < 0.01f);
  assert(std::fabs(r.windAverageMps - 1.1f) < 0.01f);
  assert(std::fabs(r.rainMm - 54.4f) < 0.01f);

  uint8_t bad[26];
  for (int i=0;i<26;++i) bad[i]=sample[i];
  bad[0] ^= 0x01;
  assert(bresser5in1::decode(bad, sizeof(bad), r) == bresser5in1::PARITY_ERROR);

  for (int i=0;i<26;++i) bad[i]=sample[i];
  bad[13] ^= 0x01;
  bad[0] ^= 0x01; // Preserve inverse-byte parity while breaking bit-count checksum.
  assert(bresser5in1::decode(bad, sizeof(bad), r) == bresser5in1::CHECKSUM_ERROR);

  assert(bresser5in1::decode(sample, 25, r) == bresser5in1::INVALID);

  // Negative-temperature flag is carried in the low nibble of byte 25.
  for (int i=0;i<26;++i) bad[i]=sample[i];
  bad[25] = 0x01;
  bad[13] = 0;
  for (int i=14;i<26;++i) {
    uint8_t v=bad[i]; while(v){bad[13]+=v&1u;v>>=1;}
  }
  // Preserve the inverse redundancy after editing the data half.
  for (int i=0;i<13;++i) bad[i]=static_cast<uint8_t>(bad[i+13]^0xff);
  assert(bresser5in1::decode(bad, sizeof(bad), r) == bresser5in1::OK);
  assert(std::fabs(r.temperatureC + 10.5f) < 0.01f);
  return 0;
}
