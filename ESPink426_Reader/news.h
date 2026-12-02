// ============================================================================
//  news.h  -  Stahovani dennich zprav ze serveru (soubor .book)
// ----------------------------------------------------------------------------
//  JAK TO FUNGUJE
//   Na serveru bezi skript (slozka server/ v repozitari), ktery kazde rano
//   z RSS zdroju vyrobi soubor zpravy-RRRR-MM-DD.book. Ctecka si ho stahne
//   po HTTP(S) do /books, smaze zpravy starsi nez N dni, vypne WiFi a vrati
//   se ke cteni nebo do spanku.
//
//  KDY SE STAHUJE
//   1) Rucne: menu (podrzet PUSH na zalozkach) -> "Stáhnout zprávy".
//   2) Rucne z webove stranky portalu (tlacitko "Stáhnout teď").
//   3) Automaticky: pred deep-sleepem se nastavi CASOVAC na zvoleny cas
//      (napr. 6:00). Deska se probudi, stahne zpravy, prekresli obrazovku
//      uspani a zase usne.
//
//  CAS A RESET
//   Systemovy cas pretrva deep-sleep (bezi z RTC), ale NE tlacitko RESET -
//   to je pro cip stejne jako vypnuti napajeni. Protoze se ctecka RESETem
//   budi pri kazdem cteni, cas se po kazdem cteni ztrati. Proto se pri
//   uspani, kdyz je zapnute automaticke stahovani a cas neni platny,
//   ctecka kratce pripoji k WiFi a cas si synchronizuje (radove 3 az 5 s).
//   Kdyz uz je po case stahovani a dnesni zpravy chybi, rovnou je stahne.
//
//  PRESNOST BUZENI
//   Casovac v deep-sleepu bezi z vnitrniho RC oscilatoru a muze se za den
//   rozejit o nekolik minut. Po kazdem probuzeni se cas znovu bere z NTP,
//   takze se chyba nesčítá.
//
//  ENERGIE A WATCHDOG
//   - pod RDR_WIFI_VBAT_MIN (3,6 V) se WiFi vubec nezapne
//   - vsechny cekaci smycky obsahuji delay(), takze nehladovi ani watchdog,
//     ani WiFi stack
//   - po skonceni se WiFi VZDY vypne (WIFI_OFF), i pri chybe
//
//  SDILENA SPI
//   Behem zapisu na kartu se nesmi kreslit. Callback prubehu se proto vola
//   jen MEZI fazemi (pripojeni, cas, stahovani), nikdy uprostred zapisu.
// ============================================================================
#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <SD.h>
#include <time.h>
#include <sys/time.h>
#include <vector>
#include "esp_sntp.h"
#include "config.h"
#include "settings.h"
#include "battery.h"
#include "version.h"
#include "log.h"

