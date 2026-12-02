# Čtečka eknih na ESPink 4.26

Firmware, který z vývojové desky **LaskaKit ESPink-4.26** udělá čtečku
elektronických knih. Knihy nahrajete přes WiFi z prohlížeče nebo přímo na
microSD kartu, EPUB si čtečka převede sama a čte se třemi tlačítky na desce.

Navrhl [chiptron.cz](https://chiptron.cz).

## Co potřebujete

- **[LaskaKit ESPink-4.26 ESP32-S3 e-Paper](https://www.laskakit.cz/laskakit-espink-4-26-esp32-s3-e-paper/)**
  s displejem 4,26" 800 × 480
- **microSD kartu** do 32 GB, naformátovanou na FAT32
- **LiPol baterii** s konektorem JST-PH
- USB-C kabel

Karty nad 32 GB se z výroby dodávají jako exFAT a čtečka je nepřečte.
Přeformátujte je na FAT32.

---

# Pro začátečníky

Nemusíte nic programovat. Stačí nahrát hotový soubor a vložit kartu.

## Nahrání firmwaru

Použijte náš webový nástroj **[esp32flasher.chiptron.cz](https://esp32flasher.chiptron.cz)**.
Běží přímo v prohlížeči, nic se neinstaluje.

1. Stáhněte si soubor `ESPink426_Reader.bin` z tohoto repozitáře.
2. Otevřete [esp32flasher.chiptron.cz](https://esp32flasher.chiptron.cz)
   v prohlížeči **Chrome nebo Edge**. Firefox a Safari to neumí.
3. Připojte desku k počítači USB-C kabelem.
4. Klikněte na **Připojit** a v okně vyberte port desky.
5. Vyberte stažený soubor `.bin`.
6. Klikněte na **Nahrát** a počkejte, než se to dokončí.
7. Odpojte a znovu připojte napájení.

Když se deska v seznamu portů neobjeví, zkuste jiný USB-C kabel. Některé
kabely vedou jen napájení, ne data.

## Příprava karty

Na kartě vytvořte složku `books`. Do ní patří knihy. Kartu pak zasuňte do
čtečky.

## Jak dostat knihy do čtečky

Máte dvě možnosti a obě končí stejně, tedy souborem na kartě.

**Přes kartu.** Vyndejte kartu, zasuňte ji do počítače a nakopírujte knihy do
složky `books`. Funguje `.epub` i `.book`.

**Přes WiFi.** Podržte tlačítko PUSH pět sekund při zapnutí čtečky. Na
displeji se objeví, kam se připojit. Otevřete v prohlížeči uvedenou adresu a
knihy nahrajete přetažením do stránky. Čtečka je uloží na kartu, takže
výsledek je stejný, jako byste kartu vyndali.

## Ovládání

Deska má tři tlačítka. Ovládání má tři úrovně.

**Záložky** se přepínají tlačítky UP a DOWN. Jsou tři: Rozečteno,
Nepřečteno a Přečteno. Krátký stisk PUSH vstoupí do seznamu.

**Seznam knih** se prochází tlačítky UP a DOWN, držením se posouvá rychleji.
Krátký stisk PUSH otevře knihu, dlouhý stisk vrátí na záložky.

**Čtení** se listuje tlačítky UP a DOWN. Krátký stisk PUSH mění velikost
písma, dlouhý stisk vrátí do seznamu.

Dlouhý stisk znamená podržení na dvě sekundy.

U každé knihy vidíte, kolik procent máte přečteno. Pozice se ukládá po každé
stránce, takže po vypnutí pokračujete tam, kde jste skončili.

## Formáty knih

Čtečka čte vlastní formát `.book`. Je to obyčejný text v UTF-8, kde každý
řádek je jeden odstavec.

**EPUB nahrajete taky.** Při prvním otevření si ho čtečka převede sama, což
trvá 5 až 10 sekund podle velikosti. Na kartě pak leží oba soubory, v seznamu
se ale zobrazí jen výsledek.

## Obrázky

Knihy můžou mít obrázky: ilustrace, obálku, mapy, schémata. Displej je
černobílý, takže každý obrázek se při převodu zmenší na šířku textu
(nejvýš 436 × 700 px), roztáhne se mu kontrast a ditheringem se převede
na černé a bílé body. Kresby a ilustrace vypadají dobře, fotky jsou zrnité
jako v novinách. Obrázek, který se nevejde pod text, začne na další
stránce. Ilustrace na začátku kapitoly se dá pod její nadpis.

Obrázky převádí:

- **čtečka sama** při převodu EPUB, pokud má desku s PSRAM (verze 1.4,
  modul ESP32-S3-WROOM-1-N16R8, 8 MB). Umí JPEG a PNG. Převod knihy
  s obrázky trvá déle, zhruba sekundu na obrázek. Progresivní JPEG zvládne
  jen v hrubším rozlišení. GIF, WebP a SVG vynechá.
- **skript `tools/epub2book.py`** na počítači. Umí všechny běžné formáty
  a je rychlejší. Hodí se pro desky bez PSRAM nebo pro hodně obrázků.

Bez PSRAM čtečka obrázky při převodu jen vynechá, knihy převedené na
počítači ale zobrazí.

Data obrázků jsou za textem ve stejném souboru `.book` (popis v
`bookfmt.h`). Kniha se proto dál nahrává, maže a přesouvá jako jeden
soubor. Starší firmware takový soubor otevře, jen na konci knihy ukáže pár
řádků nesmyslů. Pro něj je přepínač `epub2book.py --no-images`.

## Nahrávání knih přes WiFi podrobně

Podržte PUSH pět sekund při zapnutí, nebo v menu (podržet PUSH na
záložkách) zvolte **WiFi, knihy a nastavení**. Na displeji se objeví, kam
se připojit.

Když máte uloženou domácí síť, čtečka se připojí k ní a ukáže IP adresu.
Jinak vytvoří vlastní hotspot a ukáže název sítě i heslo. Na telefonu se
stránka většinou otevře sama.

Na stránce nahrajete knihy přetažením nebo výběrem, smažete je, označíte jako
přečtené a nastavíte velikost písma i dobu do uspání. Domácí síť si můžete
vybrat ze seznamu dostupných, nemusíte psát název ručně.

Režim ukončíte tlačítkem na stránce nebo podržením PUSH na dvě sekundy.
Sám se vypne po pěti minutách nečinnosti, dlouhé nahrávání ho nepřeruší.

## Teplota a vlhkost

Ve stavovém řádku dole je vedle baterie teplota a vlhkost z čidla SHT40,
které je na desce. Hodnota se obnovuje při překreslení, nejvýš jednou za
20 sekund.

Elektronika v krabičce čidlo trochu ohřívá. Ve webovém portálu proto
v kartě **Teplota a vlhkost** zadejte, kolik ukazuje teploměr v místnosti,
a stiskněte **Spočítat a uložit**. Korekci čtečka spočítá sama. Jde ji zadat
i přímo (skutečná − naměřená, např. `-2,5`) nebo upravit tlačítky −0,5,
+0,5 a ±. Vlhkost se přepočítá sama.

## Zprávy

Čtečka si umí každé ráno stáhnout zprávy jako obyčejnou knihu
`zpravy-RRRR-MM-DD.book`. Soubor vyrábí malý server ze složky `server/`
(návod v [server/README.md](server/README.md)).

**Menu** otevřete podržením PUSH na záložkách. Položka **WiFi, knihy
a nastavení** spustí webový portál, kde se ukládá domácí WiFi. Položka
**Stáhnout zprávy**
se připojí k uložené domácí WiFi, stáhne dnešní vydání a vypne WiFi. Po
stisku tlačítka se otevře seznam knih, ve kterém jsou zprávy vybrané.

**Automaticky:** ve webovém portálu v kartě **Zprávy** vyplňte adresu
serveru, případně klíč, zaškrtněte automatické stahování a zvolte čas.
Čtečka se pak v ten čas sama probudí, zprávy stáhne, starší vydání smaže
a zase usne. Na obrazovce uspání je vidět, kdy se zprávy stáhnou příště.

Několik věcí, které je dobré vědět:

- Je potřeba uložená domácí WiFi a baterie nad 3,6 V.
- Tlačítko RESET smaže čipu hodiny. Proto se čtečka po čtení před uspáním
  na pár sekund připojí k WiFi a nastaví si čas. Jinak by nevěděla, kdy se
  má probudit.
- Hodiny v hlubokém spánku se za den rozejdou o několik minut. Po každém
  probuzení se čas znovu nastaví z internetu.
- Když stažení selže, čtečka to zkusí ještě dvakrát po 30 minutách.

## Úspora energie

Při čekání na stisk je deska v light sleepu. Po nastavené době nečinnosti,
ve výchozím stavu po pěti minutách, přejde do deep sleepu. Z něj ji probudí
tlačítko RESET nebo vypnutí a zapnutí napájení. Při zapnutém automatickém
stahování zpráv ji navíc v nastavený čas probudí časovač.

Tlačítka UP, PUSH a DOWN jsou na pinech, které nejsou v RTC doméně, takže
z deep sleepu čtečku probudit nemohou. Je to omezení desky, ne firmwaru.

WiFi i Bluetooth jsou při čtení vypnuté. WiFi se zapne jen v režimu
nahrávání knih a při stahování zpráv.

Čtečka hlídá napětí baterie. Pod 3,5 V se uspí a uloží pozici, aby se
článek nepodvybil. Režim nahrávání se nespustí pod 3,6 V, protože WiFi má
proudové špičky přes 300 mA.

Deska má vypínač. Můžete ji vypnout kdykoli, zápisy na kartu jsou dělané tak,
aby to nevadilo.

---

# Pro pokročilé

## Překlad v Arduino IDE

Nainstalujte podporu ESP32 a tyto knihovny:

- **GxEPD2**
- **Adafruit GFX Library**
- **U8g2_for_Adafruit_GFX**
- **JPEGDEC** a **PNGdec** (Larry Bank), pro převod obrázků ve čtečce.
  Bez nich nastavte v `config.h` `RDR_IMG_DECODE 0`.

Nastavení desky:

| Položka | Hodnota |
|---|---|
| Board | ESP32S3 Dev Module |
| Flash Size | 16MB |
| Partition Scheme | 16M Flash (3MB APP/9.9MB FATFS) |
| USB CDC On Boot | **Disabled** |
| PSRAM | **OPI PSRAM** (pro obrázky, deska v1.4 ji má) |

Poslední položka je důležitá. Deska nemá nativní USB, sériová linka jde přes
převodník. Při zapnutém CDC zůstane sériový monitor němý.

Pokud vám IDE hlásí, že je skeč příliš velký, máte špatně Partition Scheme.
Výchozí schéma dává aplikaci jen 1,2 MB, což nestačí.

Když IDE hlásí, že našlo víc knihoven `SD.h`, smažte samostatnou knihovnu SD
ze složky `Arduino15/libraries`. Ta z jádra ESP32 je správná.

## Překlad v PlatformIO

V kořeni repozitáře je `platformio.ini`. Stačí otevřít složku ve VS Code
s rozšířením PlatformIO, nebo z příkazové řádky:

```
pio run                         # přeložit
pio run -t upload -t monitor    # nahrát a otevřít sériovou linku
```

Nastavení odpovídá tabulce pro Arduino IDE výše (16 MB, 3 MB aplikace,
OPI PSRAM, CDC vypnuté). Používá se platforma
[pioarduino](https://github.com/pioarduino/platform-espressif32)
s Arduino core 3.3.11, protože oficiální platforma v PlatformIO zůstala
u starého core 2.x. Knihovny se stáhnou samy.

Zdrojáky jsou ve složce `ESPink426_Reader/`. Program je v `main.cpp`,
soubor `ESPink426_Reader.ino` je prázdný obal, aby šel projekt dál otevřít
i v Arduino IDE. Kdo přidá funkci volanou dřív, než je definovaná, musí
doplnit její prototyp na začátek `main.cpp` (Arduino IDE to dřív dělalo
samo).

Zkušebně jde přeložit i Arduino core 4.x: `pio run -e espink426_core4`.

## Převod EPUB na počítači

Čtečka si EPUB převede sama, ale u knih s netypickou strukturou se to nemusí
povést. Pro takové případy je ve složce `tools` skript pro počítač.

```
pip install ebooklib beautifulsoup4 lxml pillow
python epub2book.py kniha.epub
python epub2book.py --no-images kniha.epub   # bez obrázků, pro starší firmware
```

Vedle vstupu vznikne `kniha.book`, který zkopírujete na kartu do složky
`books`. Skript zvládne i více souborů najednou:

```
python epub2book.py C:\knihy\*.epub
```

Skript čte pořadí kapitol ze souboru `content.opf`, odstraňuje značky,
skripty a styly, převádí HTML entity a normalizuje českou diakritiku do
složené podoby. Obrázky převede stejně jako čtečka (Pillow). Když manifest
odkazuje na soubor, který v archivu chybí (u knih z webu časté), položku
přeskočí. Ta poslední věc je důležitá, protože rozložená diakritika
by se na displeji zobrazila bez háčků.

## Ladicí výpisy

V souboru `config.h` je přepínač:

```c
#define RDR_DEBUG_SERIAL  1
```

Čtečka pak vypisuje na sériovou linku průběh startu, stisky tlačítek, dobu
sazby i překreslení a průběh konverze EPUB. Rychlost 115200 baud.

## Nastavení, které se dá měnit

Vše podstatné je v `config.h`:

| Konstanta | Význam |
|---|---|
| `RDR_ROTATION` | otočení displeje |
| `RDR_EPD_SPI_HZ` | takt SPI pro displej, výchozí 10 MHz |
| `RDR_FULL_REFRESH_EVERY` | po kolika překresleních plný refresh |
| `RDR_USE_LIGHT_SLEEP` | 0 přepne na polling, když by light sleep zlobil |
| `RDR_IDLE_TIMEOUT_MS` | výchozí doba do uspání |
| `RDR_FONT_BODY_S/M/L` | fonty pro tři velikosti písma |
| `RDR_SHT_ENABLED` | 0 vypne teplotu a vlhkost |
| `RDR_SHT_MIN_INTERVAL_MS` | jak často nejvýš měřit |
| `RDR_NEWS_RETRY_MIN`, `RDR_NEWS_RETRIES` | opakování neúspěšného stažení zpráv |
| `RDR_TZ`, `RDR_NTP1/2` | časové pásmo a NTP servery |
| `RDR_NEWS_TLS_INSECURE` | 1 = neověřovat certifikát serveru (jen ladění) |
| `RDR_IMG_DECODE` | 0 = nepřekládat převod obrázků (bez JPEGDEC a PNGdec) |

Fonty musí být varianty `_te`. Varianty `_tf` pokrývají jen Latin-1 a české
háčky a kroužky by v nich chyběly.

Ani `_te` ale nestačí na všechno. Obsahují glyfy s unicode 32 až 701, takže
typografická interpunkce jako uvozovky, pomlčka nebo výpustka v nich není.
Tyto znaky se proto při konverzi i při čtení nahrazují za ASCII ekvivalenty,
tabulka je v `textmap.h`. Neznámý znak mimo rozsah se nahradí otazníkem, aby
bylo vidět, že něco chybí.

## Formát .book

Textový soubor v UTF-8. Každý řádek je jeden odstavec. Prefixy určují typ:

```
T:Název knihy
A:Autor
C:Název kapitoly
H:Nadpis uvnitř kapitoly
Běžný odstavec bez prefixu.
I:35970 436 327
```

`I:` je obrázek: posun dat od začátku bloku obrázků, šířka a výška. Data
(1 bit na pixel) a krátká patička jsou za textem, podrobně v `bookfmt.h`.

Čtečka si text sama láme na řádky podle zvolené velikosti písma, takže
odstavce nemají mít vlastní zalomení.

## Odkazy

- Deska: [LaskaKit ESPink-4.26](https://www.laskakit.cz/laskakit-espink-4-26-esp32-s3-e-paper/)
- microSD karty a LiPol baterie: [laskakit.cz](https://www.laskakit.cz)
- Nahrání firmwaru: [esp32flasher.chiptron.cz](https://esp32flasher.chiptron.cz)
