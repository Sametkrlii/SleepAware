#include "bagimsiz.h"

#include <HTTPClient.h>
#include <LittleFS.h>
#include <ESP_SSLClient.h>
#include <NetworkClient.h>
#include <Preferences.h>
#include <WebServer.h>
#include <cJSON.h>

const char *const havaSehirleri[HAVA_SEHIR_ADEDI] = {
  "Istanbul", "Ankara", "Izmir", "Bursa", "Antalya", "Adana", "Trabzon"
};
QueueHandle_t havaIstekleri = nullptr;
QueueHandle_t havaSonuclari = nullptr;

namespace {
constexpr long GUN_SANIYE = 86400;
constexpr int SAKLAMA_GUNU = 9;
constexpr size_t HAVA_YANIT_SINIRI = 10000;
// ISRG Root YR, https://letsencrypt.org/certs/gen-y/root-yr.pem
constexpr char HAVA_KOK_SERTIFIKASI[] = R"PEM(-----BEGIN CERTIFICATE-----
MIIFKTCCAxGgAwIBAgIRAOxGNJNgz0sP+KmC2Tqpyj0wDQYJKoZIhvcNAQELBQAw
LjELMAkGA1UEBhMCVVMxDTALBgNVBAoTBElTUkcxEDAOBgNVBAMTB1Jvb3QgWVIw
HhcNMjUwOTAzMDAwMDAwWhcNNDUwOTAyMjM1OTU5WjAuMQswCQYDVQQGEwJVUzEN
MAsGA1UEChMESVNSRzEQMA4GA1UEAxMHUm9vdCBZUjCCAiIwDQYJKoZIhvcNAQEB
BQADggIPADCCAgoCggIBANvGJnN78CTJdWL3+eGfsLN5TrNBJs+VH9hRXqRbwxu9
sGNiB0BD1fcOxbSUQCJIM1xE13Db+5Cw1w0s0EBYsvuIP/6joF0w8cuImbgR1OGg
YbSQ4OpzI+DG8SGuTlcE873OCS+kh3srlo6vl43M5OJg4Aeo1sfHp6kTJDoIiFBN
JAY+OKfX/FUvYKuhjT+no49lmqmupSBI5PkBQiqrEGtWU5uxU/cQWHGu8jSjFBzn
ZqvbNPLMXMLFxCb3WTfrJBXXjqvWG+v4bjzxjjeAtOlU7qarRDvNOyAuQYLln904
M+faKx8hnLCpJ15ZqaEgcNlY+9MMWcC5yvL2A2j3l9+2buggZX+dOE91zYmIdawT
vSZuVvlbRrAlLxIB6pwMBjneXCjYQ8+3BCCjssbSNpZU3hTcBDdhfAlEDlYr6pEa
tnMdmDT5BqnKC92bd0EhM1fbLHioLccLCuievT8ZkPhZrq7Mii7gNXAcUEAR8+lz
Yal+9zTg7C5DALyVOeG/CqfRAMn1KSHCR0NSA6P8tn/mGRlnCct5rtVCLnVySVpU
6H1qGg3DgTOuskf8eahTMiYbI5ezPJmO5ertalskQ1utp74+eDy92PI4ftHKTbq9
IWhH4YZKh3WnJEIt+oQvlYZbY8tpEroKrFB6PFGzrJIDRyts4HqvuH52RFj2zv/B
AgMBAAGjQjBAMA4GA1UdDwEB/wQEAwIBBjAPBgNVHRMBAf8EBTADAQH/MB0GA1Ud
DgQWBBTe51tg0CJtQCh9Pw0B/qS1UrRRlDANBgkqhkiG9w0BAQsFAAOCAgEAWHnf
713Bdkq7t5yN2dNIgQakUb94X9WuyhMEHHkgx4oDpSUlnG0w4g94MoqaEUE31ZjR
LU7L5LD1g9ujFHTQu8AD215AHMVQFbm6j8hQxdXHAzDajFNQnOlDJrLjzIx176oy
AjvUtejZx2NNmdb5fd0WGVGsCdoAJ3N8ozo7ajE8t6vfxStZb4BQ9WYJGHUDrv2N
i5tJF6CNiPnlzs3BUfECRbE4JSk+jvy8+VoGiFE8qsH/j78x2fjgQhAQFV7P7Zxy
dBTZ1wEkNpZNW2qnaK1SKBLa+xf6E06YRIq5uaI+HWH8SY1y5VbRgzq40EKg3yxP
06fz+uYAUIFJoLNfhwRCc3Q6pQVuMX3yAjHAes4gk4moGcLQ5p7HAh39yeylZc1J
41sx/jKwLIkPE6Rr1Nf4pxdsxf9SA4yOEiAkDgq04DVxn8hgYFdUtBCuiuVC2heA
EiqVEa+8QZjuw8Gj0EbHXcRd1nInvGqRS1o9Is7YBdQN57X1AYveGBNNqjICSb7c
awuw1EawTDrs13VUlJVEsbQ0/O/1aaV73mCdOQ8azqL2KTv1Ewu1xbquE2S+kdQU
To9TUwat3wUA6cwXh1EfpS/3fJ0aGah5hdpRyoCLDlsSn8tkrjMfFFX0viC+GxHc
sI1ANRYvqSFC2X1VRZfDg+wD6E21BccmifG4yWc=
-----END CERTIFICATE-----
)PEM";
constexpr const char *KOORDINATLAR[] = {
  "latitude=41.01&longitude=28.98", "latitude=39.93&longitude=32.86",
  "latitude=38.42&longitude=27.14", "latitude=40.19&longitude=29.06",
  "latitude=36.90&longitude=30.70", "latitude=37.00&longitude=35.32",
  "latitude=41.00&longitude=39.73"
};
bool gecmisHazir = false;
time_t sonKayit = 0;