// Korenove certifikaty Let's Encrypt (ISRG Root X1 = RSA, platny do 2035;
// ISRG Root X2 = ECDSA, platny do 2040). Prevzato z balicku certifi (Mozilla CA).
static const char RDR_LE_ROOTS[] PROGMEM =
"-----BEGIN CERTIFICATE-----\n"
"MIIFazCCA1OgAwIBAgIRAIIQz7DSQONZRGPgu2OCiwAwDQYJKoZIhvcNAQELBQAw\n"
"TzELMAkGA1UEBhMCVVMxKTAnBgNVBAoTIEludGVybmV0IFNlY3VyaXR5IFJlc2Vh\n"
"cmNoIEdyb3VwMRUwEwYDVQQDEwxJU1JHIFJvb3QgWDEwHhcNMTUwNjA0MTEwNDM4\n"
"WhcNMzUwNjA0MTEwNDM4WjBPMQswCQYDVQQGEwJVUzEpMCcGA1UEChMgSW50ZXJu\n"
"ZXQgU2VjdXJpdHkgUmVzZWFyY2ggR3JvdXAxFTATBgNVBAMTDElTUkcgUm9vdCBY\n"
"MTCCAiIwDQYJKoZIhvcNAQEBBQADggIPADCCAgoCggIBAK3oJHP0FDfzm54rVygc\n"
"h77ct984kIxuPOZXoHj3dcKi/vVqbvYATyjb3miGbESTtrFj/RQSa78f0uoxmyF+\n"
"0TM8ukj13Xnfs7j/EvEhmkvBioZxaUpmZmyPfjxwv60pIgbz5MDmgK7iS4+3mX6U\n"
"A5/TR5d8mUgjU+g4rk8Kb4Mu0UlXjIB0ttov0DiNewNwIRt18jA8+o+u3dpjq+sW\n"
"T8KOEUt+zwvo/7V3LvSye0rgTBIlDHCNAymg4VMk7BPZ7hm/ELNKjD+Jo2FR3qyH\n"
"B5T0Y3HsLuJvW5iB4YlcNHlsdu87kGJ55tukmi8mxdAQ4Q7e2RCOFvu396j3x+UC\n"
"B5iPNgiV5+I3lg02dZ77DnKxHZu8A/lJBdiB3QW0KtZB6awBdpUKD9jf1b0SHzUv\n"
"KBds0pjBqAlkd25HN7rOrFleaJ1/ctaJxQZBKT5ZPt0m9STJEadao0xAH0ahmbWn\n"
"OlFuhjuefXKnEgV4We0+UXgVCwOPjdAvBbI+e0ocS3MFEvzG6uBQE3xDk3SzynTn\n"
"jh8BCNAw1FtxNrQHusEwMFxIt4I7mKZ9YIqioymCzLq9gwQbooMDQaHWBfEbwrbw\n"
"qHyGO0aoSCqI3Haadr8faqU9GY/rOPNk3sgrDQoo//fb4hVC1CLQJ13hef4Y53CI\n"
"rU7m2Ys6xt0nUW7/vGT1M0NPAgMBAAGjQjBAMA4GA1UdDwEB/wQEAwIBBjAPBgNV\n"
"HRMBAf8EBTADAQH/MB0GA1UdDgQWBBR5tFnme7bl5AFzgAiIyBpY9umbbjANBgkq\n"
"hkiG9w0BAQsFAAOCAgEAVR9YqbyyqFDQDLHYGmkgJykIrGF1XIpu+ILlaS/V9lZL\n"
"ubhzEFnTIZd+50xx+7LSYK05qAvqFyFWhfFQDlnrzuBZ6brJFe+GnY+EgPbk6ZGQ\n"
"3BebYhtF8GaV0nxvwuo77x/Py9auJ/GpsMiu/X1+mvoiBOv/2X/qkSsisRcOj/KK\n"
"NFtY2PwByVS5uCbMiogziUwthDyC3+6WVwW6LLv3xLfHTjuCvjHIInNzktHCgKQ5\n"
"ORAzI4JMPJ+GslWYHb4phowim57iaztXOoJwTdwJx4nLCgdNbOhdjsnvzqvHu7Ur\n"
"TkXWStAmzOVyyghqpZXjFaH3pO3JLF+l+/+sKAIuvtd7u+Nxe5AW0wdeRlN8NwdC\n"
"jNPElpzVmbUq4JUagEiuTDkHzsxHpFKVK7q4+63SM1N95R1NbdWhscdCb+ZAJzVc\n"
"oyi3B43njTOQ5yOf+1CceWxG1bQVs5ZufpsMljq4Ui0/1lvh+wjChP4kqKOJ2qxq\n"
"4RgqsahDYVvTH9w7jXbyLeiNdd8XM2w9U/t7y0Ff/9yi0GE44Za4rF2LN9d11TPA\n"
"mRGunUHBcnWEvgJBQl9nJEiU0Zsnvgc/ubhPgXRR4Xq37Z0j4r7g1SgEEzwxA57d\n"
"emyPxgcYxn/eR44/KJ4EBs+lVDR3veyJm+kXQ99b21/+jh5Xos1AnX5iItreGCc=\n"
"-----END CERTIFICATE-----\n"
"-----BEGIN CERTIFICATE-----\n"
"MIICGzCCAaGgAwIBAgIQQdKd0XLq7qeAwSxs6S+HUjAKBggqhkjOPQQDAzBPMQsw\n"
"CQYDVQQGEwJVUzEpMCcGA1UEChMgSW50ZXJuZXQgU2VjdXJpdHkgUmVzZWFyY2gg\n"
"R3JvdXAxFTATBgNVBAMTDElTUkcgUm9vdCBYMjAeFw0yMDA5MDQwMDAwMDBaFw00\n"
"MDA5MTcxNjAwMDBaME8xCzAJBgNVBAYTAlVTMSkwJwYDVQQKEyBJbnRlcm5ldCBT\n"
"ZWN1cml0eSBSZXNlYXJjaCBHcm91cDEVMBMGA1UEAxMMSVNSRyBSb290IFgyMHYw\n"
"EAYHKoZIzj0CAQYFK4EEACIDYgAEzZvVn4CDCuwJSvMWSj5cz3es3mcFDR0HttwW\n"
"+1qLFNvicWDEukWVEYmO6gbf9yoWHKS5xcUy4APgHoIYOIvXRdgKam7mAHf7AlF9\n"
"ItgKbppbd9/w+kHsOdx1ymgHDB/qo0IwQDAOBgNVHQ8BAf8EBAMCAQYwDwYDVR0T\n"
"AQH/BAUwAwEB/zAdBgNVHQ4EFgQUfEKWrt5LSDv6kviejM9ti6lyN5UwCgYIKoZI\n"
"zj0EAwMDaAAwZQIwe3lORlCEwkSHRhtFcP9Ymd70/aTSVaYgLXTWNLxBo1BfASdW\n"
"tL4ndQavEi51mI38AjEAi/V3bNTIZargCyzuFJ0nN6T5U6VR5CmD1/iQMVtCnwr1\n"
"/q4AaOeMSQ+2b1tbFfLn\n"
"-----END CERTIFICATE-----\n"
;

