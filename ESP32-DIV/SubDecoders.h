#pragma once
#include <Arduino.h>

// Receive-only CC1101 decoders. TST-507 and European Bresser 5-in-1 have
// protocol-specific validation; other menu entries remain raw diagnostics.
namespace SubDecoders {
enum Kind { TPMS, WEATHER, METER, SENSORS, RELAY };
void setup(Kind k);
void loop();
void exit();
}