double sayi(const cJSON *deger) {
  return cJSON_IsNumber(deger) ? deger->valuedouble : NAN;
}

double alan(const cJSON *nesne, const char *ad) {
  return sayi(cJSON_GetObjectItemCaseSensitive(nesne, ad));
}

bool havaYanitiniOku(const String &metin, InternetHavasi &hava) {
  cJSON *belge = cJSON_Parse(metin.c_str());
  if (!belge) return false;
  const cJSON *anlik = cJSON_GetObjectItemCaseSensitive(belge, "current");
  const cJSON *gunluk = cJSON_GetObjectItemCaseSensitive(belge, "daily");
  const cJSON *saatlik = cJSON_GetObjectItemCaseSensitive(belge, "hourly");
  const double anlikZaman = alan(anlik, "time");
  const double kod = alan(anlik, "weather_code");
  const double gunduz = alan(anlik, "is_day");
  hava.sicaklik = alan(anlik, "temperature_2m");
  hava.hissedilen = alan(anlik, "apparent_temperature");
  hava.ruzgar = alan(anlik, "wind_speed_10m");
  hava.enYuksek = sayi(cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(gunluk, "temperature_2m_max"), 0));
  hava.enDusuk = sayi(cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(gunluk, "temperature_2m_min"), 0));
  bool gecerli = anlikZaman > 1704067200 && anlikZaman < 4102444800LL && kod >= 0 && kod <= 99 &&
                 (gunduz == 0 || gunduz == 1) && isfinite(hava.sicaklik) &&
                 isfinite(hava.hissedilen) && isfinite(hava.ruzgar) && hava.enDusuk <= hava.enYuksek;
  if (gecerli) {
    hava.zaman = static_cast<time_t>(anlikZaman);
    hava.kod = static_cast<int>(kod);
    hava.gunduz = static_cast<int>(gunduz);
    const cJSON *zamanlar = cJSON_GetObjectItemCaseSensitive(saatlik, "time");
    const cJSON *sicakliklar = cJSON_GetObjectItemCaseSensitive(saatlik, "temperature_2m");
    const cJSON *kodlar = cJSON_GetObjectItemCaseSensitive(saatlik, "weather_code");
    const cJSON *gunduzler = cJSON_GetObjectItemCaseSensitive(saatlik, "is_day");
    const cJSON *yagislar = cJSON_GetObjectItemCaseSensitive(saatlik, "precipitation_probability");
    const time_t simdi = time(nullptr);
    int adet = 0;
    for (int i = 0; i < cJSON_GetArraySize(zamanlar) && adet < HAVA_SAAT_ADEDI; ++i) {
      double zaman = sayi(cJSON_GetArrayItem(zamanlar, i));
      double sicaklik = sayi(cJSON_GetArrayItem(sicakliklar, i));
      double durum = sayi(cJSON_GetArrayItem(kodlar, i));
      double geceGunduz = sayi(cJSON_GetArrayItem(gunduzler, i));
      double yagis = sayi(cJSON_GetArrayItem(yagislar, i));
      if (!(zaman > simdi && zaman < simdi + 2 * GUN_SANIYE && isfinite(sicaklik) &&
            durum >= 0 && durum <= 99 && (geceGunduz == 0 || geceGunduz == 1))) continue;
      hava.saatler[adet++] = {static_cast<time_t>(zaman), static_cast<float>(sicaklik),
                            static_cast<int>(durum), static_cast<int>(geceGunduz),
                            yagis >= 0 && yagis <= 100 ? static_cast<int>(yagis) : -1};
    }
    gecerli = adet >= 3;
  }
  cJSON_Delete(belge);
  return gecerli;
}

