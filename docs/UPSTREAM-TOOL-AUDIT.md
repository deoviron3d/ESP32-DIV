# SomloK tool audit and upstream ports

This audit compares SomloK's 93-name catalog with the current ESP32-DIV firmware. A matching menu label is not proof of feature parity; radio behavior still needs physical validation.

## Already present or substantially overlapping

- Wi-Fi scanning, packet monitoring, deauthentication detection, channel-count display, rogue-AP heuristics, ARP discovery and Fox Hunt.
- BLE scanning, passive device detection, beacon cloning and related BLE utilities.
- NRF24 scanning/analysis and existing 2.4 GHz tools.
- IR recording, saved profiles, limited Flipper raw IR import, macros, universal remote and candidate TV power codes.
- SubGHz frequency scanning, saved profiles, receive-only protocol decoders, and raw diagnostic capture.
- System information, settings, SD-backed storage and device utilities.

See `docs/FEATURE-PARITY-KILAZ.md` for the detailed caveats and current implementation notes.

## Imported and implemented receive-only gaps

| Capability | Public source | Current implementation | Validation status |
|---|---|---|---|
| TST-507 TPMS | [cterwilliger/tst_tpms](https://github.com/cterwilliger/tst_tpms) — MIT | TST-507 433.92 MHz OOK receive profile is connected to the CC1101 FIFO and the imported Manchester-I/checksum decoder. Displays the sensor ID, pressure and temperature. | Host decoder test exists; physical sensor reception not yet tested |
| Bresser 5-in-1 weather | [BresserWeatherSensorReceiver](https://github.com/matthias-bs/BresserWeatherSensorReceiver) — MIT | Bresser 5-in-1 payload validation and field parser, configured for the upstream European 868.300 MHz 2-FSK profile, 8.21 kbaud, 57.136 kHz deviation and 270 kHz RX bandwidth. | Host test uses the upstream published sample; physical reception not yet tested. This profile does not claim North American 915 MHz compatibility |
| Ghost Detector | Original receive-only implementation using ESP32 promiscuous management-frame observations | Reports hidden-SSID beacons, probe responses, aggregate probe-request counts and a short-lived AP heuristic. Raw MACs and SSID strings are not retained; AP identity uses a salted per-session RAM token. | Host parser tests added; hardware/channel-hop behavior not yet tested |
| RF Activity Monitor | Original receive-only aggregate RSSI graph | Shows management-frame RSSI variation and short-window frame counts across channels. No device identifiers or payloads are stored. | Firmware implementation added; hardware graph not yet tested |
| Remote ID receive decoding | [opendroneid/opendroneid-core-c](https://github.com/opendroneid/opendroneid-core-c) — Apache-2.0 | Existing host-tested Open Drone ID parser path. Scope remains limited to the documented beacon format. | Physical/hardware scope remains limited |

## Research candidates, not yet imported

| Capability | Source | Why it is not yet integrated |
|---|---|---|
| Broader TPMS protocol coverage | [alatekka/TPMS-RTL433](https://github.com/alatekka/TPMS-RTL433) — GPL-3.0 | GPL obligations and a larger protocol-by-protocol compatibility review are needed |
| Broad weather-station and smart-meter decoding | [rtl_433](https://github.com/merbanan/rtl_433) and [OpenMQTTGateway](https://github.com/1technophile/OpenMQTTGateway) | Decoder footprint, individual file licenses, modulation constraints and regional protocols need review |
| Flipper SubGHz file import | Flipper format documentation and licensed parser candidates | Needs an independent parser with format and license tests |

## Human detection limitation

A single ESP32 receiver cannot triangulate people from passive 802.11 RSSI. A signal-strength change can be caused by many non-human effects and does not identify a person. Therefore the project includes an **RF Activity Monitor**, not a “Human Detector”: it plots aggregate RF activity and explicitly does not infer people, identities or locations.

## Excluded from import

The SomloK catalog also names jamming, deauthentication, credential-capture/attack workflows, spoofing and brute-force functions. They are not part of this receive-only port plan. The project prioritizes passive observation, decoding, diagnostics and interoperability with the user's own devices.

## Import and validation rules

1. Verify the upstream repository, exact source file and license before copying code.
2. Preserve copyright and license notices.
3. Keep third-party code isolated until it has been adapted to the project's pinned Arduino ESP32 2.0.17 toolchain and board pin map.
4. Add host tests for pure parsers and build checks for firmware integration.
5. Mark radio features experimental until tested on the actual V1/V2/CYD hardware and supported peripheral.
