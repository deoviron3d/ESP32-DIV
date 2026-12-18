# Bresser 5-in-1 decoder port

Source: https://github.com/matthias-bs/BresserWeatherSensorReceiver  
Upstream revision: \`a1ac8808ffbe614dc0749aa1853678c9dd465aeb\`  
License: MIT; see \`LICENSE\`.

This project contains a small hardware-independent port of the upstream Bresser 5-in-1 payload validation and field decoding. It checks the 13-byte inverse redundancy and payload population-count checksum, then decodes sensor ID, temperature, humidity, wind and rainfall.

The port deliberately does not copy the upstream RadioLib driver wrapper. ESP32-DIV uses the ELECHOUSE CC1101 driver; radio setup is configured locally for the Bresser 868.3 MHz 2-FSK profile.

Supported profile:
- 868.300 MHz
- 2-FSK, nominal 8.21 kbaud
- 57.136 kHz deviation
- 270 kHz RX bandwidth
- 26-byte fixed payload
- software parity/checksum validation

The decoder is covered by host tests using the sample packet published in the upstream source; assertions check the documented temperature, humidity, wind direction, gust, mean wind speed and rainfall fields, plus parity/checksum rejection and negative-temperature handling. Actual reception still depends on a compatible Bresser 5-in-1 sensor, correct CC1101 wiring and RF performance. It has not been validated on physical ESP32-DIV hardware.

The current implementation does not claim support for every Bresser 5-in-1/6-in-1/7-in-1 sensor family.