// Adapt the BearSSL client to Arduino-ESP32 HTTPClient without reimplementing HTTP.
class HavaHttpsIstemcisi : public NetworkClient {
 public:
  HavaHttpsIstemcisi() {
    tls.setClient(&tcp);
    tls.setCACert(HAVA_KOK_SERTIFIKASI);
    tls.setX509Time(static_cast<uint32_t>(time(nullptr)));
    // Open-Meteo negotiates 4 KiB TLS fragments, leaving heap for BLE and the Wi-Fi AP.
    tls.setBufferSizes(4096, 512);
    tls.setHandshakeTimeout(8);
  }

  int connect(const char *host, uint16_t port, int32_t timeout) override {
    tcp.setConnectionTimeout(timeout);
    return tls.connect(host, port, timeout);
  }
  size_t write(uint8_t value) override { return tls.write(value); }
  size_t write(const uint8_t *data, size_t size) override { return tls.write(data, size); }
  int available() override { return tls.available(); }
  int read() override { return tls.read(); }
  int read(uint8_t *data, size_t size) override { return tls.read(data, size); }
  size_t readBytes(char *data, size_t size) override { return Stream::readBytes(data, size); }
  int peek() override { return tls.peek(); }
  void stop() override { tls.stop(); }
  uint8_t connected() override { return tls.connected(); }

 private:
  NetworkClient tcp;
  ESP_SSLClient tls;
};

void havaGorevi(void *) {
  for (;;) {
    HavaIstegi is;
    xQueueReceive(havaIstekleri, &is, portMAX_DELAY);
    InternetHavasi istek;
    istek.sehir = is.sehir;
    istek.istekNo = is.istekNo;
    HavaHttpsIstemcisi istemci;
    HTTPClient http;
    http.setConnectTimeout(5000);
    http.setTimeout(6000);
    http.setReuse(false);
    String adres = "https://api.open-meteo.com/v1/forecast?";
    adres += KOORDINATLAR[istek.sehir];
    adres += "&current=temperature_2m,apparent_temperature,weather_code,wind_speed_10m,is_day"
             "&daily=temperature_2m_max,temperature_2m_min"
             "&hourly=temperature_2m,weather_code,is_day,precipitation_probability"
             "&timezone=Europe%2FIstanbul&timeformat=unixtime&forecast_days=2";
    int durum = http.begin(istemci, adres) ? http.GET() : -1;
    String govde;
    if (durum == HTTP_CODE_OK && http.getSize() <= static_cast<int>(HAVA_YANIT_SINIRI)) {
      govde = http.getString();
    }
    http.end();
    istek.hazir = !govde.isEmpty() && govde.length() <= HAVA_YANIT_SINIRI && havaYanitiniOku(govde, istek);
    if (!istek.hazir) Serial.printf("Hava HTTPS yaniti: %d\n", durum);
    xQueueOverwrite(havaSonuclari, &istek);
  }
}

void kayitYolu(long gun, char *yol, size_t boyut) {
  snprintf(yol, boyut, "/oda-%ld.csv", gun);
}

long sonDosyaDakikasi(File &dosya) {
  if (!dosya || !dosya.size()) return -1;
  dosya.seek(dosya.size() > 128 ? dosya.size() - 128 : 0);
  if (dosya.position() > 0) dosya.readStringUntil('\n');
  long dakika = -1;
  while (dosya.available()) {
    String satir = dosya.readStringUntil('\n');
    int ayirac = satir.indexOf(',');
    if (ayirac > 0) dakika = strtoll(satir.c_str(), nullptr, 10) / 60;
  }
  return dakika;
}

void eskiKayitlariTemizle(long bugun) {
  File kok = LittleFS.open("/");
  for (File dosya = kok.openNextFile(); dosya; dosya = kok.openNextFile()) {
    String ad = dosya.path();
    dosya.close();
    long gun;
    int okunan = 0;
    if (sscanf(ad.c_str(), "/oda-%ld.csv%n", &gun, &okunan) == 1 &&
        okunan == ad.length() && gun <= bugun - SAKLAMA_GUNU) LittleFS.remove(ad);
  }
}

