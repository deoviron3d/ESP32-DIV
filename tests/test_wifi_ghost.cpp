#include <cassert>
#include <cstdint>
#include <cstring>
#include "../ESP32-DIV/WifiGhost.h"

static size_t makeBeacon(uint8_t* out, const uint8_t* bssid, bool hidden) {
  memset(out, 0, 64);
  out[0] = 0x80; // beacon
  memcpy(out + 10, bssid, 6);
  memcpy(out + 16, bssid, 6);
  size_t n = 36;
  out[n++] = 0; // SSID element
  out[n++] = hidden ? 0 : 4;
  if (!hidden) { memcpy(out + n, "Test", 4); n += 4; }
  out[n++] = 1; out[n++] = 1; out[n++] = 0x82; // supported rates
  return n;
}

static size_t makeProbeRequest(uint8_t* out, const uint8_t* station) {
  memset(out, 0, 64);
  out[0] = 0x40; // probe request
  memcpy(out + 10, station, 6);
  out[24] = 0; out[25] = 6; memcpy(out + 26, "Secret", 6);
  return 32;
}

int main() {
  const uint8_t ap[6] = {0x02,1,2,3,4,5};
  const uint8_t station[6] = {0x02,9,8,7,6,5};
  uint8_t frame[64]{};

  wifi_ghost::Tracker a, b;
  a.reset(0x12345678ULL);
  b.reset(0x87654321ULL);

  size_t n = makeBeacon(frame, ap, true);
  assert(a.observe(frame, n, 6, -51, 1000));
  n = makeBeacon(frame, ap, true);
  assert(a.observe(frame, n, 6, -49, 2000));
  auto s = a.snapshot(2500);
  assert(s.beaconFrames == 2 && s.hiddenApCount == 1 && s.trackedApCount == 1);
  assert(s.probeRequestFrames == 0);

  // A repeatedly observed AP should not be marked transient merely because
  // channel hopping creates a gap between beacon sightings.
  n = makeBeacon(frame, ap, true);
  assert(a.observe(frame, n, 6, -50, 3000));
  n = makeBeacon(frame, ap, true);
  assert(a.observe(frame, n, 6, -52, 4000));
  n = makeProbeRequest(frame, station);
  assert(!a.observe(frame, 23, 11, -63, 5000));
  assert(a.observe(frame, n, 11, -63, 5000));
  s = a.snapshot(5000);
  assert(s.probeRequestFrames == 1 && s.beaconFrames == 4);
  assert(a.snapshot(9000).transientCandidates == 0);
  assert(a.snapshot(7100).transientCandidates == 0);

  // A short-lived AP candidate needs both low observation count and a short
  // observation span; several sightings over a long span are not transient.
  const uint8_t ap3[6] = {0x02,3,4,5,6,7};
  n = makeBeacon(frame, ap3, false);
  assert(a.observe(frame, n, 1, -72, 6000));
  assert(a.snapshot(12001).transientCandidates == 1);
  n = makeBeacon(frame, ap3, false);
  assert(a.observe(frame, n, 1, -71, 8000));
  assert(a.snapshot(14001).transientCandidates == 0);

  const uint8_t ap2[6] = {0x02,2,3,4,5,6};
  n = makeBeacon(frame, ap2, false);
  assert(a.observe(frame, n, 1, -70, 10000));
  s = a.snapshot(16001);
  assert(s.trackedApCount == 3 && s.transientCandidates == 1);

  // Different session salts produce different tokens; no raw MAC is retained.
  assert(a.entry(0) && b.entry(0) == nullptr);
  const uint64_t tokenA = a.entry(0)->sessionToken;
  assert(tokenA != 0);
  assert(a.entry(0)->sessionToken != 0x020102030405ULL);

  // Truncated management headers, malformed IEs and non-management traffic
  // are rejected rather than counted.
  frame[0] = 0x40;
  assert(!a.observe(frame, 10, 1, -80, 17000));
  frame[0] = 0x08;
  assert(!a.observe(frame, n, 1, -80, 17000));
  frame[0] = 0x81; // non-zero protocol version
  assert(!a.observe(frame, n, 1, -80, 17000));
  frame[0] = 0x80;
  frame[36] = 0; frame[37] = 0xff;
  assert(!a.observe(frame, 38, 1, -80, 17000));
  return 0;
}
