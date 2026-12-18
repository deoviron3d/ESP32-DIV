#pragma once
#include <stddef.h>
#include <stdint.h>

// Privacy-preserving 802.11 management-frame observations.
// The tracker never stores source MACs, BSSIDs, or requested SSID strings.
// AP identities are represented only by a per-session salted hash in RAM.
namespace wifi_ghost {

static constexpr size_t kCapacity = 8;

struct Snapshot {
  uint32_t beaconFrames = 0;
  uint32_t probeResponseFrames = 0;
  uint32_t probeRequestFrames = 0;   // Aggregate count only; no client identity/SSID.
  uint16_t hiddenApCount = 0;
  uint16_t transientCandidates = 0; // Heuristic, not proof of a rogue AP.
  uint16_t trackedApCount = 0;
  uint16_t tableReplacements = 0;
  int8_t lastRssi = -127;
  uint8_t lastChannel = 0;
};

struct Entry {
  uint32_t sessionToken = 0; // Salted, session-only token; not the MAC address.
  uint32_t firstSeenMs = 0;
  uint32_t lastSeenMs = 0;
  uint16_t frames = 0;
  int8_t lastRssi = -127;
  uint8_t channel = 0;
  bool hiddenSsid = false;
  bool used = false;
};

class Tracker {
 public:
  void reset(uint64_t sessionSalt) {
    salt_ = sessionSalt ? static_cast<uint32_t>(sessionSalt ^ (sessionSalt >> 32)) : 0x9e3779b9UL;
    snapshot_ = Snapshot{};
    for (size_t i = 0; i < kCapacity; ++i) entries_[i] = Entry{};
  }

  // Returns true only for a recognised beacon, probe response, or probe request.
  // Probe requests are counted without reading or retaining their sender or SSID.
  bool observe(const uint8_t* frame, size_t len, uint8_t channel,
               int8_t rssi, uint32_t nowMs) {
    if (!frame || len < 2) return false;
    const uint8_t fc = frame[0];
    // Frame-control version is in bits 0..1 of byte 0. The ToDS/FromDS
    // flags are in byte 1; management frames must not set either flag.
    if ((fc & 0x03) != 0 || (fc & 0x0c) != 0 ||
        (frame[1] & 0x03) != 0 || len < 24) return false;
    const uint8_t subtype = fc & 0xf0;

    if (subtype == 0x40) { // Probe Request: client-originated discovery, not an AP.
      if (len < 24) return false; // 802.11 management header must be complete
      if (snapshot_.probeRequestFrames != UINT32_MAX) ++snapshot_.probeRequestFrames;
      snapshot_.lastRssi = rssi;
      snapshot_.lastChannel = channel;
      return true;
    }

    if (subtype != 0x80 && subtype != 0x50) return false; // Beacon / Probe Response
    if (len < 36) return false; // 24-byte header + 12-byte fixed beacon fields

    const uint8_t* bssid = frame + 16; // addr3 in beacon/probe response
    if ((bssid[0] & 1u) != 0) return false; // reject multicast/broadcast address

    bool ssidElementSeen = false;
    bool hidden = false;
    size_t pos = 36;
    while (pos + 2 <= len) {
      const uint8_t id = frame[pos++];
      const uint8_t ieLen = frame[pos++];
      if (ieLen > len - pos) return false; // malformed IE; don't classify it
      if (id == 0) {
        ssidElementSeen = true;
        hidden = (ieLen == 0);
      }
      pos += ieLen;
    }
    if (pos != len) return false;

    if (subtype == 0x80) {
      if (snapshot_.beaconFrames != UINT32_MAX) ++snapshot_.beaconFrames;
    } else {
      if (snapshot_.probeResponseFrames != UINT32_MAX) ++snapshot_.probeResponseFrames;
    }
    snapshot_.lastRssi = rssi;
    snapshot_.lastChannel = channel;

    const uint32_t token = hashAddress(bssid);
    Entry* entry = findOrAllocate(token, nowMs);
    if (!entry) return true;
    if (!entry->used) {
      entry->used = true;
      entry->sessionToken = token;
      entry->firstSeenMs = nowMs;
      entry->frames = 0;
    }
    if (entry->frames != UINT16_MAX) ++entry->frames;
    entry->lastSeenMs = nowMs;
    entry->lastRssi = rssi;
    entry->channel = channel;
    entry->hiddenSsid = entry->hiddenSsid || (ssidElementSeen && hidden);
    return true;
  }

  Snapshot snapshot(uint32_t nowMs) const {
    Snapshot out = snapshot_;
    out.hiddenApCount = 0;
    out.transientCandidates = 0;
    out.trackedApCount = 0;
    for (size_t i = 0; i < kCapacity; ++i) {
      const Entry& e = entries_[i];
      if (!e.used) continue;
      ++out.trackedApCount;
      if (e.hiddenSsid) ++out.hiddenApCount;
      const uint32_t silentMs = nowMs - e.lastSeenMs;
      // Channel hopping means occasional missed beacons are expected. Require
      // a long quiet period, at most two sightings, and a short observation
      // span before flagging a candidate; this remains a weak heuristic.
      const uint32_t observedSpanMs = e.lastSeenMs - e.firstSeenMs;
      if (silentMs >= 5000u && e.frames <= 2u && observedSpanMs <= 1500u)
        ++out.transientCandidates;
    }
    return out;
  }

  const Entry* entry(size_t index) const {
    return index < kCapacity && entries_[index].used ? &entries_[index] : nullptr;
  }

 private:
  uint32_t salt_ = 0;
  Snapshot snapshot_{};
  Entry entries_[kCapacity]{};

  uint32_t hashAddress(const uint8_t* bssid) const {
    // FNV-1a 32-bit with a random per-session seed. No raw hardware address
    // leaves this function, and tokens are never persisted or logged.
    uint32_t h = 2166136261UL ^ salt_;
    for (size_t i = 0; i < 6; ++i) {
      h ^= bssid[i];
      h *= 16777619UL;
    }
    h ^= salt_ >> 13;
    h *= 16777619UL;
    return h;
  }

  Entry* findOrAllocate(uint32_t token, uint32_t nowMs) {
    Entry* freeEntry = nullptr;
    Entry* oldest = nullptr;
    for (size_t i = 0; i < kCapacity; ++i) {
      Entry& e = entries_[i];
      if (e.used && e.sessionToken == token) return &e;
      if (!e.used && !freeEntry) freeEntry = &e;
      if (e.used && (!oldest || (uint32_t)(nowMs - e.lastSeenMs) >
                                  (uint32_t)(nowMs - oldest->lastSeenMs))) {
        oldest = &e;
      }
    }
    if (freeEntry) return freeEntry;
    if (oldest) {
      if (snapshot_.tableReplacements != UINT16_MAX) ++snapshot_.tableReplacements;
      *oldest = Entry{};
      return oldest;
    }
    return nullptr;
  }
};

}  // namespace wifi_ghost