#define RDR_NVS_NEWS   "rdrnews"
#ifndef RDR_NVS_WIFI
#define RDR_NVS_WIFI   "rdrwifi"      // stejne jako v portal.h
#endif

// Vysledek posledni akce - pro hlasku na displeji a pro portal
struct RdrNewsStatus {
  bool     ok        = false;
  bool     fetched   = false;   // na kartu pribyl (nebo se obnovil) soubor
  String   msg;                 // lidsky citelna hlaska
  String   file;                // jmeno souboru v /books, napr. zpravy-2026-12-01.book
  uint32_t bytes     = 0;
  int      removed   = 0;       // kolik starych vydani se smazalo
};

// Prubeh pro displej. Vola se jen mezi fazemi (viz SDILENA SPI nahore).
typedef void (*RdrNewsProgressFn)(const String &what);

// ---------------------------------------------------------------------------
//  CAS
// ---------------------------------------------------------------------------
static volatile bool g_ntpDone = false;
static void rdrNtpCb(struct timeval *) { g_ntpDone = true; }

// Nastavit casove pasmo. Promenna prostredi TZ je v RAM, takze se po
// kazdem probuzeni z deep-sleepu musi nastavit znovu (cas sam pretrva).
inline void rdrTimeInit() {
  setenv("TZ", RDR_TZ, 1);
  tzset();
}

// Cas je platny, kdyz je po roce 2024 (po studenem startu je 1970).
inline bool rdrTimeValid() { return time(nullptr) > 1704067200; }

// Synchronizace z NTP. Predpoklada pripojenou WiFi.
// Ceka na SKUTECNOU synchronizaci (callback), ne jen na "rok > 2016" -
// po probuzeni z deep-sleepu je cas platny uz predem, jen trochu ujety.
inline bool rdrNtpSync(uint32_t timeoutMs) {
  g_ntpDone = false;
  sntp_set_time_sync_notification_cb(rdrNtpCb);
  configTzTime(RDR_TZ, RDR_NTP1, RDR_NTP2);
  uint32_t t0 = millis();
  while (!g_ntpDone && millis() - t0 < timeoutMs) delay(100);
  RDR_LOG("NTP: %s (%lu ms)", g_ntpDone ? "synchronizovano" : "NEPODARILO SE",
          (unsigned long)(millis() - t0));
  return g_ntpDone;
}

inline String rdrDateStr(time_t t) {
  struct tm lt; localtime_r(&t, &lt);
  char b[40];   // s rezervou, at prekladac nehlasi mozne useknuti
  snprintf(b, sizeof(b), "%04d-%02d-%02d", lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday);
  return String(b);
}

// "1. 12. 6:05" - pro displej a portal
inline String rdrHumanTime(time_t t) {
  if (t < 1704067200) return "nikdy";
  struct tm lt; localtime_r(&t, &lt);
  char b[24];
  snprintf(b, sizeof(b), "%d. %d. %d:%02d", lt.tm_mday, lt.tm_mon + 1, lt.tm_hour, lt.tm_min);
  return String(b);
}

inline String rdrHourMin(uint8_t h, uint8_t m) {
  char b[8]; snprintf(b, sizeof(b), "%d:%02d", h, m);
  return String(b);
}

