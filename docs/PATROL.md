# Patrol Scan

**Menu:** More → Patrol Scan.

Patrol Scan passively compares nearby Wi-Fi SSID text, BSSID OUI prefixes, and BLE advertisement names against the built-in signature list. It does not associate with access points, send Wi-Fi probe requests, or connect to BLE devices. Wi-Fi scan mode is explicitly passive; BLE active scanning is disabled.

A match is a weak identifier clue only. Names and OUIs are reused, spoofed, or unrelated to the equipment shown by a label. A match is not evidence that a particular agency, person, or vehicle is present. The screen keeps a short in-memory label/RSSI summary and does not persist BSSIDs or BLE addresses. Alert threshold and mute preference are saved in Preferences.

Controls: Up/Down adjust the local score threshold, Select toggles mute, and Left exits. The score is a short-lived heuristic—not a probability or a distance estimate. LED/buzzer behavior depends on the board's configured pins. Test reception and control behavior on the intended board; CI only validates compilation and host-side logic.
