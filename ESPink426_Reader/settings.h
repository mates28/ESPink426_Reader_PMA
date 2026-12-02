// ============================================================================
//  settings.h  -  Nastaveni ctecky, ulozene v NVS
// ----------------------------------------------------------------------------
//  Proc NVS a ne SD: nastaveni se meni zridka (nekolikrat za zivot), takze
//  omezeny pocet zapisu do flash nevadi, a nastaveni musi byt k dispozici
//  i kdyz karta chybi nebo je vadna. Pozice cteni je naopak na SD, protoze
//  se zapisuje po kazde strance.
//
//  Klice v NVS (jmenny prostor "rdrset", max. 15 znaku na klic):
//    font, sleep            - zobrazeni
//    toff                   - korekce teploty SHT40 v desetinach C
//    nurl, ntok             - adresa a pristupovy klic serveru se zpravami
//    nauto, nhour, nmin     - automaticke stahovani zprav a jeho cas
//    nkeep                  - kolik dni zprav nechavat na karte
// ============================================================================
#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include "config.h"

struct RdrSettings {
  uint8_t  fontSize  = RDR_FONT_DEFAULT;   // 0 male, 1 stredni, 2 velke
  uint16_t sleepMin  = 5;                  // po kolika minutach necinnosti uspat

  // --- SHT40 ----------------------------------------------------------------
  int16_t  tempOffset = RDR_SHT_OFFSET_DEFAULT;   // desetiny C, napr. -25 = -2,5 C

  // --- Zpravy ---------------------------------------------------------------
  String   newsUrl;                        // napr. https://zpravy.example.cz/
  String   newsToken;                      // nepovinny klic (Authorization: Bearer)
  bool     newsAuto  = false;              // budit se casovacem a stahovat
  uint8_t  newsHour  = 6;
  uint8_t  newsMin   = 0;
  uint8_t  newsKeep  = 3;                  // dni na karte (1 = jen dnesni)

  void load() {
    Preferences pr;
    if (!pr.begin("rdrset", true)) return;
    fontSize   = pr.getUChar("font", RDR_FONT_DEFAULT);
    sleepMin   = pr.getUShort("sleep", 5);
    tempOffset = pr.getShort("toff", RDR_SHT_OFFSET_DEFAULT);
    newsUrl    = pr.getString("nurl", "");
    newsToken  = pr.getString("ntok", "");
    newsAuto   = pr.getBool("nauto", false);
    newsHour   = pr.getUChar("nhour", 6);
    newsMin    = pr.getUChar("nmin", 0);
    newsKeep   = pr.getUChar("nkeep", 3);
    pr.end();
    clamp();
  }

  void save() {
    clamp();
    Preferences pr;
    if (!pr.begin("rdrset", false)) return;
    pr.putUChar("font", fontSize);
    pr.putUShort("sleep", sleepMin);
    pr.putShort("toff", tempOffset);
    pr.putString("nurl", newsUrl);
    pr.putString("ntok", newsToken);
    pr.putBool("nauto", newsAuto);
    pr.putUChar("nhour", newsHour);
    pr.putUChar("nmin", newsMin);
    pr.putUChar("nkeep", newsKeep);
    pr.end();
  }

  // Timeout necinnosti v milisekundach
  uint32_t idleMs() const { return (uint32_t)sleepMin * 60UL * 1000UL; }

  const char *fontName() const {
    switch (fontSize) { case 0: return "Malé"; case 2: return "Velké"; default: return "Střední"; }
  }

  bool newsConfigured() const { return newsUrl.length() > 0; }

private:
  void clamp() {
    if (fontSize > 2) fontSize = 2;
    if (sleepMin < 1)  sleepMin = 1;
    if (sleepMin > 60) sleepMin = 60;
    if (tempOffset < -150) tempOffset = -150;   // +-15 C staci s rezervou
    if (tempOffset >  150) tempOffset =  150;
    if (newsHour > 23) newsHour = 6;
    if (newsMin  > 59) newsMin  = 0;
    if (newsKeep < 1)  newsKeep = 1;
    if (newsKeep > 30) newsKeep = 30;
    newsUrl.trim();
    newsToken.trim();
  }
};
