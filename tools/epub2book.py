#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
epub2book.py

Prevede EPUB do jednoducheho radkove orientovaneho formatu (.book),
ktery se snadno cte na ESP32/ESP32-S3 cteckou eknih.

Vystupni format (.book, cely soubor je UTF-8):
    T:Nazev knihy
    A:Autor
    C:Nazev kapitoly
    H:Podnadpis v kapitole
    Text odstavce jako jeden souvisly radek bez zalomeni.
    Dalsi odstavec...
    C:Dalsi kapitola
    ...

Prefixy radku:
    T:   titul knihy      (obvykle jednou na zacatku)
    A:   autor            (obvykle jednou na zacatku)
    C:   nazev kapitoly   (zacatek nove kapitoly, firmware muze udelat page break)
    H:   nadpis uvnitr    (h1..h6 uvnitr kapitoly)
    I:   obrazek          "I:<offset> <sirka> <vyska>" (viz nize)
    (bez prefixu) = bezny odstavec, jeden odstavec = jeden radek

Firmware si odstavce sam lame na sirku displeje. Diakritika zustava v UTF-8.

OBRAZKY (firmware 0.3.0 a novejsi, popis formatu v bookfmt.h)
    Obrazky se zmensi na textovou plochu (max. 436 x 700 px), prevedou
    na odstiny sedi, roztahne se kontrast a ditheringem se prevedou na
    1 bit (cerna/bila). Data jsou za textem v jednom souboru:
        [text][data obrazku]["RDRIMG01" | u32 textEnd | u32 delka dat]
    Starsi firmware takovy soubor otevre taky, jen na konci knihy ukaze
    par radku nesmyslu - proto pro nej pouzijte --no-images.

Zavislosti:
    pip install ebooklib beautifulsoup4 lxml pillow

Pouziti:
    python epub2book.py kniha.epub
    python epub2book.py kniha.epub -o vystup.book
    python epub2book.py *.epub            # davkove, kazdy epub -> stejnojmenny .book
    python epub2book.py --no-images kniha.epub