void yazilabilirOlcum(char *hedef, size_t boyut, float deger) {
  if (isfinite(deger)) snprintf(hedef, boyut, "%.1f", deger);
  else hedef[0] = '\0';
}
} // namespace

void havaGoreviniBaslat() {
  havaIstekleri = xQueueCreate(1, sizeof(HavaIstegi));
  havaSonuclari = xQueueCreate(1, sizeof(InternetHavasi));
  if (havaIstekleri && havaSonuclari &&
      xTaskCreate(havaGorevi, "hava-https", 12288, nullptr, 1, nullptr) == pdPASS) return;
  if (havaIstekleri) vQueueDelete(havaIstekleri);
  if (havaSonuclari) vQueueDelete(havaSonuclari);
  havaIstekleri = havaSonuclari = nullptr;
}

String havaDurumuJson(int sehir, const InternetHavasi &hava, bool hata, bool onbellekten) {
  char satir[240];
  snprintf(satir, sizeof(satir), "{\"location\":%d,\"failed\":%s,\"cached\":%s,\"source\":\"esp32\",\"locations\":["
           "\"İstanbul\",\"Ankara\",\"İzmir\",\"Bursa\",\"Antalya\",\"Adana\",\"Trabzon\"],\"current\":",
           sehir, hata ? "true" : "false", onbellekten ? "true" : "false");
  String json;
  json.reserve(1500);
  json += satir;
  if (hava.hazir) {
    snprintf(satir, sizeof(satir), "{\"temperature\":%.1f,\"feelsLike\":%.1f,\"wind\":%.1f,"
             "\"low\":%.1f,\"high\":%.1f,\"code\":%d,\"day\":%d,\"observed\":%lld}",
             hava.sicaklik, hava.hissedilen, hava.ruzgar, hava.enDusuk, hava.enYuksek,
             hava.kod, hava.gunduz, static_cast<long long>(hava.zaman));
    json += satir;
  } else json += "null";
  json += ",\"hourly\":[";
  const time_t simdi = time(nullptr);
  int sayac = 0;
  for (const auto &saat : hava.saatler) {
    if (saat.zaman <= simdi || sayac == 12) continue;
    if (sayac++) json += ',';
    char yagis[8] = "null";
    if (saat.yagis >= 0) snprintf(yagis, sizeof(yagis), "%d", saat.yagis);
    snprintf(satir, sizeof(satir), "{\"time\":%lld,\"temperature\":%.1f,\"code\":%d,\"day\":%d,\"precipitation\":%s}",
             static_cast<long long>(saat.zaman), saat.sicaklik, saat.kod, saat.gunduz, yagis);
    json += satir;
  }
  json += "]}";
  return json;
}

bool gecmisBaslat(Preferences &ayarlar, bool ayarlarHazir) {
  gecmisHazir = LittleFS.begin(false, "/history", 4, "history");
  if (!gecmisHazir && ayarlarHazir && !ayarlar.getBool("historyUsed", false)) {
    gecmisHazir = LittleFS.begin(true, "/history", 4, "history");
  }
  if (gecmisHazir && ayarlarHazir && !ayarlar.getBool("historyUsed", false)) {
    ayarlar.putBool("historyUsed", true);
  }
  return gecmisHazir;
}

time_t sonOlcumKaydi() { return sonKayit; }

void gecmiseKaydet(time_t zaman, float sicaklik, float nem, float lux, int hedef) {
  if (!gecmisHazir || (!isfinite(sicaklik) && !isfinite(nem) && !isfinite(lux))) return;
  static long sonDakika = -1;
  static long takipGunu = -1;
  static uint32_t sonHata = 0;
  if (sonHata && millis() - sonHata < 5000) return;
  const long gun = zaman / GUN_SANIYE;
  const long dakika = zaman / 60;
  char yol[32];
  kayitYolu(gun, yol, sizeof(yol));
  if (takipGunu != gun) {
    eskiKayitlariTemizle(gun);
    File dosya = LittleFS.open(yol, "r");
    sonDakika = max(sonDakika, sonDosyaDakikasi(dosya));
    takipGunu = gun;
  }
  if (dakika <= sonDakika) return;
  char isi[16], nemMetni[16], isik[16], satir[76];
  yazilabilirOlcum(isi, sizeof(isi), sicaklik);
  yazilabilirOlcum(nemMetni, sizeof(nemMetni), nem);
  yazilabilirOlcum(isik, sizeof(isik), lux);
  int uzunluk = snprintf(satir, sizeof(satir), "%lld,%s,%s,%s,%d\n",
                        static_cast<long long>(zaman), isi, nemMetni, isik, hedef);
  File dosya = LittleFS.open(yol, "a");
  if (dosya && uzunluk > 0 && uzunluk < sizeof(satir) && dosya.print(satir) == uzunluk) {
    dosya.close();
    sonDakika = dakika;
    sonKayit = zaman;
    sonHata = 0;
  } else sonHata = millis();
}

