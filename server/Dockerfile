# Denni zpravy pro ctecku ESPink-4.26 (.book)
# Sestaveni:  docker build -t espink-zpravy .
# Spusteni:   docker run -d -p 8080:8080 -v zpravy:/data -e TOKEN=tajne espink-zpravy
FROM python:3.12-slim

ENV PYTHONDONTWRITEBYTECODE=1 \
    PYTHONUNBUFFERED=1 \
    OUT_DIR=/data \
    PORT=8080 \
    TZ_NAME=Europe/Prague \
    TZ=Europe/Prague \
    RUN_AT=05:30

WORKDIR /app
COPY requirements.txt .
RUN pip install --no-cache-dir -r requirements.txt

COPY zpravy.py .

# Bez roota. /data musi patrit uzivateli aplikace (pojmenovany svazek
# prevezme vlastnika z obrazu).
RUN useradd --system --uid 10001 --home /app app \
 && mkdir -p /data && chown app:app /data
USER app
VOLUME ["/data"]

EXPOSE 8080
HEALTHCHECK --interval=60s --timeout=5s --start-period=20s \
  CMD python -c "import urllib.request,os;urllib.request.urlopen('http://127.0.0.1:%s/health'%os.environ.get('PORT','8080'),timeout=4)" || exit 1

CMD ["python", "-u", "zpravy.py", "serve"]
