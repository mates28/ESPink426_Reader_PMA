# Server se zprávami pro čtečku

Malá služba v Pythonu. Každé ráno projde RSS zdroje, stáhne články, vytáhne
z nich čistý text (bez navigace, reklam a komentářů) a uloží soubor
`zpravy-RRRR-MM-DD.book`. Zároveň běží jednoduchý HTTP server, ze kterého si
soubor stáhne čtečka.

```
T:Zprávy 1. 12. 2026
A:ČT24 · iROZHLAS · Seznam Zprávy
C:Přehled                ← seznam titulků (vypnete OVERVIEW=0)
C:ČT24                   ← každý zdroj = kapitola, začíná na nové stránce
H:Titulek článku         ← každý článek = nadpis
7:15                     ← čas vydání
Perex a odstavce článku...
```

Znaky, které font ve čtečce nemá (typografické uvozovky, pomlčky, výpustka),
se nahrazují stejnou tabulkou jako ve firmwaru (`textmap.h`). Emoji se
zahazují. Text je v NFC, takže diakritika se zobrazí správně.

## Proměnné prostředí

| Proměnná | Výchozí | Význam |
|---|---|---|
| `FEEDS` | ČT24, iROZHLAS, Seznam Zprávy | zdroje `Název\|URL`, jeden na řádek nebo oddělené `;` |
| `RUN_AT` | `05:30` | kdy vyrábět vydání (místní čas) |
| `TZ_NAME` | `Europe/Prague` | časové pásmo |
| `MAX_PER_FEED` | `12` | článků z jednoho zdroje |
| `MAX_AGE_HOURS` | `24` | starší články se přeskočí |
| `KEEP_DAYS` | `14` | kolik dní vydání nechat na serveru |
| `OVERVIEW` | `1` | kapitola Přehled s titulky na začátku |
| `TOKEN` | *(prázdné)* | přístupový klíč; když je nastaven, server chce `Authorization: Bearer <TOKEN>` (nebo `?token=`) |
| `PORT` | `8080` | port HTTP serveru |
| `OUT_DIR` | `/data` | kam ukládat vydání |
| `REQUEST_DELAY` | `0.7` | pauza mezi požadavky na weby (s) |

Výchozí zdroje:

```
ČT24|https://ct24.ceskatelevize.cz/rss/hlavni-zpravy
iROZHLAS|https://www.irozhlas.cz/rss/irozhlas
Seznam Zprávy|https://www.seznamzpravy.cz/rss
```

## Adresy

| Adresa | Co vrací |
|---|---|
| `/zpravy-2026-12-01.book` | vydání z daného dne (404, když ještě není) |
| `/latest.book` | poslední vydání |
| `/` | seznam vydání |
| `/health` | `ok` (bez klíče, pro healthcheck) |
| `POST /generate` | vyrobí dnešní vydání hned |

## Spuštění

Lokálně bez Dockeru:

```
pip install -r requirements.txt
OUT_DIR=./data python zpravy.py generate      # jednorázově
OUT_DIR=./data TOKEN=tajne python zpravy.py serve
```

Docker:

```
docker build -t espink-zpravy .
docker run -d --name zpravy -p 8080:8080 -v zpravy:/data -e TOKEN=tajne espink-zpravy
curl -H "Authorization: Bearer tajne" http://localhost:8080/latest.book | head
```

Nebo `docker compose up -d --build` (v `docker-compose.yml` přepište `expose`
na `ports: ["8080:8080"]`).

## Nasazení v Coolify

1. **+ New → Resource → Public/Private Repository** a vyberte fork.
2. **Build Pack: Dockerfile**, **Base Directory: `/server`**,
   **Ports Exposes: `8080`**.
3. **Environment Variables:** `TOKEN` (zaškrtnout jako tajnou), případně
   `RUN_AT`, `FEEDS`, `MAX_PER_FEED`.
4. **Persistent Storage → + Add → Volume**, cíl `/data`. Bez něj vydání
   zmizí s každým nasazením.
5. **Domains:** např. `https://zpravy.example.cz`. Coolify zařídí certifikát
   Let's Encrypt, kterému čtečka věří (má v sobě kořeny ISRG Root X1 a X2).
6. **Deploy.** Po startu, když je už po `RUN_AT`, se dnešní vydání vyrobí
   hned. Průběh je vidět v logu kontejneru.

Alternativně build pack **Docker Compose** se souborem `server/docker-compose.yml`.

Server potřebuje **odchozí přístup na internet** (RSS a články) a čtečka na
něj musí dosáhnout z domácí WiFi. Služba běžící jen ve školní síti, nebo
v kontejneru bez odchozího spojení, fungovat nebude.

## Nastavení ve čtečce

Ve webovém portálu čtečky (PUSH 5 s při zapnutí), karta **Zprávy**:

- **Adresa serveru:** `https://zpravy.example.cz/` (lomítko na konci = čtečka
  si doplní `zpravy-RRRR-MM-DD.book`)
- **Přístupový klíč:** hodnota `TOKEN`
- **Stahovat automaticky** a čas, např. `6:00` (víc než `RUN_AT`)

## Autorská práva

Server stahuje celé články. Je to v pořádku pro vlastní čtení, ale vydání
**nezveřejňujte**: nastavte `TOKEN` a adresu nikam nedávejte. Například Seznam
Zprávy v podmínkách zakazují další šíření obsahu bez souhlasu.