// Pocet dni od 1970-01-01 (algoritmus H. Hinnanta) - pro porovnani dat
// bez zavislosti na casovem pasmu.
static int32_t rdrDaysFromCivil(int y, int m, int d) {
  y -= (m <= 2);
  const int era = (y >= 0 ? y : y - 399) / 400;
  const int yoe = y - era * 400;
  const int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

// Datum ze jmena "zpravy-2026-12-01.book". Vraci -1, kdyz jmeno nesedi.
static int32_t rdrNewsFileDay(const String &name) {
  const size_t pl = strlen(RDR_NEWS_PREFIX);
  if (!name.startsWith(RDR_NEWS_PREFIX)) return -1;
  int y, m, d;
  if (sscanf(name.c_str() + pl, "%4d-%2d-%2d", &y, &m, &d) != 3) return -1;
  if (y < 2020 || m < 1 || m > 12 || d < 1 || d > 31) return -1;
  return rdrDaysFromCivil(y, m, d);
}

static int32_t rdrTodayDay() {
  time_t now = time(nullptr);
  struct tm lt; localtime_r(&now, &lt);
  return rdrDaysFromCivil(lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday);
}

inline String rdrNewsFileFor(const String &date) {
  return String(RDR_NEWS_PREFIX) + date + ".book";
}

inline bool rdrNewsTodayPresent() {
  if (!rdrTimeValid()) return false;
  return SD.exists(String(RDR_BOOKS_DIR) + "/" + rdrNewsFileFor(rdrDateStr(time(nullptr))));
}

// ---------------------------------------------------------------------------
//  STAV V NVS (posledni uspech, pokusy dnes)
// ---------------------------------------------------------------------------
struct RdrNewsMemo {
  uint32_t lastOk = 0;      // epoch posledniho uspesneho stazeni
  String   lastErr;         // posledni chyba (prazdne = zadna)
  String   triesDay;        // den, pro ktery plati citac pokusu
  uint8_t  tries = 0;       // neuspesne automaticke pokusy v tento den
};

inline RdrNewsMemo rdrNewsMemoLoad() {
  RdrNewsMemo m;
  Preferences pr;
  if (pr.begin(RDR_NVS_NEWS, true)) {
    m.lastOk   = pr.getUInt("lok", 0);
    m.lastErr  = pr.getString("err", "");
    m.triesDay = pr.getString("tday", "");
    m.tries    = pr.getUChar("tries", 0);
    pr.end();
  }
  return m;
}

inline void rdrNewsMemoSave(const RdrNewsMemo &m) {
  Preferences pr;
  if (!pr.begin(RDR_NVS_NEWS, false)) return;
  pr.putUInt("lok", m.lastOk);
  pr.putString("err", m.lastErr);
  pr.putString("tday", m.triesDay);
  pr.putUChar("tries", m.tries);
  pr.end();
}

// Kolik automatickych pokusu dnes zbyva (prvni + RDR_NEWS_RETRIES opakovani)
inline int rdrNewsTriesLeft() {
  if (!rdrTimeValid()) return 1 + RDR_NEWS_RETRIES;
  RdrNewsMemo m = rdrNewsMemoLoad();
  if (m.triesDay != rdrDateStr(time(nullptr))) return 1 + RDR_NEWS_RETRIES;
  int left = 1 + RDR_NEWS_RETRIES - m.tries;
  return left < 0 ? 0 : left;
}

// ---------------------------------------------------------------------------
//  PLANOVANI
// ---------------------------------------------------------------------------
// Je dnes uz po case stahovani? Tolerance 30 min pred casem pokryva
// ujeti RC oscilatoru v deep-sleepu (deska se muze probudit o neco driv).
inline bool rdrNewsDueNow(const RdrSettings &s) {
  if (!rdrTimeValid()) return false;
  time_t now = time(nullptr);
  struct tm lt; localtime_r(&now, &lt);
  int nowMin = lt.tm_hour * 60 + lt.tm_min;
  int target = s.newsHour * 60 + s.newsMin;
  return nowMin >= target - 30;
}

// Za kolik sekund se ma deska probudit. 0 = nebudit (vypnuto, neplatny cas).
inline uint32_t rdrNewsSecondsToWake(const RdrSettings &s) {
  if (!s.newsAuto || !s.newsConfigured() || !rdrTimeValid()) return 0;

  time_t now = time(nullptr);
  struct tm lt; localtime_r(&now, &lt);

  // Dnesni zpravy chybi, cas uz minul a zbyvaji pokusy -> opakovat brzy
  if (rdrNewsDueNow(s) && !rdrNewsTodayPresent() && rdrNewsTriesLeft() > 0) {
    RdrNewsMemo m = rdrNewsMemoLoad();
    if (m.triesDay == rdrDateStr(now) && m.tries > 0)
      return RDR_NEWS_RETRY_MIN * 60UL;
  }

  // Jinak nejblizsi vyskyt HH:MM (dnes, nebo zitra)
  struct tm t = lt;
  t.tm_hour = s.newsHour; t.tm_min = s.newsMin; t.tm_sec = 0; t.tm_isdst = -1;
  time_t target = mktime(&t);
  if (target <= now + 60) {
    t = lt;
    t.tm_mday += 1;               // mktime si poradi s prechodem mesice i roku
    t.tm_hour = s.newsHour; t.tm_min = s.newsMin; t.tm_sec = 0; t.tm_isdst = -1;
    target = mktime(&t);
  }
  int32_t d = (int32_t)(target - now);
  return d > 60 ? (uint32_t)d : 60;
}

// ---------------------------------------------------------------------------
//  WIFI
// ---------------------------------------------------------------------------
inline bool rdrHasSavedWifi() {
  Preferences pr; String s;
  if (pr.begin(RDR_NVS_WIFI, true)) { s = pr.getString("ssid", ""); pr.end(); }
  return s.length() > 0;
}

static bool rdrWifiConnect(String &err) {
  Preferences pr; String s, p;
  if (pr.begin(RDR_NVS_WIFI, true)) {
    s = pr.getString("ssid", ""); p = pr.getString("pass", ""); pr.end();
  }
  if (s.length() == 0) { err = "Není uložená domácí WiFi (nastavte ji v portálu)."; return false; }

  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.begin(s.c_str(), p.c_str());
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < RDR_STA_CONNECT_MS) delay(100);
  if (WiFi.status() != WL_CONNECTED) {
    err = "Nepodařilo se připojit k WiFi " + s + ".";
    RDR_LOG("zpravy: pripojeni k '%s' selhalo", s.c_str());
    return false;
  }
  WiFi.setTxPower(WIFI_POWER_11dBm);   // mensi spicky odberu, doma staci
  RDR_LOG("zpravy: WiFi '%s', IP %s, RSSI %d", s.c_str(),
          WiFi.localIP().toString().c_str(), WiFi.RSSI());
  return true;
}

