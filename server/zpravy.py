#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
zpravy.py - denni zpravy pro ctecku ESPink-4.26 ve formatu .book

Kazde rano stahne clanky z RSS zdroju, vytahne z nich cisty text a ulozi
soubor zpravy-RRRR-MM-DD.book. Soucasne bezi maly HTTP server, ze ktereho
si ho ctecka stahne.

Format .book (UTF-8, jeden radek = jeden odstavec):
    T:Zprávy 1. 12. 2026          titul
    A:ČT24 · iROZHLAS             "autor" = seznam zdroju
    C:Přehled                     kapitola = nova stranka
    H:ČT24                        nadpis
    Titulek clanku                bezny odstavec
    C:ČT24                        kazdy zdroj je kapitola
    H:Titulek clanku              kazdy clanek je nadpis
    7:15                          cas vydani
    Odstavec clanku...
    (prazdny radek)               mezera mezi clanky

Pouziti:
    python zpravy.py serve                 # server + planovac (Docker)
    python zpravy.py generate              # jednorazove vyrobit dnesni vydani
    python zpravy.py generate --date 2026-12-01 --out /tmp

Nastaveni promennymi prostredi (vychozi hodnoty v zavorce):
    FEEDS          zdroje, jeden na radek ve tvaru "Nazev|URL"
                   (ČT24, iROZHLAS, Seznam Zprávy)
    OUT_DIR        kam ukladat vydani (/data)
    RUN_AT         kdy vyrabet vydani, HH:MM mistniho casu (05:30)
    TZ_NAME        casove pasmo (Europe/Prague)
    MAX_PER_FEED   kolik clanku z jednoho zdroje (12)
    MAX_AGE_HOURS  jak stare clanky brat (24)
    KEEP_DAYS      kolik dni vydani nechavat na serveru (14)
    OVERVIEW       1 = na zacatek dat kapitolu Prehled s titulky (1)
    TOKEN          kdyz je nastaven, server vyzaduje
                   "Authorization: Bearer <TOKEN>" nebo ?token=<TOKEN>
    PORT           port HTTP serveru (8080)
    USER_AGENT     identifikace pri stahovani clanku
    REQUEST_DELAY  pauza mezi pozadavky na weby v sekundach (0.7)

