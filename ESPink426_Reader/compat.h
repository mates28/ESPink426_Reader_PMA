// ============================================================================
//  compat.h  -  Rozdily mezi verzemi Arduino core pro ESP32 (3.x a 4.x)
// ----------------------------------------------------------------------------
//  Arduino core 4.x stoji na ESP-IDF 6, kde je esp_sleep_get_wakeup_cause()
//  oznacena jako zastarala (nahradou je bitova maska
//  esp_sleep_get_wakeup_causes()). V core 3.x nova funkce neexistuje.
//  Stara funkce ale v obou verzich funguje a pro nas staci - budime se
//  vzdy jen jednim zdrojem (casovac nebo tlacitko). Varovani o zastaralosti
//  proto jen ztisime, at preklad zustane cisty v Arduino IDE i PlatformIO.
// ============================================================================
#pragma once
#include "esp_sleep.h"

inline esp_sleep_wakeup_cause_t rdrWakeCause() {
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
  return esp_sleep_get_wakeup_cause();
#pragma GCC diagnostic pop
}