static void rdrWifiOff() {
  WiFi.disconnect(true, true);
  WiFi.mode(WIFI_OFF);
  RDR_LOG("zpravy: WiFi vypnuta");
}

// ---------------------------------------------------------------------------
//  KARTA
// ---------------------------------------------------------------------------
static uint32_t rdrNewsFreeKB() {
  uint64_t t = SD.totalBytes(), u = SD.usedBytes();
  return (uint32_t)(((t > u) ? (t - u) : 0) / 1024ULL);
}

static void rdrRemoveWithPos(const String &path) {
  SD.remove(path);
  SD.remove(path + RDR_POS_SUFFIX);
  SD.remove(path + RDR_POS_SUFFIX ".tmp");
}

// Smaze vydani starsi nez keepDays (1 = nechat jen dnesni) a zbytky
// nedokoncenych stahovani (*.book.tmp). Vraci pocet smazanych vydani.
static int rdrNewsCleanup(uint8_t keepDays) {
  if (!rdrTimeValid()) return 0;              // bez data nevime, co je stare
  int32_t today = rdrTodayDay();

  // Nejdriv jmena posbirat, pak mazat - mazani behem prochazeni adresare
  // FAT knihovna nesnasi.
  std::vector<String> victims;
  File dir = SD.open(RDR_BOOKS_DIR);
  if (!dir) return 0;
  while (true) {
    File e = dir.openNextFile();
    if (!e) break;
    String n = e.name();
    bool isDir = e.isDirectory();
    e.close();
    if (isDir) continue;
    int sl = n.lastIndexOf('/'); if (sl >= 0) n = n.substring(sl + 1);
    if (!n.startsWith(RDR_NEWS_PREFIX)) continue;
    if (n.endsWith(".book.tmp")) { victims.push_back(n); continue; }
    if (!n.endsWith(".book")) continue;
    int32_t day = rdrNewsFileDay(n);
    if (day < 0) continue;
    if (today - day >= (int32_t)keepDays) victims.push_back(n);
    delay(0);
  }
  dir.close();

  int removed = 0;
  for (auto &n : victims) {
    String p = String(RDR_BOOKS_DIR) + "/" + n;
    if (n.endsWith(".tmp")) { SD.remove(p); continue; }
    rdrRemoveWithPos(p);
    removed++;
    RDR_LOG("zpravy: smazano stare vydani %s", n.c_str());
  }
  return removed;
}