Zavislosti: pip install -r requirements.txt   (feedparser, trafilatura, requests, tzdata)
"""

import argparse
import datetime as dt
import email.utils
import hmac
import html
import logging
import os
import re
import sys
import tempfile
import threading
import time
import unicodedata
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse
from zoneinfo import ZoneInfo

import feedparser
import requests
import trafilatura

log = logging.getLogger("zpravy")

# ---------------------------------------------------------------------------
#  NASTAVENI
# ---------------------------------------------------------------------------
DEFAULT_FEEDS = """\
ČT24|https://ct24.ceskatelevize.cz/rss/hlavni-zpravy
iROZHLAS|https://www.irozhlas.cz/rss/irozhlas
Seznam Zprávy|https://www.seznamzpravy.cz/rss
"""


def env_int(name, default):
    try:
        return int(os.environ.get(name, default))
    except ValueError:
        return default


def load_config():
    feeds = []
    for line in os.environ.get("FEEDS", DEFAULT_FEEDS).replace(";", "\n").splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        if "|" in line:
            name, url = line.split("|", 1)
        else:
            name, url = urlparse(line).hostname or line, line
        feeds.append((name.strip(), url.strip()))
    return {
        "feeds": feeds,
        "out_dir": os.environ.get("OUT_DIR", "/data"),
        "run_at": os.environ.get("RUN_AT", "05:30"),
        "tz": ZoneInfo(os.environ.get("TZ_NAME", "Europe/Prague")),
        "max_per_feed": env_int("MAX_PER_FEED", 12),
        "max_age_h": env_int("MAX_AGE_HOURS", 24),
        "keep_days": env_int("KEEP_DAYS", 14),
        "overview": os.environ.get("OVERVIEW", "1") != "0",
        "token": os.environ.get("TOKEN", "").strip(),
        "port": env_int("PORT", 8080),
        "user_agent": os.environ.get(
            "USER_AGENT", "ESPinkZpravy/1.0 (osobni ctecka; +https://github.com/petus/ESPink426_Reader)"),
        "delay": float(os.environ.get("REQUEST_DELAY", "0.7")),
    }


# ---------------------------------------------------------------------------
#  ZNAKY, KTERE FONT VE CTECCE NEUMI
#  Stejna tabulka jako textmap.h ve firmwaru a tools/epub2book.py.
#  Fonty U8g2 _te maji glyfy U+0020-U+02BD a par doplnku.
# ---------------------------------------------------------------------------
FONT_MAX_CP = 701
FONT_EXTRA = {7838, 8364, 8451, 8457} | set(range(8320, 8330)) | set(range(64256, 64264))

REPLACE = {
    0x2018: "'", 0x2019: "'", 0x201A: "'", 0x201B: "'",
    0x201C: '"', 0x201D: '"', 0x201E: '"', 0x201F: '"',
    0x2032: "'", 0x2033: '"', 0x2039: "<", 0x203A: ">",
    0x2010: "-", 0x2011: "-", 0x2012: "-", 0x2013: "-",
    0x2014: "-", 0x2015: "-", 0x2212: "-",
    0x2026: "...", 0x2022: "*", 0x2023: "*", 0x25CF: "*", 0x25AA: "*",
    0x2044: "/", 0x2190: "<-", 0x2192: "->", 0x2122: "(TM)",
    0x00A0: " ", 0x2009: " ", 0x200A: " ", 0x202F: " ", 0x2007: " ", 0x2002: " ", 0x2003: " ",
    0x200B: "", 0x200C: "", 0x200D: "", 0x2060: "", 0xFEFF: "", 0x00AD: "",
    0xFE0F: "", 0xFE0E: "",
    # navic oproti kniham - ve zpravach caste
    0x2116: "c.", 0x2030: " promile", 0x2248: "~", 0x2264: "<=", 0x2265: ">=",
    0x2260: "!=", 0x2191: "^", 0x2193: "v", 0x2713: "*", 0x2714: "*",
}


def sanitize_for_display(s: str) -> str:
    out = []
    for ch in s:
        cp = ord(ch)
        if cp in REPLACE:
            out.append(REPLACE[cp])
        elif cp <= FONT_MAX_CP or cp in FONT_EXTRA:
            out.append(ch)
        elif cp >= 0x1F000 or 0x2600 <= cp <= 0x27BF:
            pass  # emoji a piktogramy ve zpravach jen zahodit
        else:
            out.append("?")  # neznamy znak, at je videt, ze neco chybi
    return "".join(out)


def clean_line(s: str) -> str:
    """Jeden odstavec: NFC, bez zalomeni a vicenasobnych mezer, bez cizich znaku."""
    s = unicodedata.normalize("NFC", html.unescape(s or ""))
    s = s.replace(" ", " ")
    s = re.sub(r"\s+", " ", s).strip()
    s = sanitize_for_display(s)
    s = re.sub(r" {2,}", " ", s).strip()
    return s


def body_line(s: str) -> str:
    """Odstavec textu nesmi vypadat jako prefix formatu .book (T:, A:, C:, H:).
    Firmware pozna prefix na surovem radku a az potom zahodi neviditelne znaky,
    takze staci predradit mezeru nulove sirky (U+200B) - na displeji neni videt."""
    if len(s) >= 2 and s[1] == ":" and s[0] in "TACHI":
        return "​" + s
    return s


def czech_date(d: dt.date) -> str:
    return f"{d.day}. {d.month}. {d.year}"


# ---------------------------------------------------------------------------
#  STAHOVANI
# ---------------------------------------------------------------------------
class Fetcher:
    def __init__(self, cfg):
        self.s = requests.Session()
        self.s.headers.update({"User-Agent": cfg["user_agent"],
                               "Accept-Language": "cs,en;q=0.5"})
        self.delay = cfg["delay"]
        self._last = 0.0

    def get(self, url, timeout=20):
        wait = self._last + self.delay - time.monotonic()
        if wait > 0:
            time.sleep(wait)
        try:
            r = self.s.get(url, timeout=timeout)
            r.raise_for_status()
            return r
        finally:
            self._last = time.monotonic()


def _norm(s):
    return re.sub(r"[^\w]+", " ", s.lower()).strip()


def _same(a, b):
    """Je odstavec a (skoro) totez co b? Perex byva v clanku zkraceny
    nebo naopak delsi, proto se porovnava i zacatek."""
    na, nb = _norm(a), _norm(b)
    if not na or not nb:
        return False
    if na == nb:
        return True
    k = min(len(na), len(nb), 60)
    return k >= 15 and na[:k] == nb[:k]


def entry_time(e):
    """Cas vydani clanku jako aware datetime (UTC), nebo None."""
    for key in ("published_parsed", "updated_parsed"):
        t = e.get(key)
        if t:
            return dt.datetime(*t[:6], tzinfo=dt.timezone.utc)
    for key in ("published", "updated"):
        if e.get(key):
            try:
                return email.utils.parsedate_to_datetime(e[key]).astimezone(dt.timezone.utc)
            except (TypeError, ValueError):
                pass
    return None


def extract_paragraphs(page_html, url: str):
    """Cisty text clanku jako seznam odstavcu (bez navigace, reklam, komentaru)."""
    txt = trafilatura.extract(
        page_html, url=url, output_format="txt",
        include_comments=False, include_tables=False, include_images=False,
        include_links=False, favor_precision=True, deduplicate=True)
    if not txt:
        return []
    paras = []
    for line in txt.split("\n"):
        line = clean_line(line)
        if not line:
            continue
        # odrazky ze seznamu trafilatura uvozuje "- "
        if line.startswith("- "):
            line = "* " + line[2:]
        paras.append(line)
    return paras


def collect_feed(fetcher, name, url, cfg, now_utc):
    """Vrati seznam clanku [{title, when, paras, link}] z jednoho zdroje."""
    try:
        r = fetcher.get(url)
    except requests.RequestException as ex:
        log.warning("%s: RSS nelze stahnout: %s", name, ex)
        return []
    feed = feedparser.parse(r.content)
    if feed.bozo and not feed.entries:
        log.warning("%s: RSS nelze precist: %s", name, feed.bozo_exception)
        return []

    limit = now_utc - dt.timedelta(hours=cfg["max_age_h"])
    articles, seen = [], set()
    for e in feed.entries:
        if len(articles) >= cfg["max_per_feed"]:
            break
        link = e.get("link", "")
        title = clean_line(e.get("title", ""))
        if not link or not title or link in seen:
            continue
        seen.add(link)
        when = entry_time(e)
        if when and when < limit:
            continue

        perex = clean_line(re.sub(r"<[^>]+>", " ", e.get("summary", "")))
        paras = []
        try:
            page = fetcher.get(link)
            # Bajty, ne page.text: kdyz server neposle charset, requests
            # predpoklada ISO-8859-1 a z cestiny je kasa. Trafilatura si
            # kodovani zjisti z <meta charset> sama.
            paras = extract_paragraphs(page.content, link)
        except requests.RequestException as ex:
            log.warning("%s: clanek nelze stahnout (%s): %s", name, link, ex)

        # Titulek clanku (h1) nekdy proleze do textu - na .book uz je jako H:
        while paras and (_same(paras[0], title) or
                         (len(paras[0]) < 80 and _norm(title).startswith(_norm(paras[0])))):
            paras.pop(0)

        # Kdyz se text vytahnout nepodari (paywall, JS stranka), staci perex
        if sum(len(p) for p in paras) < 200:
            paras = [perex] if perex else []
            if paras:
                paras.append("(Celý text článku se nepodařilo stáhnout.)")
        # Perex byva i prvnim odstavcem clanku - neopakovat ho
        elif perex and paras and not _same(paras[0], perex):
            paras.insert(0, perex)
        if not paras:
            continue
        articles.append({"title": title, "when": when, "paras": paras, "link": link})
        log.info("%s: %s (%d odst.)", name, title[:70], len(paras))
    return articles


# ---------------------------------------------------------------------------
#  VYROBA .book
# ---------------------------------------------------------------------------
def build_book(date: dt.date, sections, cfg) -> str:
    tz = cfg["tz"]
    names = [n for n, arts in sections if arts]
    lines = [f"T:Zprávy {czech_date(date)}",
             "A:" + sanitize_for_display(" · ".join(names) if names else "bez zdrojů")]

    if cfg["overview"] and names:
        lines.append("C:Přehled")
        lines.append(f"Vydání z {czech_date(date)}, připraveno "
                     f"{dt.datetime.now(tz).strftime('%H:%M')}. "
                     f"Zdroje: {', '.join(names)}.")
        for name, arts in sections:
            if not arts:
                continue
            lines.append("")
            lines.append("H:" + clean_line(name))
            for a in arts:
                lines.append("* " + a["title"])

    for name, arts in sections:
        if not arts:
            continue
        lines.append("C:" + clean_line(name))
        for i, a in enumerate(arts):
            if i:
                lines.append("")
            lines.append("H:" + a["title"])
            if a["when"]:
                w = a["when"].astimezone(tz)
                stamp = f"{w.hour}:{w.minute:02d}" if w.date() == date else \
                        f"{w.day}. {w.month}. {w.hour}:{w.minute:02d}"
                lines.append(stamp)
            lines.extend(body_line(p) for p in a["paras"] if p)

    if not names:
        lines.append("C:Zprávy")
        lines.append("Dnes se nepodařilo stáhnout žádný zdroj.")
    # Kontrola: zadny radek nesmi obsahovat zalomeni (jeden radek = odstavec)
    return "\n".join(l.replace("\r", " ").replace("\n", " ") for l in lines) + "\n"


def write_atomic(path: str, text: str):
    d = os.path.dirname(path) or "."
    os.makedirs(d, exist_ok=True)
    fd, tmp = tempfile.mkstemp(prefix=".zpravy-", suffix=".tmp", dir=d)
    try:
        with os.fdopen(fd, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
        os.chmod(tmp, 0o644)
        os.replace(tmp, path)
    except BaseException:
        try:
            os.unlink(tmp)
        except OSError:
            pass
        raise


def book_name(date: dt.date) -> str:
    return f"zpravy-{date.isoformat()}.book"


NAME_RE = re.compile(r"^zpravy-(\d{4})-(\d{2})-(\d{2})\.book$")


def cleanup(out_dir, keep_days, today):
    for n in os.listdir(out_dir):
        m = NAME_RE.match(n)
        if not m:
            continue
        d = dt.date(int(m[1]), int(m[2]), int(m[3]))
        if (today - d).days >= keep_days:
            os.unlink(os.path.join(out_dir, n))
            log.info("smazano stare vydani %s", n)


def generate(cfg, date=None, out_dir=None):
    tz = cfg["tz"]
    out_dir = out_dir or cfg["out_dir"]
    date = date or dt.datetime.now(tz).date()
    now_utc = dt.datetime.now(dt.timezone.utc)
    t0 = time.monotonic()

    fetcher = Fetcher(cfg)
    sections = []
    for name, url in cfg["feeds"]:
        sections.append((name, collect_feed(fetcher, name, url, cfg, now_utc)))

    text = build_book(date, sections, cfg)
    path = os.path.join(out_dir, book_name(date))
    write_atomic(path, text)
    write_atomic(os.path.join(out_dir, "latest.book"), text)
    cleanup(out_dir, cfg["keep_days"], date)
    n = sum(len(a) for _, a in sections)
    log.info("hotovo: %s, %d clanku, %d kB, %.0f s", path, n,
             len(text.encode("utf-8")) // 1024, time.monotonic() - t0)
    return path


# ---------------------------------------------------------------------------
#  PLANOVAC
# ---------------------------------------------------------------------------
def parse_hhmm(s):
    h, m = s.strip().split(":")
    return int(h), int(m)


def scheduler(cfg, lock):
    tz = cfg["tz"]
    hh, mm = parse_hhmm(cfg["run_at"])
    while True:
        now = dt.datetime.now(tz)
        today_run = now.replace(hour=hh, minute=mm, second=0, microsecond=0)
        have_today = os.path.exists(os.path.join(cfg["out_dir"], book_name(now.date())))
        if now >= today_run and not have_today:
            with lock:
                try:
                    generate(cfg)
                except Exception:
                    log.exception("vyroba vydani selhala, zkusim za 20 minut")
                    time.sleep(20 * 60)
                    continue
        nxt = today_run if now < today_run else today_run + dt.timedelta(days=1)
        # POZOR: rozdil dvou casu se stejnym tzinfo Python pocita "na zdi"
        # a letni cas ignoruje. Proto pres timestamp().
        sleep_s = max(30.0, nxt.timestamp() - time.time())
        log.info("dalsi vydani v %s (za %.0f min)", nxt.strftime("%Y-%m-%d %H:%M"), sleep_s / 60)
        # Spat po kouscich, at nevadi ani uspani hostitele
        while sleep_s > 0:
            time.sleep(min(sleep_s, 600))
            sleep_s = nxt.timestamp() - time.time()


# ---------------------------------------------------------------------------
#  HTTP SERVER
# ---------------------------------------------------------------------------
def make_handler(cfg, lock):
    out_dir = cfg["out_dir"]
    token = cfg["token"]

    class Handler(BaseHTTPRequestHandler):
        server_version = "ESPinkZpravy/1.0"

        def log_message(self, fmt, *args):
            log.info("%s %s", self.address_string(), fmt % args)

        def _authorized(self, q):
            if not token:
                return True
            got = ""
            auth = self.headers.get("Authorization", "")
            if auth.startswith("Bearer "):
                got = auth[7:].strip()
            elif "token" in q:
                got = q["token"][0]
            return hmac.compare_digest(got.encode(), token.encode())

        def _send(self, code, body: bytes, ctype="text/plain; charset=utf-8", head=False):
            self.send_response(code)
            self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-cache")
            self.end_headers()
            if not head:
                self.wfile.write(body)

        def _route(self, head):
            u = urlparse(self.path)
            q = parse_qs(u.query)
            path = u.path.rstrip("/") or "/"

            if path == "/health":
                return self._send(200, b"ok\n", head=head)
            if not self._authorized(q):
                return self._send(401, "Chybí nebo nesedí přístupový klíč.\n".encode(), head=head)

            if path == "/":
                files = sorted((n for n in os.listdir(out_dir) if NAME_RE.match(n)), reverse=True)
                body = "Vydání zpráv pro čtečku ESPink:\n\n" + \
                       "".join(f"{n}\t{os.path.getsize(os.path.join(out_dir, n)) // 1024} kB\n" for n in files)
                return self._send(200, body.encode(), head=head)

            if path == "/generate" and self.command == "POST":
                if not lock.acquire(blocking=False):
                    return self._send(409, "Vydání se právě vyrábí.\n".encode())
                try:
                    p = generate(cfg)
                finally:
                    lock.release()
                return self._send(200, f"Hotovo: {os.path.basename(p)}\n".encode())

            name = path.lstrip("/")
            if name == "latest.book" or NAME_RE.match(name):
                fp = os.path.join(out_dir, name)
                if not os.path.isfile(fp):
                    return self._send(404, "Vydání na tento den zatím není.\n".encode(), head=head)
                with open(fp, "rb") as f:
                    data = f.read()
                return self._send(200, data, head=head)

            return self._send(404, b"Nenalezeno.\n", head=head)

        def do_GET(self):
            self._route(False)

        def do_HEAD(self):
            self._route(True)

        def do_POST(self):
            self._route(False)

    return Handler


def serve(cfg):
    os.makedirs(cfg["out_dir"], exist_ok=True)
    lock = threading.Lock()
    threading.Thread(target=scheduler, args=(cfg, lock), daemon=True, name="planovac").start()
    httpd = ThreadingHTTPServer(("0.0.0.0", cfg["port"]), make_handler(cfg, lock))
    log.info("server na portu %d, vydani v %s, vyroba denne v %s, klic %s",
             cfg["port"], cfg["out_dir"], cfg["run_at"], "ANO" if cfg["token"] else "ne")
    httpd.serve_forever()


def main():
    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(levelname)s %(message)s")
    ap = argparse.ArgumentParser(description="Denni zpravy pro ctecku ESPink ve formatu .book")
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("serve", help="HTTP server + denni planovac")
    g = sub.add_parser("generate", help="jednorazove vyrobit vydani")
    g.add_argument("--date", help="datum vydani RRRR-MM-DD (vychozi dnes)")
    g.add_argument("--out", help="vystupni slozka (vychozi OUT_DIR)")
    a = ap.parse_args()

    cfg = load_config()
    if a.cmd == "serve":
        serve(cfg)
    else:
        d = dt.date.fromisoformat(a.date) if a.date else None
        print(generate(cfg, d, a.out))


if __name__ == "__main__":
    sys.exit(main())