String gecmisParcasi(long gun, long konum) {
  char yol[32], veri[256];
  kayitYolu(gun, yol, sizeof(yol));
  File dosya = LittleFS.open(yol, "r");
  size_t n = 0;
  if (dosya && konum < dosya.size()) {
    if (!dosya.seek(konum)) return "{}";
    n = min(size_t(3072), dosya.size() - static_cast<size_t>(konum));
  }
  // Keep the 3 KiB wire page, but escape line breaks in a small stack buffer.
  String out;
  if (!out.reserve(n + n / 12 + 64)) return "{}";
  out = "{\"csv\":\"";
  for (size_t left = n; left; ) {
    size_t count = min(left, sizeof(veri));
    if (dosya.readBytes(veri, count) != count) return "{}";
    size_t start = 0;
    for (size_t i = 0; i < count; ++i) {
      if (veri[i] != '\n') continue;
      out.concat(veri + start, i - start);
      out += "\\n";
      start = i + 1;
    }
    if (start < count) out.concat(veri + start, count - start);
    left -= count;
  }
  out += "\",\"next\":";
  out += static_cast<unsigned long>(konum + n);
  out += n && dosya.available() ? ",\"more\":true}" : ",\"more\":false}";
  return out;
}

static void kayitGunleri(long (&gunler)[SAKLAMA_GUNU]) {
  // The filenames carry UTC day indexes. Sort the retained files for CSV export.
  File kok = LittleFS.open("/");
  for (File dosya = kok.openNextFile(); dosya; dosya = kok.openNextFile()) {
    long gun;
    if (sscanf(dosya.path(), "/oda-%ld.csv", &gun) != 1) continue;
    for (long &siradaki : gunler) {
      if (gun > siradaki) {
        long onceki = siradaki;
        siradaki = gun;
        gun = onceki;
      }
    }
  }
}

String kayitGunleriJson() {
  long gunler[SAKLAMA_GUNU] = {};
  kayitGunleri(gunler);
  String out = "[";
  for (int i = SAKLAMA_GUNU - 1; i >= 0; --i) {
    if (!gunler[i]) continue;
    if (out.length() > 1) out += ',';
    out += gunler[i];
  }
  return out + "]";
}

void gecmisiIndir(WebServer &sunucu) {
  if (!gecmisHazir) {
    sunucu.send(503, "text/plain; charset=utf-8", "Measurement storage is unavailable.");
    return;
  }
  sunucu.sendHeader("Content-Disposition", "attachment; filename=sleepaware-olcumler.csv");
  sunucu.sendHeader("Cache-Control", "no-store");
  sunucu.setContentLength(CONTENT_LENGTH_UNKNOWN);
  sunucu.send(200, "text/csv; charset=utf-8", "");
  sunucu.sendContent("unix_time_utc,temperature_c,humidity_percent,light_lux\n");
  long gunler[SAKLAMA_GUNU] = {};
  kayitGunleri(gunler);
  for (int i = SAKLAMA_GUNU - 1; i >= 0 && sunucu.client().connected(); --i) {
    if (gunler[i] <= 0) continue;
    char yol[32], tampon[1024];
    kayitYolu(gunler[i], yol, sizeof(yol));
    File dosya = LittleFS.open(yol, "r");
    int kolon = 0;  // Keep the existing four-column CSV download.
    while (dosya && dosya.available() && sunucu.client().connected()) {
      size_t sayi = dosya.readBytes(tampon, sizeof(tampon));
      if (!sayi) break;
      size_t cikti = 0;
      for (size_t j = 0; j < sayi; ++j) {
        const char c = tampon[j];
        if (c == '\n') kolon = 0;
        else if (c == ',') ++kolon;
        if (kolon < 4) tampon[cikti++] = c;
      }
      if (cikti) sunucu.sendContent(tampon, cikti);
    }
  }
  sunucu.sendContent("");
}
