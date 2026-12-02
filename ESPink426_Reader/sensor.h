// ============================================================================
//  sensor.h  -  Teplota a vlhkost z osazeneho cidla SHT40 (I2C)
// ----------------------------------------------------------------------------
//  Cidlo je primo na desce, adresa 0x44, sbernice SDA 42 / SCL 2.
//  Napajeni jde ze spinane vetve GPIO47 (RDR_POWER_PIN), takze se smi
//  cist az po peripheralPower(true).
//
//  BEZ KNIHOVNY: SHT40 ma jednoduchy protokol (jeden prikaz, 6 bajtu
//  odpovedi s CRC), knihovna Adafruit/Sensirion by pridala zavislosti
//  a nic navic by neprinesla.
//
//  KDY SE MERI: pred kazdym prekreslenim stavoveho radku, ale nejvys jednou
//  za RDR_SHT_MIN_INTERVAL_MS. Mereni v rezimu vysoke presnosti trva 8,3 ms
//  a cidlo pri nem prakticky nehreje (0,4 mA).
//
//  KOREKCE TEPLOTY: elektronika v krabicce cidlo ohriva, takze ukazuje vic,
//  nez je v mistnosti. Offset (v desetinach C) se nastavuje ve webovem
//  portalu. Kdyz se opravi teplota, musi se prepocitat i RELATIVNI vlhkost:
//  vzduch u cidla je teplejsi, a proto "sussi", nez vzduch v mistnosti.
//  Absolutni mnozstvi vody je stejne, takze se RV prepocita pres pomer
//  nasycenych tlaku par (Magnusuv vzorec).
// ============================================================================
#pragma once
#include <Arduino.h>
#include <Wire.h>
#include <math.h>
#include "config.h"
#include "log.h"

struct RdrClimate {
  bool  valid  = false;    // posledni mereni se povedlo
  float rawT   = 0;        // namerena teplota bez korekce [C]
  float rawRH  = 0;        // namerena relativni vlhkost [%]
  float t      = 0;        // teplota po korekci [C]
  float rh     = 0;        // vlhkost prepoctena na opravenou teplotu [%]
};

static RdrClimate g_climate;
static bool       g_shtInit   = false;
static bool       g_shtFound  = false;
static uint32_t   g_shtLastMs = 0;
static bool       g_shtEverMeasured = false;

// CRC-8 podle datasheetu SHT4x: polynom 0x31, start 0xFF
static uint8_t rdrShtCrc(const uint8_t *d, int n) {
  uint8_t crc = 0xFF;
  for (int i = 0; i < n; i++) {
    crc ^= d[i];
    for (int b = 0; b < 8; b++)
      crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x31) : (uint8_t)(crc << 1);
  }
  return crc;
}

// Nasyceny tlak vodni pary [hPa], Magnusuv vzorec (presnost lepsi nez 0,5 %
// v rozsahu -45 az +60 C, pro nase ucely bohate staci).
static float rdrSatVapor(float tC) {
  return 6.112f * expf(17.62f * tC / (243.12f + tC));
}

inline void sensorBegin() {
  if (g_shtInit) return;
  // Wire.begin se stejnymi piny je opakovane bezpecne, ale stejne ho
  // volame jen jednou - po kazdem probuzeni z deep-sleepu bezi setup znovu.
  Wire.begin(RDR_I2C_SDA, RDR_I2C_SCL, RDR_I2C_HZ);
  Wire.setTimeOut(20);          // vadne cidlo nesmi zablokovat prekresleni
  Wire.beginTransmission(RDR_SHT_ADDR);
  g_shtFound = (Wire.endTransmission() == 0);
  g_shtInit = true;
  RDR_LOG("SHT40: %s", g_shtFound ? "nalezeno na 0x44" : "NENALEZENO");
}

// Jedno mereni. offsetTenths = korekce teploty v desetinach C (napr. -25).
// Vraci true, kdyz se mereni povedlo; vysledek je v g_climate.
inline bool sensorMeasure(int16_t offsetTenths) {
  sensorBegin();
  if (!g_shtFound) { g_climate.valid = false; return false; }

  Wire.beginTransmission(RDR_SHT_ADDR);
  Wire.write(0xFD);                       // high precision, bez ohrivace
  if (Wire.endTransmission() != 0) { g_climate.valid = false; return false; }
  delay(10);                              // max. doba mereni 8,3 ms

  uint8_t d[6];
  if (Wire.requestFrom((uint8_t)RDR_SHT_ADDR, (uint8_t)6) != 6) {
    g_climate.valid = false; return false;
  }
  for (int i = 0; i < 6; i++) d[i] = Wire.read();
  if (rdrShtCrc(d, 2) != d[2] || rdrShtCrc(d + 3, 2) != d[5]) {
    RDR_LOG("SHT40: chyba CRC");
    g_climate.valid = false; return false;
  }

  uint16_t rt = ((uint16_t)d[0] << 8) | d[1];
  uint16_t rh = ((uint16_t)d[3] << 8) | d[4];
  float t = -45.0f + 175.0f * (float)rt / 65535.0f;
  float h = -6.0f + 125.0f * (float)rh / 65535.0f;
  if (h < 0) h = 0;
  if (h > 100) h = 100;

  g_climate.rawT  = t;
  g_climate.rawRH = h;
  g_climate.t     = t + offsetTenths / 10.0f;
  // Prepocet RV na opravenou teplotu (absolutni vlhkost se nemeni)
  float hc = h * rdrSatVapor(t) / rdrSatVapor(g_climate.t);
  if (hc < 0) hc = 0;
  if (hc > 100) hc = 100;
  g_climate.rh    = hc;
  g_climate.valid = true;
  g_shtLastMs = millis();
  g_shtEverMeasured = true;
  return true;
}

// Zmeri, jen kdyz od posledniho mereni uplynulo RDR_SHT_MIN_INTERVAL_MS.
// Vola se pred prekreslenim - pri rychlem listovani se tak nemeri zbytecne.
inline void sensorRefresh(int16_t offsetTenths) {
  if (g_shtEverMeasured && g_climate.valid &&
      millis() - g_shtLastMs < RDR_SHT_MIN_INTERVAL_MS) {
    // Offset se mohl zmenit (portal) - prepocitat z posledni surove hodnoty
    g_climate.t = g_climate.rawT + offsetTenths / 10.0f;
    float hc = g_climate.rawRH * rdrSatVapor(g_climate.rawT) / rdrSatVapor(g_climate.t);
    g_climate.rh = constrain(hc, 0.0f, 100.0f);
    return;
  }
  sensorMeasure(offsetTenths);
}

// "21,4 °C" - ceska desetinna carka. Znak ° (U+00B0) font _te obsahuje.
inline String climateTempStr(const RdrClimate &c) {
  if (!c.valid) return "";
  int t10 = (int)lroundf(c.t * 10.0f);
  String s;
  if (t10 < 0) { s = "-"; t10 = -t10; }
  s += String(t10 / 10) + "," + String(t10 % 10) + " °C";
  return s;
}

inline String climateHumStr(const RdrClimate &c) {
  if (!c.valid) return "";
  return String((int)lroundf(c.rh)) + " %";
}