// ---------------------------------------------------------------------------
//  STAZENI JEDNOHO SOUBORU
// ---------------------------------------------------------------------------
// Sestavi URL. Podporovane tvary nastaveni:
//   https://server/zpravy/                 -> .../zpravy-RRRR-MM-DD.book
//   https://server/x/{date}.book           -> {date} se nahradi datem
//   https://server/latest.book             -> pouzije se tak, jak je
inline String rdrNewsUrl(const RdrSettings &s, const String &date) {
  String u = s.newsUrl;
  if (u.indexOf("{date}") >= 0) { u.replace("{date}", date); return u; }
  if (u.endsWith("/")) return u + rdrNewsFileFor(date);
  return u;
}

static bool rdrNewsDownload(const RdrSettings &s, const String &date,
                            bool keepIfSame, RdrNewsStatus &st) {
  String url  = rdrNewsUrl(s, date);
  String name = rdrNewsFileFor(date);
  String path = String(RDR_BOOKS_DIR) + "/" + name;
  String tmp  = path + ".tmp";
  st.file = name;

  bool https = url.startsWith("https://");
  if (!https && !url.startsWith("http://")) {
    st.msg = "Adresa serveru musí začínat http:// nebo https://"; return false;
  }
  if (rdrNewsFreeKB() < RDR_MIN_FREE_KB) {
    st.msg = "Na kartě není dost místa."; return false;
  }

  // Klienty drzime ve stejnem rozsahu jako HTTPClient - musi prezit
  // cele stahovani. Na halde, at nezatezujeme zasobnik (TLS kontext je
  // velky, ale alokuje se stejne az pri spojeni).
  WiFiClient       *plain  = nullptr;
  WiFiClientSecure *secure = nullptr;
  WiFiClient       *cli;
  if (https) {
    secure = new WiFiClientSecure();
#if RDR_NEWS_TLS_INSECURE
    secure->setInsecure();
#else
    secure->setCACert(RDR_LE_ROOTS);
#endif
    secure->setHandshakeTimeout(RDR_NEWS_HTTP_MS / 1000);
    cli = secure;
  } else {
    plain = new WiFiClient();
    cli = plain;
  }

  HTTPClient http;
  http.setReuse(false);
  http.useHTTP10(true);          // bez chunked kodovani - cteme surovy proud
  http.setConnectTimeout(RDR_NEWS_HTTP_MS);
  http.setTimeout(RDR_NEWS_HTTP_MS);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setUserAgent(String(RDR_FW_NAME) + "/" + RDR_FW_VERSION);

  bool ok = false;
  File f;
  RDR_LOG("zpravy: GET %s (volna halda %u B)", url.c_str(), (unsigned)ESP.getFreeHeap());

  do {
    if (!http.begin(*cli, url)) { st.msg = "Neplatná adresa serveru."; break; }
    if (s.newsToken.length()) http.addHeader("Authorization", "Bearer " + s.newsToken);

    int code = http.GET();
    if (code <= 0) {
      st.msg = "Server nedostupný (" + HTTPClient::errorToString(code) + ")."; break;
    }
    if (code == 404) { st.msg = "Zprávy na dnešek na serveru zatím nejsou."; break; }
    if (code == 401 || code == 403) { st.msg = "Server odmítl přístup (zkontrolujte klíč)."; break; }
    if (code != 200) { st.msg = "Server vrátil chybu " + String(code) + "."; break; }

    int len = http.getSize();             // -1 = server delku neposlal
    if (len > (int)RDR_NEWS_MAX_BYTES) { st.msg = "Soubor je příliš velký."; break; }
    if (len > 0 && (uint32_t)len / 1024 + RDR_MIN_FREE_KB > rdrNewsFreeKB()) {
      st.msg = "Na kartě není dost místa."; break;
    }

    SD.remove(tmp);
    f = SD.open(tmp, FILE_WRITE);
    if (!f) { st.msg = "Soubor na kartě nelze vytvořit."; break; }

    // Buffer staticky - 2 kB na zasobniku by v hloubce volani zbytecne
    // ubiraly z 16 kB, ktere ma loopTask.
    static uint8_t buf[2048];
    WiFiClient *stream = http.getStreamPtr();
    uint32_t got = 0, lastData = millis();
    bool headOk = false, failed = false;

    while (len < 0 || got < (uint32_t)len) {
      size_t av = stream->available();
      if (av == 0) {
        if (!stream->connected()) break;            // konec (HTTP/1.0 bez delky)
        if (millis() - lastData > RDR_NEWS_HTTP_MS) {
          st.msg = "Stahování se zastavilo (vypršel čas)."; failed = true; break;
        }
        delay(5);                                   // WiFi stack + watchdog
        continue;
      }
      size_t want = av;
      if (want > sizeof(buf)) want = sizeof(buf);
      if (len > 0 && want > (uint32_t)len - got) want = (uint32_t)len - got;
      int n = stream->read(buf, want);
      if (n <= 0) { delay(2); continue; }

      // Kontrola hlavicky: .book zacina radkem "T:" (pripadne s BOM).
      // Chrani pred ulozenim chybove HTML stranky jako knihy.
      if (got == 0) {
        int o = (n >= 3 && buf[0] == 0xEF && buf[1] == 0xBB && buf[2] == 0xBF) ? 3 : 0;
        headOk = (n >= o + 2 && buf[o] == 'T' && buf[o + 1] == ':');
        if (!headOk) { st.msg = "Server neposlal soubor .book."; failed = true; break; }
      }

      if (f.write(buf, n) != (size_t)n) {
        st.msg = "Zápis na kartu selhal."; failed = true; break;
      }
      got += n;
      lastData = millis();
      if (got > RDR_NEWS_MAX_BYTES) { st.msg = "Soubor je příliš velký."; failed = true; break; }
      delay(0);
    }
    f.flush();
    f.close();

    if (failed) break;
    if (got == 0) { st.msg = "Server poslal prázdný soubor."; break; }
    if (len > 0 && got != (uint32_t)len) {
      st.msg = "Stahování bylo neúplné (" + String(got) + " z " + String(len) + " B)."; break;
    }
    st.bytes = got;

    // Stejne velky soubor uz na karte je -> nechat ho (i s pozici cteni)
    if (keepIfSame && SD.exists(path)) {
      File old = SD.open(path, FILE_READ);
      uint32_t oldSize = old ? old.size() : 0;
      if (old) old.close();
      if (oldSize == got) {
        SD.remove(tmp);
        st.msg = "Zprávy jsou aktuální.";
        ok = true;
        break;
      }
    }

    // Atomicka vymena: stara verze (a jeji pozice, ktera k novemu obsahu
    // nesedi) pryc, docasny soubor prejmenovat.
    rdrRemoveWithPos(path);
    if (!SD.rename(tmp, path)) { st.msg = "Soubor se nepodařilo uložit."; break; }
    st.fetched = true;
    st.msg = "Staženo " + String((got + 512) / 1024) + " kB.";
    ok = true;
  } while (false);

  http.end();
  if (!ok) SD.remove(tmp);
  delete secure;
  delete plain;
  RDR_LOG("zpravy: %s - %s (%lu B)", ok ? "OK" : "CHYBA", st.msg.c_str(), (unsigned long)st.bytes);
  return ok;
}

