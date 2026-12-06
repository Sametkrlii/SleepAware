#include "bagimsiz.h"

#include <HTTPClient.h>
#include <LittleFS.h>
#include <NetworkClientSecure.h>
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
constexpr int SAKLAMA_GUNU = 7;
constexpr size_t HAVA_YANIT_SINIRI = 10000;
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

void havaGorevi(void *) {
  InternetHavasi istek;
  for (;;) {
    xQueueReceive(havaIstekleri, &istek, portMAX_DELAY);
    NetworkClientSecure istemci;
    istemci.useBuiltinCACertBundle();
    istemci.setHandshakeTimeout(8);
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
    if (durum == HTTP_CODE_OK && http.getSize() <= static_cast<int>(HAVA_YANIT_SINIRI)) {
      String govde = http.getString();
      istek.hazir = govde.length() <= HAVA_YANIT_SINIRI && havaYanitiniOku(govde, istek);
    }
    http.end();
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
  havaIstekleri = xQueueCreate(1, sizeof(InternetHavasi));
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

void gecmiseKaydet(time_t zaman, float sicaklik, float nem, float lux) {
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
  int uzunluk = snprintf(satir, sizeof(satir), "%lld,%s,%s,%s\n",
                        static_cast<long long>(zaman), isi, nemMetni, isik);
  File dosya = LittleFS.open(yol, "a");
  if (dosya && uzunluk > 0 && uzunluk < sizeof(satir) && dosya.print(satir) == uzunluk) {
    dosya.close();
    sonDakika = dakika;
    sonKayit = zaman;
    sonHata = 0;
  } else sonHata = millis();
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
  // The filenames carry UTC day indexes. Sort the retained files for CSV export.
  long gunler[SAKLAMA_GUNU] = {};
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
  for (int i = SAKLAMA_GUNU - 1; i >= 0 && sunucu.client().connected(); --i) {
    if (gunler[i] <= 0) continue;
    char yol[32], tampon[1024];
    kayitYolu(gunler[i], yol, sizeof(yol));
    File dosya = LittleFS.open(yol, "r");
    while (dosya && dosya.available() && sunucu.client().connected()) {
      size_t sayi = dosya.readBytes(tampon, sizeof(tampon));
      if (!sayi) break;
      sunucu.sendContent(tampon, sayi);
    }
  }
  sunucu.sendContent("");
}
