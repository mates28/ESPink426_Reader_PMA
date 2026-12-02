// ============================================================================
//  imgconv.h  -  Prevod obrazku z EPUBu (JPEG, PNG) na 1bitovy obrazek
// ----------------------------------------------------------------------------
//  Stejny postup jako tools/epub2book.py na pocitaci:
//    1. dekodovat do odstinu sedi (pruhlednost na bilem pozadi)
//    2. zmensit na textovou plochu (max. RDR_IMG_MAX_W x RDR_IMG_MAX_H),
//       nikdy nezvetsovat
//    3. roztahnout kontrast (1 % nejtmavsich a nejsvetlejsich pixelu oriznout)
//    4. Floyd-Steinberg dithering na 1 bit (1 = cerna)
//
//  PAMET: vse ve PSRAM. Bez PSRAM se obrazky pri prevodu vynechaji
//  (rdrImgCanConvert() vrati false) a kniha se prevede jako dosud.
//
//  KNIHOVNY: JPEGDEC a PNGdec (Larry Bank). JPEG se dekoduje rovnou
//  zmenseny (1/2, 1/4, 1/8), takze ani fotka 4000x3000 nepotrebuje
//  desitky MB. Progresivni JPEG umi JPEGDEC jen jako nahled 1/8 - obrazek
//  pak bude mene ostry. GIF, WebP a SVG se vynechaji.
//
//  WATCHDOG: dekodovani velke fotky trva i sekundu. Vsechny smycky proto
//  obcas volaji delay(1), aby se dostala ke slovu i ostatni vlakna.
// ============================================================================
#pragma once
#include <Arduino.h>
#include <new>
#include "config.h"
#include "bookfmt.h"
#include "log.h"

#if RDR_IMG_DECODE
#include <JPEGDEC.h>
#include <PNGdec.h>
#endif

// Lze ve ctecce prevadet obrazky? (knihovny prelozene + PSRAM osazena)
inline bool rdrImgCanConvert() {
#if RDR_IMG_DECODE
  return psramFound();
#else
  return false;
#endif
}

#if RDR_IMG_DECODE

struct RdrImg1 {
  int w = 0, h = 0;
  uint8_t *bits = nullptr;        // (w+7)/8 * h bajtu, 1 = cerna
  void release() { if (bits) { free(bits); bits = nullptr; } }
};

