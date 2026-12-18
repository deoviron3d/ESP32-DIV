# Passive Wi-Fi monitoring and RF activity screens

## Ghost Detector

The Ghost Detector passively listens to 2.4 GHz 802.11 management frames while channel-hopping across channels 1–13.

It reports:
- Beacon frames and probe responses (AP-side observations).
- Hidden-SSID beacon observations (zero-length SSID information element).
- Probe requests as an aggregate count only. Probe requests are sent by client devices; they are not access points.
- Short-lived AP candidates based on a small number of observations followed by a quiet period.

### Interpretation limits

This is a discovery aid, not a rogue-AP verdict. Channel hopping can miss frames. Legitimate APs can appear briefly, hide their SSID, or change channel. BSSID spoofing is possible. “Short-lived candidate” means only that a beacon source was seen a few times and then went quiet.

The tracker stores no raw MAC address, requested SSID, or beacon SSID. AP identity matching uses a salted, per-session hash held only in RAM; it is reset when the screen starts. Probe requests are counted without extracting or retaining their sender or SSID.

The ESP32 Wi-Fi radio is 2.4 GHz only. This screen does not inspect 5 GHz or 6 GHz networks.

## RF Activity Monitor

This is the safe alternative to the requested “Human Detector”. It displays an aggregate graph of management-frame RSSI observations while hopping 2.4 GHz channels. It stores no addresses, SSIDs, or payload data.

**It does not detect people, identify individuals, estimate human presence, or triangulate a location.** One receiver cannot triangulate a person from RSSI. RSSI varies with distance, antenna orientation, multipath reflections, walls, interference, transmit power, and channel hopping. A change in the graph is evidence only of a change in the RF environment.

## Controls

Both screens use the standard device controls:
- Left / Exit: close the screen.
- Select / Pause: pause or resume passive capture.
- Right / Hop: move to the next channel.
- While active, the screens also hop automatically through channels 1–13.

These modes are receive-only. They do not transmit, associate with access points, or probe client devices.

## Host test coverage

- Beacon and probe-request frame classification.
- Hidden SSID information-element handling.
- Malformed information-element rejection.
- Per-session salted AP tokens and aggregate-only probe request counters.
- Short-lived candidate heuristic.