// ---------------------------------------------------------------------------
//  VEREJNE API
// ---------------------------------------------------------------------------

// Rucni stazeni (menu nebo portal). Kdyz je WiFi uz pripojena (portal
// v rezimu STA), predej wifiReady = true - pripojeni se pak nemeni.
inline RdrNewsStatus rdrNewsFetchNow(const RdrSettings &s, bool wifiReady,
                                     RdrNewsProgressFn prog) {
  RdrNewsStatus st;
  RdrNewsMemo memo = rdrNewsMemoLoad();

  if (!s.newsConfigured()) { st.msg = "Nastavte adresu serveru ve webovém portálu."; return st; }
  if (!wifiReady && batteryVoltage() < RDR_WIFI_VBAT_MIN) {
    st.msg = "Slabá baterie pro WiFi. Nabijte čtečku."; return st;
  }
  if (!SD.exists(RDR_BOOKS_DIR)) SD.mkdir(RDR_BOOKS_DIR);

  if (!wifiReady) {
    if (prog) prog("Připojuji se k WiFi...");
    if (!rdrWifiConnect(st.msg)) { rdrWifiOff(); memo.lastErr = st.msg; rdrNewsMemoSave(memo); return st; }
  }

  if (prog && !wifiReady) prog("Nastavuji čas...");
  if (!rdrNtpSync(RDR_NEWS_NTP_MS) && !rdrTimeValid()) {
    st.msg = "Nepodařilo se zjistit čas (NTP).";
    if (!wifiReady) rdrWifiOff();
    memo.lastErr = st.msg; rdrNewsMemoSave(memo);
    return st;
  }

  if (prog && !wifiReady) prog("Stahuji zprávy...");
  String date = rdrDateStr(time(nullptr));
  st.ok = rdrNewsDownload(s, date, true, st);

  if (!wifiReady) rdrWifiOff();     // WiFi pryc hned - ostatni uz je jen karta

  if (st.ok) {
    st.removed = rdrNewsCleanup(s.newsKeep);
    memo.lastOk = (uint32_t)time(nullptr);
    memo.lastErr = "";
  } else {
    memo.lastErr = st.msg;
  }
  rdrNewsMemoSave(memo);
  return st;
}