namespace rdrimg {

// Cilovy rozmer: zachovat pomer stran, vejit se do plochy, nezvetsovat
inline void fitSize(int w, int h, int &tw, int &th) {
  float s = 1.0f;
  if (w > RDR_IMG_MAX_W) s = (float)RDR_IMG_MAX_W / w;
  if (h * s > RDR_IMG_MAX_H) s = (float)RDR_IMG_MAX_H / h;
  tw = max(1, (int)lroundf(w * s));
  th = max(1, (int)lroundf(h * s));
}

// Prumer pres obdelnik zdroje (pri zmensovani), pri zvetsovani nejblizsi
// soused (jen u nahledu progresivniho JPEG).
inline void resample(const uint8_t *src, int sw, int sh, uint8_t *dst, int tw, int th) {
  for (int ty = 0; ty < th; ty++) {
    int y0 = (int)((int64_t)ty * sh / th);
    int y1 = (int)((int64_t)(ty + 1) * sh / th); if (y1 <= y0) y1 = y0 + 1;
    for (int tx = 0; tx < tw; tx++) {
      int x0 = (int)((int64_t)tx * sw / tw);
      int x1 = (int)((int64_t)(tx + 1) * sw / tw); if (x1 <= x0) x1 = x0 + 1;
      uint32_t sum = 0;
      for (int y = y0; y < y1; y++) {
        const uint8_t *r = src + (size_t)y * sw;
        for (int x = x0; x < x1; x++) sum += r[x];
      }
      dst[(size_t)ty * tw + tx] = (uint8_t)(sum / ((uint32_t)(y1 - y0) * (x1 - x0)));
    }
    if ((ty & 31) == 0) delay(1);
  }
}

// Roztazeni kontrastu jako PIL ImageOps.autocontrast(cutoff=1)
inline void autocontrast(uint8_t *g, size_t n) {
  uint32_t hist[256] = {0};
  for (size_t i = 0; i < n; i++) hist[g[i]]++;
  uint32_t cut = (uint32_t)(n / 100), acc = 0;
  int lo = 0, hi = 255;
  for (lo = 0; lo < 255; lo++) { acc += hist[lo]; if (acc > cut) break; }
  acc = 0;
  for (hi = 255; hi > 0; hi--) { acc += hist[hi]; if (acc > cut) break; }
  if (hi - lo < 2) return;                    // jednobarevny obrazek, nechat
  uint8_t lut[256];
  for (int v = 0; v < 256; v++) {
    int o = (v - lo) * 255 / (hi - lo);
    lut[v] = (uint8_t)(o < 0 ? 0 : o > 255 ? 255 : o);
  }
  for (size_t i = 0; i < n; i++) g[i] = lut[g[i]];
}

// Floyd-Steinberg na 1 bit. Chyba se nese ve dvou radcich int16.
inline bool dither(const uint8_t *g, int w, int h, uint8_t *bits) {
  int stride = (w + 7) / 8;
  int16_t *e0 = (int16_t *)calloc(w + 2, sizeof(int16_t));
  int16_t *e1 = (int16_t *)calloc(w + 2, sizeof(int16_t));
  if (!e0 || !e1) { free(e0); free(e1); return false; }
  memset(bits, 0, (size_t)stride * h);
  for (int y = 0; y < h; y++) {
    const uint8_t *row = g + (size_t)y * w;
    uint8_t *out = bits + (size_t)y * stride;
    for (int x = 0; x < w; x++) {
      int v = row[x] + e0[x + 1];
      int o = (v < 128) ? 0 : 255;
      if (o == 0) out[x >> 3] |= (uint8_t)(0x80 >> (x & 7));   // 1 = cerna
      int err = v - o;
      e0[x + 2] += (int16_t)(err * 7 / 16);
      e1[x]     += (int16_t)(err * 3 / 16);
      e1[x + 1] += (int16_t)(err * 5 / 16);
      e1[x + 2] += (int16_t)(err * 1 / 16);
    }
    int16_t *t = e0; e0 = e1; e1 = t;
    memset(e1, 0, (w + 2) * sizeof(int16_t));
    if ((y & 31) == 0) delay(1);
  }
  free(e0); free(e1);
  return true;
}

// ---- JPEG ------------------------------------------------------------------
struct JpgCtx { uint8_t *gray; int gw, gh; int calls; };

inline int jpgDraw(JPEGDRAW *d) {
  JpgCtx *c = (JpgCtx *)d->pUser;
  for (int y = 0; y < d->iHeight; y++) {
    int yy = d->y + y;
    if (yy < 0 || yy >= c->gh) continue;
    int n = min(d->iWidthUsed, c->gw - d->x);
    if (n <= 0) continue;
    uint8_t *o = c->gray + (size_t)yy * c->gw + d->x;
    if (d->iBpp == 8) {                                  // 8 bitu sedi
      memcpy(o, (const uint8_t *)d->pPixels + (size_t)y * d->iWidth, n);
    } else {                                             // RGB565
      const uint16_t *p = d->pPixels + (size_t)y * d->iWidth;
      for (int x = 0; x < n; x++) {
        uint16_t v = p[x];
        int r = (v >> 11) << 3, g = ((v >> 5) & 0x3F) << 2, b = (v & 0x1F) << 3;
        o[x] = (uint8_t)((r * 77 + g * 150 + b * 29) >> 8);
      }
    }
  }
  if ((++c->calls & 63) == 0) delay(1);
  return 1;
}

// ---- PNG -------------------------------------------------------------------
// PNG se dekoduje po radcich a rovnou se zmensuje (prumer po blocich), aby
// nebylo potreba drzet cely obrazek v plne velikosti.
struct PngCtx {
  PNG *png; int sw, sh, tw, th;
  uint16_t *line565;               // jeden radek zdroje v RGB565
  uint32_t *acc; uint16_t *cnt;    // soucty pro rozpracovany cilovy radek
  int curTy;
  uint8_t *dst;                    // vysledek tw x th
};

inline void pngEmit(PngCtx *c) {
  if (c->curTy < 0 || c->curTy >= c->th) return;
  uint8_t *o = c->dst + (size_t)c->curTy * c->tw;
  for (int x = 0; x < c->tw; x++) o[x] = c->cnt[x] ? (uint8_t)(c->acc[x] / c->cnt[x]) : 255;
  memset(c->acc, 0, c->tw * sizeof(uint32_t));
  memset(c->cnt, 0, c->tw * sizeof(uint16_t));
}

inline int pngDraw(PNGDRAW *d) {
  PngCtx *c = (PngCtx *)d->pUser;
  // Pruhlednost smichat s bilou (e-ink je bily papir)
  c->png->getLineAsRGB565(d, c->line565, PNG_RGB565_LITTLE_ENDIAN, 0x00FFFFFF);
  int ty = (int)((int64_t)d->y * c->th / c->sh);
  if (ty != c->curTy) { pngEmit(c); c->curTy = ty; }
  for (int x = 0; x < c->sw; x++) {
    uint16_t p = c->line565[x];
    int r = (p >> 11) << 3, g = ((p >> 5) & 0x3F) << 2, b = (p & 0x1F) << 3;
    int tx = (int)((int64_t)x * c->tw / c->sw);
    c->acc[tx] += (uint32_t)((r * 77 + g * 150 + b * 29) >> 8);
    if (c->cnt[tx] < 65535) c->cnt[tx]++;
  }
  if ((d->y & 31) == 0) delay(1);
  return 1;
}

} // namespace rdrimg

