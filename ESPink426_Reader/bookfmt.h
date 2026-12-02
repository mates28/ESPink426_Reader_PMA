// ============================================================================
//  bookfmt.h  -  Rozsireni formatu .book o obrazky
// ----------------------------------------------------------------------------
//  Textova cast zustava beze zmeny (UTF-8, jeden radek = jeden odstavec,
//  prefixy T: A: C: H:). Pribyva:
//
//    I:<offset> <sirka> <vyska>
//        Obrazek na samostatnem radku. offset = poloha dat obrazku od
//        zacatku BLOKU OBRAZKU (ne od zacatku souboru), rozmery v pixelech.
//        Rozmery jsou primo v radku, aby strankovani nemuselo sahat do dat.
//
//  Za textem nasleduje BLOK OBRAZKU a na uplnem konci souboru PATICKA:
//
//    [ text .book ... \n ][ data obrazku ][ "RDRIMG01" | u32 textEnd | u32 blobLen ]
//                                          8 B          4 B LE        4 B LE
//
//  textEnd = kde konci text a zacina blok obrazku (= delka textove casti).
//  Kazdy obrazek je 1 bit na pixel, radky po (sirka+7)/8 bajtech, nejvyssi
//  bit vlevo, 1 = cerna. To je presne tvar, ktery bere drawBitmap().
//  Obrazky jsou uz zmensene a rozptylene (dithering) - ctecka je jen kresli.
//
//  Soubor BEZ paticky je obycejny .book jako dosud. Radek "I:" se bere
//  jako obrazek, jen kdyz soubor patcku ma a radek obsahuje tri cisla -
//  jinak je to bezny text (aby se neztratil odstavec, ktery nahodou
//  zacina "I:").
//
//  Proc vse v jednom souboru: nahravani pres portal, mazani, zpravy
//  ze serveru i prevod EPUB pracuji s jednim souborem a nic se neztrati.
// ============================================================================
#pragma once
#include <Arduino.h>
#include <SD.h>

#define RDR_IMG_MAGIC        "RDRIMG01"
#define RDR_IMG_FOOTER_LEN   16

// Nejvetsi rozmery obrazku. Odpovidaji textove plose pri cteni
// (480 - 2x22 px na sirku, 800 - 16 - 40 - 12 - rezerva na vysku).
// Stejna cisla pouziva tools/epub2book.py.
#define RDR_IMG_MAX_W        436
#define RDR_IMG_MAX_H        700
// Mensi obrazky (ozdoby, odrazky, mezery) se preskoci
#define RDR_IMG_MIN_SIDE     24

// Precte paticku. Vraci true, kdyz soubor obsahuje obrazky; textEnd je
// pak delka textove casti. Bez paticky je textEnd = velikost souboru.
// Pozici v souboru nemeni (vrati ji zpet).
inline bool rdrBookFooter(File &f, uint32_t &textEnd) {
  uint32_t size = f.size();
  textEnd = size;
  if (size < RDR_IMG_FOOTER_LEN) return false;
  uint32_t keep = f.position();
  uint8_t b[RDR_IMG_FOOTER_LEN];
  f.seek(size - RDR_IMG_FOOTER_LEN);
  bool ok = (f.read(b, RDR_IMG_FOOTER_LEN) == RDR_IMG_FOOTER_LEN) &&
            memcmp(b, RDR_IMG_MAGIC, 8) == 0;
  f.seek(keep);
  if (!ok) return false;
  uint32_t te = (uint32_t)b[8] | ((uint32_t)b[9] << 8) |
                ((uint32_t)b[10] << 16) | ((uint32_t)b[11] << 24);
  if (te == 0 || te > size - RDR_IMG_FOOTER_LEN) return false;
  textEnd = te;
  return true;
}

// Zapise paticku na konec otevreneho souboru (zapis za koncem dat).
inline bool rdrBookWriteFooter(File &f, uint32_t textEnd, uint32_t blobLen) {
  uint8_t b[RDR_IMG_FOOTER_LEN];
  memcpy(b, RDR_IMG_MAGIC, 8);
  for (int i = 0; i < 4; i++) {
    b[8 + i]  = (uint8_t)(textEnd >> (8 * i));
    b[12 + i] = (uint8_t)(blobLen >> (8 * i));
  }
  return f.write(b, RDR_IMG_FOOTER_LEN) == RDR_IMG_FOOTER_LEN;
}

// Rozbor radku "I:" (uz bez prefixu): "1234 436 300"
inline bool rdrParseImageLine(const String &t, uint32_t &off, int &w, int &h) {
  unsigned long o; int ww, hh;
  if (sscanf(t.c_str(), "%lu %d %d", &o, &ww, &hh) != 3) return false;
  if (ww <= 0 || hh <= 0 || ww > 2000 || hh > 4000) return false;
  off = (uint32_t)o; w = ww; h = hh;
  return true;
}

inline uint32_t rdrImageBytes(int w, int h) { return (uint32_t)((w + 7) / 8) * (uint32_t)h; }

// Pamet pro obrazek: s PSRAM tam, jinak bezna halda (stranka ma nejvys
// 480x800/8 = 48 kB, to se vejde i bez PSRAM).
inline uint8_t *rdrImgAlloc(size_t n) {
  if (psramFound()) {
    void *p = ps_malloc(n);
    if (p) return (uint8_t *)p;
  }
  return (uint8_t *)malloc(n);
}