"""

import argparse
import io
import os
import posixpath
import re
import struct
import sys
import unicodedata
from urllib.parse import unquote

try:
    from ebooklib import epub
    import ebooklib
except ImportError:
    sys.exit("Chybi knihovna 'ebooklib'. Nainstaluj: pip install ebooklib beautifulsoup4 lxml")

try:
    from bs4 import BeautifulSoup
    try:                                  # XHTML z EPUBu cteme parserem HTML zamerne
        import warnings
        from bs4 import XMLParsedAsHTMLWarning
        warnings.filterwarnings("ignore", category=XMLParsedAsHTMLWarning)
    except ImportError:
        pass
except ImportError:
    sys.exit("Chybi knihovna 'beautifulsoup4'. Nainstaluj: pip install beautifulsoup4 lxml")

try:
    from PIL import Image, ImageOps
except ImportError:          # bez Pillow se obrazky jen vynechaji
    Image = None

# Musi odpovidat bookfmt.h ve firmwaru
IMG_MAX_W, IMG_MAX_H, IMG_MIN_SIDE = 436, 700, 24
IMG_MAGIC = b"RDRIMG01"


# ---------------------------------------------------------------------------
#  NAHRAZENI ZNAKU, KTERE FONT VE CTECCE NEOBSAHUJE
#
#  Fonty U8g2 s priponou _te maji glyfy s unicode 32 az 701 (plus par
#  doplnku jako euro). Ceska a anglicka typograficka interpunkce lezi v
#  bloku General Punctuation kolem 8200 az 8230, tedy mimo rozsah:
#      „ U+201E   “ U+201C   ” U+201D   ‘ U+2018   ’ U+2019
#      – U+2013   — U+2014   … U+2026   • U+2022
#  Font pro ne nema glyf a na displeji se nevykresli NIC.
#
#  Nahrazujeme je proto tim, co font zna. Typograficka krasa se ztrati,
#  ale text je citelny. Stejnou tabulku ma i firmware v textmap.h.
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
    0x00A0: " ",
    0x200B: "", 0x200C: "", 0x200D: "", 0x2060: "", 0xFEFF: "", 0x00AD: "",
}


def sanitize_for_display(s: str) -> str:
    """Nahradi znaky, ktere font ve ctecce neumi vykreslit."""
    out = []
    for ch in s:
        cp = ord(ch)
        if cp in REPLACE:
            out.append(REPLACE[cp])
        elif cp <= FONT_MAX_CP or cp in FONT_EXTRA:
            out.append(ch)
        else:
            out.append("?")   # neznamy znak, at je videt, ze neco chybi
    return "".join(out)


# Tagy, ktere povazujeme za nadpisy (dostanou prefix H:)
HEADING_TAGS = {"h1", "h2", "h3", "h4", "h5", "h6"}
# Blokove tagy, ktere ukoncuji odstavec
BLOCK_TAGS = {"p", "div", "li", "blockquote", "br", "figcaption"} | HEADING_TAGS
TEXT_BLOCKS = ["p", "div", "li", "blockquote", "figcaption"] + sorted(HEADING_TAGS)
IMAGE_TAGS = ["img", "image"]          # <image> je obrazek uvnitr <svg> (obalky)


def clean_text(s: str) -> str:
    """Normalizuje bile znaky a sjednoti Unicode do NFC."""
    # NFC slouceni (napr. rozlozena diakritika -> slozena) kvuli fontum na ESP32
    s = unicodedata.normalize("NFC", s)
    # Sjednoceni typografickych mezer a neviditelnych znaku na obycejnou mezeru
    s = s.replace("\u00a0", " ")   # nedelitelna mezera
    s = s.replace("\u200b", "")    # zero-width space
    s = s.replace("\ufeff", "")    # BOM
    # Vice bilych znaku -> jedna mezera, orez okraju
    s = re.sub(r"\s+", " ", s).strip()
    # Znaky, ktere font ve ctecce nezna, nahradit
    s = sanitize_for_display(s)
    return s


def image_src(el):
    """Odkaz na soubor obrazku z <img src> nebo <image xlink:href / href>."""
    for key in ("src", "xlink:href", "href"):
        v = el.get(key)
        if v:
            return v
    for k, v in el.attrs.items():          # jiny zapis jmenneho prostoru
        if k.endswith("href") and v:
            return v
    return None


def html_to_blocks(html: str, with_images: bool = False):
    """
    Prevede jeden XHTML dokument (kapitolu) na seznam bloku.
    Kazdy blok je dvojice (typ, text), typ = 'H' (nadpis), 'P' (odstavec)
    nebo 'I' (obrazek, text = odkaz z atributu src).
    """
    soup = BeautifulSoup(html, "lxml")

    # Odstranime veci, ktere do textu cist nechceme
    drop = ["script", "style", "head", "title"]
    if not with_images:
        drop += ["svg", "img", "figure"]
    for tag in soup(drop):
        tag.decompose()

    body = soup.body if soup.body else soup

    # <br> = mezera. Jinak se text bere bez oddelovacu: get_text(" ") by
    # vlozil mezeru na kazdou hranici znacky a ozdobna iniciala
    # <span>Z</span>a Tatrami by se rozpadla na "Z a Tatrami".
    for br in body.find_all("br"):
        br.replace_with(" ")

    blocks = []
    # Projdeme vsechny relevantni elementy v poradi dokumentu. Obrazek uvnitr
    # odstavce prijde az po jeho textu (potomek je v poradi za predkem).
    wanted = TEXT_BLOCKS + (IMAGE_TAGS if with_images else [])
    for el in body.find_all(wanted):
        if el.name in IMAGE_TAGS:
            src = image_src(el)
            if src and not src.startswith("data:"):
                blocks.append(("I", src))
            continue

        # Preskocime bloky, ktere obsahuji jen dalsi bloky (aby se text nezdvojil)
        if el.find(TEXT_BLOCKS):
            # Vyjimka: nadpis s vnorenym spanem je OK, ten deti-bloky nema
            if el.name not in HEADING_TAGS:
                continue

        text = clean_text(el.get_text())
        if not text:
            continue

        if el.name in HEADING_TAGS:
            blocks.append(("H", text))
        else:
            blocks.append(("P", text))

    # Fallback: kdyz jsme nic nenasli (neobvykla struktura), vezmeme cely text
    if not blocks:
        text = clean_text(body.get_text())
        if text:
            blocks.append(("P", text))

    return blocks


def get_metadata(book):
    """Vytahne titul a autora z EPUB metadat."""
    title = ""
    author = ""

    dc_title = book.get_metadata("DC", "title")
    if dc_title:
        title = clean_text(dc_title[0][0])

    dc_creator = book.get_metadata("DC", "creator")
    if dc_creator:
        author = clean_text(dc_creator[0][0])

    return title, author


def image_to_1bit(data: bytes):
    """
    Obrazek (JPEG, PNG, GIF...) -> (sirka, vyska, data 1 bit/px, 1 = cerna),
    nebo None, kdyz se nema pouzit. Stejny postup dela firmware (imgconv.h).
    """
    try:
        im = Image.open(io.BytesIO(data))
        im.load()
    except Exception:
        return None
    if getattr(im, "n_frames", 1) > 1:
        im.seek(0)                                   # animovany GIF -> 1. snimek
    # Pruhlednost na bile pozadi (e-ink je bily papir)
    if im.mode in ("RGBA", "LA") or (im.mode == "P" and "transparency" in im.info):
        im = im.convert("RGBA")
        bg = Image.new("RGBA", im.size, (255, 255, 255, 255))
        im = Image.alpha_composite(bg, im)
    im = im.convert("L")
    w, h = im.size
    if w < IMG_MIN_SIDE or h < IMG_MIN_SIDE:
        return None                                  # ozdoba, odrazka, mezera
    scale = min(IMG_MAX_W / w, IMG_MAX_H / h, 1.0)   # nezvetsovat
    if scale < 1.0:
        w, h = max(1, round(w * scale)), max(1, round(h * scale))
        im = im.resize((w, h), Image.LANCZOS)
    # Roztazeni kontrastu (1 % nejtmavsich a nejsvetlejsich pixelu oriznout)
    im = ImageOps.autocontrast(im, cutoff=1)
    # Floyd-Steinberg dithering na 1 bit. Pillow v rezimu "1" ma 1 = bila,
    # ctecka chce 1 = cerna, proto bity otocit.
    bw = im.convert("1", dither=Image.Dither.FLOYDSTEINBERG)
    raw = bytes(b ^ 0xFF for b in bw.tobytes())
    assert len(raw) == ((w + 7) // 8) * h
    return w, h, raw


def guard_line(t: str) -> str:
    """Odstavec nesmi vypadat jako prefix (T: A: C: H: I:). Mezeru nulove
    sirky firmware pri zobrazeni zahodi, prefix uz ale nepozna."""
    if len(t) >= 2 and t[1] == ":" and t[0] in "TACHI":
        return "\u200b" + t
    return t


def read_epub_tolerant(epub_path: str, verbose: bool = True):
    """
    epub.read_epub() spadne, kdyz manifest (content.opf) odkazuje na soubor,
    ktery v archivu chybi - to se u knih z webu stava. V takovem pripade
    se z kopie archivu v pameti vyradi polozky manifestu bez souboru.
    """
    try:
        return epub.read_epub(epub_path)
    except KeyError:
        pass
    import tempfile
    import zipfile
    src = zipfile.ZipFile(epub_path)
    names = set(src.namelist())
    container = src.read("META-INF/container.xml").decode("utf-8", "replace")
    m = re.search(r'full-path="([^"]+)"', container)
    opf_path = m.group(1) if m else next(n for n in names if n.endswith(".opf"))
    opf_dir = posixpath.dirname(opf_path)
    opf = src.read(opf_path).decode("utf-8", "replace")
    removed = []

    def keep(item):
        href = re.search(r'href="([^"]+)"', item.group(0))
        if not href:
            return item.group(0)
        target = posixpath.normpath(posixpath.join(opf_dir, unquote(href.group(1))))
        if target in names:
            return item.group(0)
        removed.append(target)
        return ""
    opf = re.sub(r"<(?:\w+:)?item\b[^>]*/>", keep, opf)
    if verbose and removed:
        print(f"  v archivu chybi {len(removed)} soubor(u) z manifestu, preskakuji: "
              + ", ".join(posixpath.basename(r) for r in removed[:5]), file=sys.stderr)
    with tempfile.NamedTemporaryFile(suffix=".epub", delete=False) as tmp:
        tmp_path = tmp.name
    try:
        with zipfile.ZipFile(tmp_path, "w") as dst:
            for info in src.infolist():
                data = opf.encode("utf-8") if info.filename == opf_path else src.read(info)
                dst.writestr(info, data)
        return epub.read_epub(tmp_path)
    finally:
        os.unlink(tmp_path)


def convert(epub_path: str, out_path: str, verbose: bool = True,
            with_images: bool = True) -> None:
    book = read_epub_tolerant(epub_path, verbose)
    title, author = get_metadata(book)

    if with_images and Image is None:
        print("Pozor: chybi knihovna Pillow (pip install pillow), obrazky se vynechaji.",
              file=sys.stderr)
        with_images = False
    blob = bytearray()
    images = {}                 # cesta v EPUBu -> radek "I:..." (stejny obrazek jen jednou)
    n_img = 0

    lines = []
    if title:
        lines.append("T:" + title)
    if author:
        lines.append("A:" + author)

    # Projdeme dokumenty ve spravnem cteci poradi (spine)
    chapter_count = 0
    for item_id, _ in book.spine:
        item = book.get_item_with_id(item_id)
        if item is None or item.get_type() != ebooklib.ITEM_DOCUMENT:
            continue

        html = item.get_content().decode("utf-8", errors="replace")
        blocks = html_to_blocks(html, with_images)
        if not blocks:
            continue
        doc_dir = posixpath.dirname(item.get_name())

        # Prvni nadpis v dokumentu bereme jako nazev kapitoly (prefix C:),
        # dalsi nadpisy jako H:. Kdyz zadny nadpis neni, kapitolu nezaklada.
        chapter_started = False
        # Obrazky pred prvnim nadpisem dokumentu (ilustrace kapitoly) se
        # podrzi a zapisou az ZA nadpis kapitoly - jinak by se ukazaly na
        # konci predchozi kapitoly, protoze C: zacina novou stranku.
        held = []
        for btype, text in blocks:
            if btype != "I" and held and not (btype == "H" and not chapter_started):
                lines.extend(held)           # dokument bez nadpisu: vratit na misto
                held = []
            if btype == "I":
                path = posixpath.normpath(posixpath.join(doc_dir, unquote(text.split("#")[0])))
                if path not in images:
                    images[path] = None
                    it = book.get_item_with_href(path)
                    res = image_to_1bit(it.get_content()) if it is not None else None
                    if res:
                        w, h, raw = res
                        images[path] = f"I:{len(blob)} {w} {h}"
                        blob += raw
                        n_img += 1
                    elif it is None and verbose:
                        print(f"  obrazek {path} v EPUBu chybi", file=sys.stderr)
                if images[path]:
                    (held if not chapter_started else lines).append(images[path])
                continue
            if btype == "H" and not chapter_started:
                lines.append("C:" + text)
                lines.extend(held)
                held = []
                chapter_started = True
                chapter_count += 1
            elif btype == "H":
                lines.append("H:" + text)
            else:
                lines.append(guard_line(text))

        lines.extend(held)                   # jen obrazky, zadny text

        # Kdyz dokument nezacal nadpisem, vlozime aspon oddelovac kapitoly
        # jen pokud uz nejaky text existuje (aby prvni nebyl prazdny)
        if not chapter_started and len(lines) > 0:
            # nova sekce bez nazvu - firmware muze udelat page break na prazdne C:
            pass

    # Zapis v UTF-8, LF konce radku (firmware cte po \n). S obrazky za
    # textem nasleduji jejich data a paticka (viz bookfmt.h).
    text = ("\n".join(lines) + "\n").encode("utf-8")
    tmp = out_path + ".tmp"
    with open(tmp, "wb") as f:
        f.write(text)
        if blob:
            f.write(blob)
            f.write(IMG_MAGIC + struct.pack("<II", len(text), len(blob)))
    os.replace(tmp, out_path)

    if verbose:
        size_kb = os.path.getsize(out_path) / 1024.0
        extra = f", {n_img} obrazku" if n_img else ""
        print(f"OK: {os.path.basename(epub_path)} -> {os.path.basename(out_path)} "
              f"({chapter_count} kapitol, {len(lines)} radku{extra}, {size_kb:.1f} kB)")


def main():
    ap = argparse.ArgumentParser(
        description="Prevede EPUB na jednoduchy .book format pro ESP32 ctecku."
    )
    ap.add_argument("inputs", nargs="+", help="Vstupni .epub soubor(y)")
    ap.add_argument("-o", "--output", help="Vystupni soubor (jen pri jednom vstupu)")
    ap.add_argument("--no-images", action="store_true",
                    help="obrazky vynechat (pro firmware starsi nez 0.3.0)")
    args = ap.parse_args()

    if args.output and len(args.inputs) > 1:
        sys.exit("Volbu -o lze pouzit jen s jednim vstupnim souborem.")

    for epub_path in args.inputs:
        if not os.path.isfile(epub_path):
            print(f"Preskakuji (neexistuje): {epub_path}", file=sys.stderr)
            continue
        if args.output:
            out_path = args.output
        else:
            base = os.path.splitext(epub_path)[0]
            out_path = base + ".book"
        try:
            convert(epub_path, out_path, with_images=not args.no_images)
        except Exception as e:
            print(f"CHYBA u {epub_path}: {e}", file=sys.stderr)


if __name__ == "__main__":
    main()