// Prevede obrazek (bajty souboru) na 1bitovy. false = obrazek vynechat;
// why rika proc (do logu).
inline bool rdrImgConvert(uint8_t *data, size_t len, RdrImg1 &out, String &why) {
  using namespace rdrimg;
  out = RdrImg1();
  if (!rdrImgCanConvert()) { why = "bez PSRAM"; return false; }
  if (len < 16) { why = "prazdny soubor"; return false; }

  uint8_t *gray = nullptr;      // vysledek v cilove velikosti tw x th
  int tw = 0, th = 0;

  if (data[0] == 0xFF && data[1] == 0xD8) {
    // -------- JPEG
    void *mem = ps_malloc(sizeof(JPEGDEC));
    if (!mem) { why = "malo pameti"; return false; }
    JPEGDEC *jpg = new (mem) JPEGDEC();
    bool ok = false;
    if (jpg->openRAM(data, (int)len, jpgDraw)) {
      int w = jpg->getWidth(), h = jpg->getHeight();
      if (w < RDR_IMG_MIN_SIDE || h < RDR_IMG_MIN_SIDE) why = "ozdoba";
      else {
        fitSize(w, h, tw, th);
        // Dekodovat co nejvic zmenseny, ale porad aspon v cilove velikosti
        int s = 1, opt = 0;
        bool prog = jpg->getJPEGType() == JPEG_MODE_PROGRESSIVE;
        // Progresivni JPEG: JPEGDEC umi jen nahled 1/8 (DC slozky) a ten
        // v rezimu 8 bitu sedi vraci rozhazene pixely - proto RGB565.
        if (prog) { s = 8; opt = JPEG_SCALE_EIGHTH; }
        else if (w >= tw * 8 && h >= th * 8) { s = 8; opt = JPEG_SCALE_EIGHTH; }
        else if (w >= tw * 4 && h >= th * 4) { s = 4; opt = JPEG_SCALE_QUARTER; }
        else if (w >= tw * 2 && h >= th * 2) { s = 2; opt = JPEG_SCALE_HALF; }
        JpgCtx c;
        c.gw = (w + s - 1) / s; c.gh = (h + s - 1) / s; c.calls = 0;
        c.gray = (uint8_t *)ps_malloc((size_t)c.gw * c.gh);
        gray = (uint8_t *)ps_malloc((size_t)tw * th);
        if (!c.gray || !gray) why = "malo pameti";
        else {
          memset(c.gray, 255, (size_t)c.gw * c.gh);
          jpg->setPixelType(prog ? RGB565_LITTLE_ENDIAN : EIGHT_BIT_GRAYSCALE);
          jpg->setUserPointer(&c);
          if (jpg->decode(0, 0, opt)) {
            resample(c.gray, c.gw, c.gh, gray, tw, th);
            ok = true;
          } else {
            why = "JPEG nejde dekodovat (chyba " + String(jpg->getLastError()) + ")";
          }
        }
        free(c.gray);
      }
      jpg->close();
    } else {
      why = "neplatny JPEG";
    }
    jpg->~JPEGDEC(); free(mem);
    if (!ok) { free(gray); return false; }

  } else if (data[0] == 0x89 && data[1] == 'P' && data[2] == 'N' && data[3] == 'G') {
    // -------- PNG
    void *mem = ps_malloc(sizeof(PNG));
    if (!mem) { why = "malo pameti"; return false; }
    PNG *png = new (mem) PNG();
    bool ok = false;
    if (png->openRAM(data, (int)len, pngDraw) == PNG_SUCCESS) {
      int w = png->getWidth(), h = png->getHeight();
      if (w < RDR_IMG_MIN_SIDE || h < RDR_IMG_MIN_SIDE) why = "ozdoba";
      else {
        fitSize(w, h, tw, th);
        PngCtx c;
        c.png = png; c.sw = w; c.sh = h; c.tw = tw; c.th = th; c.curTy = -1;
        c.line565 = (uint16_t *)ps_malloc((size_t)w * 2);
        c.acc = (uint32_t *)ps_calloc(tw, sizeof(uint32_t));
        c.cnt = (uint16_t *)ps_calloc(tw, sizeof(uint16_t));
        gray = (uint8_t *)ps_malloc((size_t)tw * th);
        c.dst = gray;
        if (!c.line565 || !c.acc || !c.cnt || !gray) why = "malo pameti";
        else {
          memset(gray, 255, (size_t)tw * th);
          if (png->decode(&c, 0) == PNG_SUCCESS) { pngEmit(&c); ok = true; }
          else why = "PNG nejde dekodovat (chyba " + String(png->getLastError()) + ")";
        }
        free(c.line565); free(c.acc); free(c.cnt);
      }
      png->close();
    } else {
      why = "neplatny PNG";
    }
    png->~PNG(); free(mem);
    if (!ok) { free(gray); return false; }

  } else {
    why = "nepodporovany format (jen JPEG a PNG)";
    return false;
  }

  autocontrast(gray, (size_t)tw * th);
  out.bits = (uint8_t *)ps_malloc(rdrImageBytes(tw, th));
  if (!out.bits || !dither(gray, tw, th, out.bits)) {
    free(gray); out.release(); why = "malo pameti"; return false;
  }
  free(gray);
  out.w = tw; out.h = th;
  return true;
}

#endif // RDR_IMG_DECODE
