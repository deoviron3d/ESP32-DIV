# Patrol Scan

**Menu:** More → Patrol Scan.

Patrol Scan passively compares nearby Wi-Fi SSID text, BSSID OUI prefixes, and BLE advertisement names against the built-in signature list. With the board's optional radio modules present, it also samples CC1101 RSSI on 315, 433.92, 868.35, and 915 MHz, and checks selected nRF24 channels for carrier activity. These extra sweeps alternate between loop iterations. It does not associate with access points, send Wi-Fi probe requests, or connect to BLE devices. Wi-Fi scan mode is explicitly passive; BLE active scanning is disabled.

Built-in matching tables cover a wider set of equipment and fleet-related name fragments. Optional microSD extensions are read on entry from `/patrol/ssid.txt` and `/patrol/oui.txt`, up to 24 valid entries per file. Use one `label|needle` entry per line in `ssid.txt` and one `label|AABBCC` entry per line in `oui.txt`; blank lines and lines beginning with `#` are ignored. Labels are limited to 17 characters, SSID needles to 23 characters, and OUI values must be exactly six hexadecimal digits. These lists are local hints, not validated vendor registries.

A match is a weak identifier clue only. Names and OUIs are reused, spoofed, or unrelated to the equipment shown by a label. RF activity sweeps are coarse energy/carrier indicators: they do not decode packets, identify a transmitter, or prove that a particular device or service is nearby. A match is not evidence that a particular agency, person, or vehicle is present. The screen keeps a short in-memory label/RSSI summary and does not persist BSSIDs or BLE addresses. Alert threshold and mute preference are saved in Preferences. Wide-band scanning requires attached, correctly wired CC1101 and nRF24 modules; unavailable modules should be treated as unavailable, not as a negative detection.

Controls: Up/Down adjust the local score threshold, Select toggles mute, and Left exits. The score is a short-lived heuristic—not a probability or a distance estimate. LED/buzzer behavior depends on the board's configured pins. Test reception and control behavior on the intended board; CI only validates compilation and host-side logic.