// Automaticka obsluha: pri probuzeni casovacem a pred uspanim.
//   - kdyz neni platny cas, pripoji se a synchronizuje ho
//   - kdyz je po case stahovani, dnesni zpravy chybi a zbyvaji pokusy,
//     stahne je
//   - jinak WiFi vubec nezapne
// Vraci true, kdyz se neco stahlo.
inline bool rdrNewsAuto(const RdrSettings &s, RdrNewsProgressFn prog, RdrNewsStatus &st) {
  if (!s.newsAuto || !s.newsConfigured() || !rdrHasSavedWifi()) return false;

  bool needTime = !rdrTimeValid();
  bool needNews = !needTime && rdrNewsDueNow(s) && !rdrNewsTodayPresent() &&
                  rdrNewsTriesLeft() > 0;
  if (!needTime && !needNews) return false;

  if (batteryVoltage() < RDR_WIFI_VBAT_MIN) {
    RDR_LOG("zpravy: slaba baterie, automaticke stahovani preskoceno");
    return false;
  }

  RDR_LOG("zpravy: automaticky beh (cas %s, zpravy %s)",
          needTime ? "chybi" : "ok", needNews ? "chybi" : "-");
  if (prog) prog(needNews ? "Stahuji zprávy..." : "Nastavuji čas...");

  if (!rdrWifiConnect(st.msg)) {
    rdrWifiOff();
    // Kdyz se melo stahovat, pocita se to jako neuspesny pokus - jinak
    // by se pri vypadku WiFi v 6:00 dalsi pokus planoval az na zitrek.
    if (needNews) {
      RdrNewsMemo memo = rdrNewsMemoLoad();
      String today = rdrDateStr(time(nullptr));
      if (memo.triesDay != today) { memo.triesDay = today; memo.tries = 0; }
      memo.tries++;
      memo.lastErr = st.msg;
      rdrNewsMemoSave(memo);
    }
    return false;
  }
  bool synced = rdrNtpSync(RDR_NEWS_NTP_MS);
  if (!synced && !rdrTimeValid()) { rdrWifiOff(); st.msg = "NTP selhalo."; return false; }

  // Po synchronizaci znovu - teprve ted vime, jestli uz je po case
  needNews = rdrNewsDueNow(s) && !rdrNewsTodayPresent() && rdrNewsTriesLeft() > 0;
  if (!needNews) { rdrWifiOff(); return false; }

  RdrNewsMemo memo = rdrNewsMemoLoad();
  String today = rdrDateStr(time(nullptr));
  if (memo.triesDay != today) { memo.triesDay = today; memo.tries = 0; }

  st.ok = rdrNewsDownload(s, today, false, st);
  rdrWifiOff();

  if (st.ok) {
    st.removed = rdrNewsCleanup(s.newsKeep);
    memo.lastOk = (uint32_t)time(nullptr);
    memo.lastErr = "";
  } else {
    memo.tries++;
    memo.lastErr = st.msg;
  }
  rdrNewsMemoSave(memo);
  return st.fetched;
}

// Kratky popis pro displej a portal: "denně v 6:00", "vypnuto" ...
inline String rdrNewsPlanText(const RdrSettings &s) {
  if (!s.newsConfigured()) return "nenastaveno";
  if (!s.newsAuto) return "jen ručně";
  return "denně v " + rdrHourMin(s.newsHour, s.newsMin);
}
