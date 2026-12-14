#include <Wire.h>
#include <SPI.h>
#include <Adafruit_SHT31.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <Preferences.h>
#include <driver/gpio.h>
#include <esp_sleep.h>
#include <esp_random.h>
#include <stdlib.h>
#include <sys/time.h>
#include <time.h>
#include "bagimsiz.h"
#include "ownership.h"
Ownership ownership;
bool claimDrawn = false;
#include "cihaz_paneli.h"
#include "sleepaware_ble.h"

// SleepAware, Arduino IDE / ESP32C3 Dev Module. Serial Monitor: 115200, Newline.
constexpr gpio_num_t EKRAN_CS = GPIO_NUM_10;
constexpr gpio_num_t EKRAN_RST = GPIO_NUM_1;
Adafruit_ST7735 ekran(EKRAN_CS, 3, EKRAN_RST); // CS, DC, RST
Adafruit_SHT31 sht;
Preferences ayarlar;
WebServer webSunucusu(80);

constexpr char ISTANBUL_SAAT_DILIMI[] = "TRT-3";
constexpr time_t GECERLI_SAAT_BASLANGICI = 1704067200; // 2024-01-01 UTC
constexpr uint16_t ARKA_PLAN = 0x0842;
constexpr uint16_t CERCEVE = 0x2A0C;
constexpr uint16_t VURGU = 0x67BB;
constexpr uint16_t IKINCIL_YAZI = 0xA576;

String wifiBilgisi;
String seriSatir;

bool satirTasti = false;
bool ntpBaslatildi = false;
bool shtHazir = false;
bool wifiBagli = false;

constexpr uint32_t BUTON_SEKME_MS = 35;
constexpr uint32_t UYKU_BASMA_MS = 1000;
constexpr uint32_t GECE_BASMA_MS = 2000;
constexpr uint32_t DOUBLE_TAP_MS = 400;
constexpr uint32_t ON_IZLEME_MS = 10000;
uint16_t uykuBaslangici = 23 * 60, uyanmaDakikasi = 7 * 60;



enum class TusOlayi { Yok, Kisa, Uzun };

struct Buton {
  Buton(uint8_t gpio, uint32_t sure) : pin(gpio), uzunBasmaMs(sure) {}
  const uint8_t pin;
  const uint32_t uzunBasmaMs;
  bool hamBasili = false;
  bool basili = false;
  bool uzun = false;
  uint32_t degisti = 0;
  uint32_t basildi = 0;
  uint32_t sayac = 0;

  void baslat(bool uyanis = false) {
    pinMode(pin, INPUT_PULLUP);
    if (uyanis && digitalRead(pin) == LOW) {
      hamBasili = basili = uzun = true;
      degisti = millis();
    }
  }

  TusOlayi guncelle(uint32_t simdi) {
    bool okuma = digitalRead(pin) == LOW;
    if (okuma != hamBasili) {
      hamBasili = okuma;
      degisti = simdi;
    }
    if (basili != hamBasili && simdi - degisti >= BUTON_SEKME_MS) {
      basili = hamBasili;
      if (!basili) {
        if (uzun) return TusOlayi::Yok;
        return degisti - basildi >= uzunBasmaMs ? TusOlayi::Uzun : TusOlayi::Kisa;
      }
      basildi = degisti;
      uzun = false;
      ++sayac;
    }
    if (basili && hamBasili && !uzun && simdi - basildi >= uzunBasmaMs) {
      uzun = true;
      return TusOlayi::Uzun;
    }
    return TusOlayi::Yok;
  }
};

constexpr uint8_t ILERI_PIN = 0;
Buton ekranButonu(ILERI_PIN, UYKU_BASMA_MS), geceButonu(20, GECE_BASMA_MS);
enum class EkranModu { Otomatik, Gunduz, Gece };
void ekranModunuSec(EkranModu mod);
EkranModu ekranModu = EkranModu::Otomatik;
bool otomatikGece = false;
bool uykuBekliyor = false;
enum Sayfa : uint8_t { Saat, Olcumler, Hava, Cihaz, SayfaSayisi };
Sayfa sayfa = Saat;
const char *sayfaKomutlari[] = {"CLOCK", "SENSORS", "WEATHER", "DEVICE"};
const char *sayfaAdlari[] = {"clock", "sensors", "weather", "device"};
bool ekranYenile = true;
bool tftTurkish = false;
bool ayarlarHazir = false;

const char *tftText(const char *english, const char *turkish) {
  return tftTurkish ? turkish : english;
}
bool geceEkrani = false;
bool onIzleme = false;
uint32_t onIzlemeZamani = 0;

bool geceModu() {
  return ekranModu == EkranModu::Gece ||
         (ekranModu == EkranModu::Otomatik && otomatikGece);
}

void sayfayiOnIzle() {
  onIzleme = true;
  onIzlemeZamani = millis();
}

void sayfayiSec(Sayfa yeniSayfa) {
  if (sayfa != yeniSayfa) ekranYenile = true;
  sayfa = yeniSayfa;
  if (geceModu()) sayfayiOnIzle();
}

void sayfayiKaydir(int yon) {
  sayfayiSec(static_cast<Sayfa>((sayfa + SayfaSayisi + yon) % SayfaSayisi));
}

void ekranModunuSec(EkranModu mod) {
  ekranModu = mod;
  onIzleme = false;
  ekranYenile = true;
}

void butonlariOku() {
  static bool backPending = false;
  static uint32_t firstTapAt = 0;
  const uint32_t simdi = millis();
  const TusOlayi ileri = ekranButonu.guncelle(simdi);
  const TusOlayi geri = geceButonu.guncelle(simdi);
  if (ownership.waiting()) {
    backPending = false;
    if (ownership.expired() || ileri != TusOlayi::Yok || geri != TusOlayi::Yok) {
      ownership.finish(claimDrawn && ileri == TusOlayi::Kisa && geri == TusOlayi::Yok);
      claimDrawn = false;
      ekranYenile = true;
    }
    return;
  }
  if (ileri == TusOlayi::Uzun) {
    uykuBekliyor = true;
    ekran.fillScreen(ST77XX_BLACK);
  }
  if (uykuBekliyor) return;
  if (ileri == TusOlayi::Kisa) sayfayiKaydir(1);

  if (geri == TusOlayi::Uzun) {
    backPending = false;
    ekranModunuSec(geceModu() ? EkranModu::Gunduz : EkranModu::Gece);
    return;
  }
  if (geri == TusOlayi::Kisa) {
    if (backPending && geceButonu.basildi - firstTapAt <= DOUBLE_TAP_MS) {
      backPending = false;
      tftTurkish = !tftTurkish;
      if (ayarlarHazir) ayarlar.putBool("tftTurkish", tftTurkish);
      ekranYenile = true;
      return;
    }
    if (backPending) sayfayiKaydir(-1);
    firstTapAt = simdi;
    backPending = true;
  }
  if (backPending && !geceButonu.hamBasili && !geceButonu.basili &&
      simdi - firstTapAt >= DOUBLE_TAP_MS) {
    backPending = false;
    sayfayiKaydir(-1);
  }
}

// TFT ve web sayfası aynı ölçüm döngüsünün sonuçlarını kullanır.
float sonSicaklik = NAN;
float sonNem = NAN;
float sonLux = NAN;

enum class OlcumDurumu { VeriYok, Dusuk, Uygun, Yuksek, CokYuksek };
OlcumDurumu aralikDurumu(float deger, float alt, float ust);
int isikHedefi();
OlcumDurumu sicaklikDurumu();
OlcumDurumu nemDurumu();
OlcumDurumu isikDurumu();

OlcumDurumu aralikDurumu(float deger, float alt, float ust) {
  if (!isfinite(deger)) return OlcumDurumu::VeriYok;
  if (deger < alt) return OlcumDurumu::Dusuk;
  if (deger > ust) return OlcumDurumu::Yuksek;
  return OlcumDurumu::Uygun;
}

OlcumDurumu sicaklikDurumu() { return isikHedefi() == -5 ? aralikDurumu(sonSicaklik, 15.6f, 19.4f) : OlcumDurumu::VeriYok; }
OlcumDurumu nemDurumu() { return aralikDurumu(sonNem, 30, 50); }
// Positive targets are daytime minimums, negative targets are evening/night maximums.
bool uykuAraligi(int dakika) {
  const int sure = (uyanmaDakikasi - uykuBaslangici + 1440) % 1440;
  return (dakika - uykuBaslangici + 1440) % 1440 < sure;
}

int isikHedefi() {
  time_t simdi = time(nullptr);
  struct tm yerel;
  if (simdi < GECERLI_SAAT_BASLANGICI || !localtime_r(&simdi, &yerel)) return 0;
  const int dakika = yerel.tm_hour * 60 + yerel.tm_min;
  if (uykuAraligi(dakika)) return -5;
  return (uykuBaslangici - dakika + 1440) % 1440 <= 180 ? -10 : 250;
}

OlcumDurumu isikDurumu() {
  const int hedef = isikHedefi();
  if (hedef != -5 || !isfinite(sonLux)) return OlcumDurumu::VeriYok;
  return sonLux < 5 ? OlcumDurumu::Uygun : OlcumDurumu::Yuksek;
}

int odaDurumu() {
  if (!isfinite(sonSicaklik) || !isfinite(sonNem) || isikDurumu() == OlcumDurumu::VeriYok) return -1;
  return (sicaklikDurumu() == OlcumDurumu::Uygun) +
         (nemDurumu() == OlcumDurumu::Uygun) + (isikDurumu() == OlcumDurumu::Uygun);
}

enum class WifiDeneme { Bosta, Bekliyor, Baglaniyor };
WifiDeneme wifiDeneme = WifiDeneme::Bosta;
String denenenWifi;
uint32_t wifiDenemeZamani = 0;
uint32_t sonWifiBaslatma = 0;
constexpr uint32_t WIFI_DENEME_SURESI = 20000;
constexpr uint32_t WIFI_PROFIL_BEKLEME = 10000;
constexpr uint32_t DOGRUDAN_AG_BEKLEME = 35000;
constexpr uint32_t WIFI_DHCP_BEKLEME = 20000;
constexpr uint32_t WIFI_YENIDEN_DENEME = 30000;
int wifiDenenenProfil = -1;
int wifiDenenenProfilSayisi = 0;
bool wifiProfilTuruBitti = false;
bool elleDogrudanAcildi = false;
uint32_t dogrudanAgSonDeneme = 0;
uint32_t ntpSonDeneme = 0;
constexpr char CIHAZ_ADI[] = "SleepAware-Samet";
bool mdnsHazir = false;
bool dogrudanAgHazir = false;
bool panelHazir = false;
bool dogrudanInternetIstendi = false;
constexpr size_t DOGRUDAN_PAROLA_UZUNLUGU = 12;
char dogrudanAgParolasi[DOGRUDAN_PAROLA_UZUNLUGU + 1] = {};
uint32_t ilkWifiMs = 0, ilkSaatMs = 0, ilkHavaMs = 0;
const char *wifiFormDurumu = "";
constexpr int WIFI_PROFIL_SAYISI = 6;
struct WifiProfilleri {
  int8_t sonAg = -1;
  char bilgi[WIFI_PROFIL_SAYISI][97] = {};
};
bool profilleriSakla(const WifiProfilleri &yeni);
WifiProfilleri wifiProfilleri;

struct HavaDurumu {
  int sehir = -1;
  int sicaklik = 0;
  int kod = 0;
  int enDusuk = 0;
  int enYuksek = 0;
  bool gunduz = true;
} hava;
struct SaatlikTahmin {
  int saat = -1;
  int sicaklik = 0;
  int kod = 0;
  int gunduz = 1;
};
constexpr int TFT_TAHMIN_SAATI = 3;
SaatlikTahmin saatlikTahmin[TFT_TAHMIN_SAATI];
InternetHavasi internetHavasi;
int seciliHavaSehri = 0;
uint32_t havaSurumu = 0;
uint32_t havaVerisiSurumu = 0;
uint32_t sonrakiHavaIstegi = 0;
bool havaIstegiSuruyor = false;
bool havaHatasi = false;
bool havaOnbellekten = false;
time_t sonHavaKaydi = 0;
constexpr time_t HAVA_KAYIT_ARALIGI = 1800;
constexpr time_t HAVA_KAYIT_OMRU = 6 * 3600;
uint8_t ilkHavaTekrari = 0;
bool olcumBellekHazir = false;

void tahminleriTemizle() {
  for (auto &tahmin : saatlikTahmin) tahmin = SaatlikTahmin();
}

int tahminSayisi() {
  int sayi = 0;
  for (const auto &tahmin : saatlikTahmin) sayi += tahmin.saat >= 0;
  return sayi;
}

void webAdresiYazdir() {
  Serial.print("SleepAware: http://");
  Serial.println(WiFi.localIP());
}

void jsonDegeriYaz(char *metin, size_t boyut, float deger) {
  if (isfinite(deger)) snprintf(metin, boyut, "%.1f", deger);
  else snprintf(metin, boyut, "null");
}

bool wifiBilgisiGecerli(const String &bilgi) {
  int ayirac = bilgi.indexOf('|');
  if (ayirac < 1 || ayirac > 32) return false;
  size_t sifreBoyu = bilgi.length() - ayirac - 1;
  if (sifreBoyu > 0 && (sifreBoyu < 8 || sifreBoyu > 63)) return false;
  for (size_t i = 0; i < bilgi.length(); ++i) {
    if (bilgi[i] == '\0' || bilgi[i] == '\r' || bilgi[i] == '\n') return false;
  }
  return true;
}

bool profilleriSakla(const WifiProfilleri &yeni) {
  if (!ayarlarHazir || ayarlar.putBytes("wifiProfiles", &yeni, sizeof(yeni)) != sizeof(yeni)) return false;
  wifiProfilleri = yeni;
  wifiBilgisi = yeni.sonAg < 0 ? "" : yeni.bilgi[yeni.sonAg];
  return true;
}

int profilBul(const String &ag) {
  for (int i = 0; i < WIFI_PROFIL_SAYISI; ++i) {
    String bilgi = wifiProfilleri.bilgi[i];
    if (!bilgi.isEmpty() && bilgi.substring(0, bilgi.indexOf('|')) == ag) return i;
  }
  return -1;
}

int profilYeri(const String &ag) {
  int kayit = profilBul(ag);
  if (kayit >= 0) return kayit;
  for (int i = 0; i < WIFI_PROFIL_SAYISI; ++i) {
    if (!wifiProfilleri.bilgi[i][0]) return i;
  }
  return -1;
}

bool profiliSakla(const String &bilgi, bool varsayilan) {
  int sira = profilYeri(bilgi.substring(0, bilgi.indexOf('|')));
  if (sira < 0) return false;
  WifiProfilleri yeni = wifiProfilleri;
  bilgi.toCharArray(yeni.bilgi[sira], sizeof(yeni.bilgi[sira]));
  if (varsayilan) yeni.sonAg = sira;
  return profilleriSakla(yeni);
}

void wifiProfilleriniYukle() {
  if (!ayarlarHazir) return;
  if (ayarlar.getBytesLength("wifiProfiles") == sizeof(wifiProfilleri)) {
    ayarlar.getBytes("wifiProfiles", &wifiProfilleri, sizeof(wifiProfilleri));
    if (wifiProfilleri.sonAg >= 0 && wifiProfilleri.sonAg < WIFI_PROFIL_SAYISI) {
      wifiBilgisi = wifiProfilleri.bilgi[wifiProfilleri.sonAg];
    }
    if (ayarlar.isKey("wifi")) ayarlar.remove("wifi");
    return;
  }
  String eski = ayarlar.getString("wifi", "");
  if (wifiBilgisiGecerli(eski)) {
    wifiBilgisi = eski;
    if (profiliSakla(eski, true)) ayarlar.remove("wifi");
  }
}

int usbYanitKodu = 0;
String usbYanitGovdesi;
bool usbIstek = false;

void jsonYanitVer(int kod, String json) {
  if (usbIstek) {
    usbYanitKodu = kod;
    usbYanitGovdesi = std::move(json);
  } else {
    webSunucusu.sendHeader("Cache-Control", "no-store");
    webSunucusu.send(kod, "application/json; charset=utf-8", json);
  }
}

void wifiFormYaniti(int kod, const char *mesaj) {
  jsonYanitVer(kod, String("{\"mesaj\":\"") + mesaj + "\"}");
}

void wifiAyariniDene(const String &ag, const String &sifre, bool parolaVar) {
  if (wifiDeneme != WifiDeneme::Bosta || WiFi.scanComplete() == WIFI_SCAN_RUNNING) {
    wifiFormYaniti(409, "A network scan or connection attempt is in progress.");
    return;
  }
  if (!ayarlarHazir) {
    wifiFormYaniti(503, "Settings storage is unavailable.");
    return;
  }

  String yeniBilgi = ag + '|' + sifre;
  if (ag.indexOf('|') >= 0 || !parolaVar || !wifiBilgisiGecerli(yeniBilgi)) {
    wifiFormYaniti(400, "The network name must be 1–32 bytes and cannot contain a vertical bar. Use an empty password or one of 8–63 bytes.");
    return;
  }
  if (profilYeri(ag) < 0) {
    wifiFormYaniti(409, "Storage is full. Forget a network first.");
    return;
  }
  if (yeniBilgi == wifiBilgisi && WiFi.status() == WL_CONNECTED &&
      WiFi.SSID() == ag && WiFi.localIP() != IPAddress(0, 0, 0, 0)) {
    wifiFormDurumu = "The device already uses these network settings.";
    wifiFormYaniti(200, wifiFormDurumu);
    return;
  }

  denenenWifi = yeniBilgi;
  wifiFormDurumu = "Trying the new network. Check the TFT Device page for the new address.";
  wifiDeneme = WifiDeneme::Bekliyor;
  wifiFormYaniti(202, wifiFormDurumu);
  wifiDenemeZamani = millis();
}

bool yerelPanelIstegi() {
  if (webSunucusu.header("X-SleepAware") != "1") return false;
  const String host = webSunucusu.hostHeader();
  const String ip = WiFi.localIP().toString();
  const String apIp = dogrudanAgHazir ? WiFi.softAPIP().toString() : String();
  const bool directHost = dogrudanAgHazir && (host == apIp || host == apIp + ":80");
  const String mdnsAdres = String(CIHAZ_ADI) + ".local";
  if (!directHost && host != ip && host != ip + ":80" &&
      !host.equalsIgnoreCase(mdnsAdres) && !host.equalsIgnoreCase(mdnsAdres + ":80")) {
    return false;
  }
  const String origin = webSunucusu.header("Origin");
  return origin.isEmpty() || origin == "http://" + host;
}

void wifiFormunuIsle() {
  if (!yerelPanelIstegi()) {
    wifiFormYaniti(403, "Submit this request from the SleepAware form.");
    return;
  }
  wifiAyariniDene(webSunucusu.arg("ag"), webSunucusu.arg("sifre"), webSunucusu.hasArg("sifre"));
}

void jsonAgAdiEkle(String &json, const String &ag) {
  json += '"';
  for (size_t i = 0; i < ag.length(); ++i) {
    unsigned char karakter = ag[i];
    if (karakter == '"' || karakter == '\\') json += '\\';
    if (karakter < 0x20) {
      char kacis[7];
      snprintf(kacis, sizeof(kacis), "\\u%04x", static_cast<unsigned>(karakter));
      json += kacis;
    } else {
      json += static_cast<char>(karakter);
    }
  }
  json += '"';
}

void kayitliAglariGonder() {
  String json = "[";
  for (int i = 0; i < WIFI_PROFIL_SAYISI; ++i) {
    String bilgi = wifiProfilleri.bilgi[i];
    if (bilgi.isEmpty()) continue;
    if (json.length() > 1) json += ',';
    json += "{\"ad\":";
    jsonAgAdiEkle(json, bilgi.substring(0, bilgi.indexOf('|')));
    json += ",\"sonAg\":";
    json += i == wifiProfilleri.sonAg ? "true" : "false";
    json += '}';
  }
  jsonYanitVer(200, json + ']');
}

void wifiTaramasiniBaslat() {
  if (!usbIstek && !yerelPanelIstegi()) {
    wifiFormYaniti(403, "Submit this request from the SleepAware form.");
    return;
  }
  if (wifiDeneme != WifiDeneme::Bosta) {
    wifiFormYaniti(409, "A connection attempt is in progress.");
    return;
  }
  if (WiFi.scanComplete() == WIFI_SCAN_RUNNING) {
    wifiFormYaniti(202, "Scanning nearby networks.");
    return;
  }
  if (WiFi.status() != WL_CONNECTED && !wifiBilgisi.isEmpty()) {
    // The driver rejects scans while attempting association.
    WiFi.setAutoReconnect(false);
    WiFi.disconnect();
    sonWifiBaslatma = millis();
  }
  // Asenkron tarama, TFT ve sensör döngüsünü bekletmez.
  if (WiFi.scanNetworks(true, false, false, 150) == WIFI_SCAN_RUNNING) {
    wifiFormYaniti(202, "Scanning nearby networks.");
  } else {
    wifiFormYaniti(503, "Could not start the network scan.");
  }
}

void tarananWifiAglariniGonder() {
  int16_t sayi = WiFi.scanComplete();
  if (sayi == WIFI_SCAN_RUNNING) {
    wifiFormYaniti(202, "Scanning nearby networks.");
    return;
  }
  if (sayi < 0) {
    wifiFormYaniti(503, "Could not complete the network scan.");
    return;
  }

  String json = "[";
  for (int16_t i = 0; i < sayi && i <= UINT8_MAX; ++i) {
    String ag = WiFi.SSID(i);
    if (ag.isEmpty() || ag.indexOf('|') >= 0 || ag.indexOf('\r') >= 0 || ag.indexOf('\n') >= 0) continue;
    if (json.length() > 1) json += ',';
    json += "{\"ad\":";
    jsonAgAdiEkle(json, ag);
    const int rssi = WiFi.RSSI(i);
    json += ",\"rssi\":";
    json += rssi;
    json += ",\"seviye\":";
    json += wifiSinyalSeviyesi(rssi);
    json += ",\"acik\":";
    json += WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "true" : "false";
    json += '}';
  }
  json += ']';
  jsonYanitVer(200, json);
}

String panelDurumuJson();

int wifiSinyalSeviyesi(int rssi) {
  return rssi >= -60 ? 3 : rssi >= -72 ? 2 : 1;
}

void programKaydet(const String &deger) {
  int yat, kalk, son = 0;
  if (sscanf(deger.c_str(), "%d %d%n", &yat, &kalk, &son) != 2 || son != deger.length() ||
      yat < 0 || yat >= 1440 || kalk < 0 || kalk >= 1440 || yat == kalk) {
    wifiFormYaniti(400, "Invalid schedule.");
    return;
  }
  if (yat != uykuBaslangici || kalk != uyanmaDakikasi) {
    uint32_t yeni = (static_cast<uint32_t>(yat) << 16) | kalk;
    if (!ayarlarHazir || ayarlar.putUInt("sleepWindow", yeni) != sizeof(yeni)) {
      wifiFormYaniti(503, "Could not save the settings.");
      return;
    }
    uykuBaslangici = yat;
    uyanmaDakikasi = kalk;
    ekranYenile = true;
  }
  jsonYanitVer(200, "{\"bed\":" + String(yat) + ",\"wake\":" + String(kalk) + "}");
}

void gecmisIstegi(const String &deger) {
  long gun, konum;
  int son = 0;
  if (sscanf(deger.c_str(), "%ld %ld%n", &gun, &konum, &son) != 2 || son != deger.length() ||
      gun < 0 || gun > 100000 || konum < 0 || konum > 200000) {
    wifiFormYaniti(400, "Invalid history request.");
    return;
  }
  if (!olcumBellekHazir) { wifiFormYaniti(503, "History unavailable"); return; }
  jsonYanitVer(200, gecmisParcasi(gun, konum));
}

void olcumleriGonder() {
  char sicaklik[16], nem[16], lux[16], json[400];
  jsonDegeriYaz(sicaklik, sizeof(sicaklik), sonSicaklik);
  jsonDegeriYaz(nem, sizeof(nem), sonNem);
  jsonDegeriYaz(lux, sizeof(lux), sonLux);
  snprintf(json, sizeof(json),
           "{\"sicaklik\":%s,\"nem\":%s,\"lux\":%s,\"sicaklikDurumu\":%d,\"nemDurumu\":%d,"
           "\"luxDurumu\":%d,\"lightTarget\":%d,\"bed\":%u,\"wake\":%u,\"wifiMesaj\":\"%s\",\"wifiDeneme\":%s,\"wifiBagli\":%s}",
           sicaklik, nem, lux, static_cast<int>(sicaklikDurumu()), static_cast<int>(nemDurumu()),
           static_cast<int>(isikDurumu()), isikHedefi(), uykuBaslangici, uyanmaDakikasi, wifiFormDurumu,
           wifiDeneme == WifiDeneme::Bosta ? "false" : "true",
           wifiBagli ? "true" : "false");
  String sonuc = json;
  sonuc.remove(sonuc.length() - 1);
  sonuc += ",\"wifiAg\":";
  jsonAgAdiEkle(sonuc, wifiBagli ? WiFi.SSID() : String());
  if (wifiBagli) {
    sonuc += ",\"wifiIp\":\"";
    sonuc += WiFi.localIP().toString();
    const int rssi = WiFi.RSSI();
    sonuc += "\",\"wifiRssi\":";
    sonuc += rssi;
    sonuc += ",\"wifiSeviye\":";
    sonuc += wifiSinyalSeviyesi(rssi);
  }
  sonuc += ',';
  sonuc += panelDurumuJson().substring(1);
  jsonYanitVer(200, std::move(sonuc));
}

void panelKomutunuIsle(const String &komut);
void kayitKomutunuIsle(const String &istek);

bool yerelPaneliDogrula() {
  if (yerelPanelIstegi()) return true;
  wifiFormYaniti(403, "Submit this request from the SleepAware dashboard.");
  return false;
}

void webYollariniAyarla() {
  const char *basliklar[] = {"X-SleepAware", "Origin"};
  webSunucusu.collectHeaders(basliklar, 2);
  webSunucusu.on("/", HTTP_GET, []() {
    webSunucusu.sendHeader("Content-Encoding", "gzip");
    webSunucusu.sendHeader("Cache-Control", "no-cache");
    webSunucusu.send_P(200, "text/html; charset=utf-8",
                     reinterpret_cast<const char *>(DEVICE_DASHBOARD_GZIP),
                     sizeof(DEVICE_DASHBOARD_GZIP));
  });
  webSunucusu.on("/api/olcumler", HTTP_GET, olcumleriGonder);
  webSunucusu.on("/api/schedule", HTTP_POST, []() {
    if (yerelPaneliDogrula()) programKaydet(webSunucusu.arg("bed") + " " + webSunucusu.arg("wake"));
  });
  webSunucusu.on("/api/history", HTTP_GET, []() {
    gecmisIstegi(webSunucusu.arg("day") + " " + webSunucusu.arg("offset"));
  });
  webSunucusu.on("/api/buttons", HTTP_GET, []() { jsonYanitVer(200, panelDurumuJson()); });
  webSunucusu.on("/api/wifi", HTTP_POST, wifiFormunuIsle);
  webSunucusu.on("/api/wifi/aglar", HTTP_POST, wifiTaramasiniBaslat);
  webSunucusu.on("/api/wifi/aglar", HTTP_GET, tarananWifiAglariniGonder);
  webSunucusu.on("/api/wifi/kayitli", HTTP_GET, kayitliAglariGonder);
  webSunucusu.on("/api/wifi/kaydet", HTTP_POST, []() {
    if (!yerelPaneliDogrula()) return;
    if (!webSunucusu.hasArg("ag") || !webSunucusu.hasArg("sifre") ||
        webSunucusu.arg("ag").indexOf('|') >= 0) {
      wifiFormYaniti(400, "Invalid network setting.");
      return;
    }
    kayitKomutunuIsle("SAVE " + webSunucusu.arg("ag") + '|' + webSunucusu.arg("sifre"));
  });
  webSunucusu.on("/api/wifi/baglan", HTTP_POST, []() {
    if (yerelPaneliDogrula()) kayitKomutunuIsle("JOIN " + webSunucusu.arg("ag"));
  });
  webSunucusu.on("/api/wifi/unut", HTTP_POST, []() {
    if (yerelPaneliDogrula()) kayitKomutunuIsle("FORGET " + webSunucusu.arg("ag"));
  });
  for (const char *eylem : {"clock", "sensors", "weather", "device", "prev", "next",
                            "auto", "day", "night", "wake", "time", "lang-en", "lang-tr"}) {
    const String yol = String("/api/display/") + eylem;
    webSunucusu.on(yol.c_str(), HTTP_POST, [eylem]() {
      if (!yerelPaneliDogrula()) return;
      String komut = eylem;
      komut.toUpperCase();
      if (komut == "TIME") komut += " " + webSunucusu.arg("epoch");
      panelKomutunuIsle(komut);
    });
  }
  webSunucusu.on("/api/weather", HTTP_GET, internetHavasiniGonder);
  webSunucusu.on("/api/weather", HTTP_POST, []() {
    if (yerelPaneliDogrula()) havaSehriSec(webSunucusu.arg("city"));
  });
  webSunucusu.on("/gecmis.csv", HTTP_GET, []() { gecmisiIndir(webSunucusu); });
}

bool cevapVar(uint8_t adres) {
  Wire.beginTransmission(adres);
  return Wire.endTransmission() == 0;
}

uint8_t isikOlcumunuBaslat() {
  uint8_t adres = cevapVar(0x23) ? 0x23 : (cevapVar(0x5C) ? 0x5C : 0);
  if (!adres) return 0;
  Wire.beginTransmission(adres);
  Wire.write(0x20); // BH1750: tek yuksek cozunurluklu olcum
  return Wire.endTransmission() == 0 ? adres : 0;
}

float isikOku(uint8_t adres) {
  if (!adres) return NAN;
  if (Wire.requestFrom(adres, (uint8_t)2) != 2) return NAN;
  uint16_t ham = Wire.read() << 8;
  ham |= Wire.read();
  return ham / 1.2f;
}

void wifiBaglan(const String &bilgi) {
  int ayirac = bilgi.indexOf('|');
  if (ayirac < 1) return;
  String ag = bilgi.substring(0, ayirac);
  String sifre = bilgi.substring(ayirac + 1);
  if (dogrudanAgHazir) dogrudanInternetIstendi = true;
  sonWifiBaslatma = millis();
  WiFi.setSleep(false);
  WiFi.begin(ag.c_str(), sifre.length() ? sifre.c_str() : nullptr);
}

int kayitliProfilSayisi() {
  int adet = 0;
  for (const auto &bilgi : wifiProfilleri.bilgi) {
    if (wifiBilgisiGecerli(bilgi)) ++adet;
  }
  return adet;
}

bool wifiProfiliniDene(bool yeniTur) {
  if (yeniTur) {
    wifiDenenenProfilSayisi = 0;
    wifiDenenenProfil = -1;
    wifiProfilTuruBitti = false;
  }
  const int tercih = wifiProfilleri.sonAg;
  const int onceki = wifiDenenenProfil;
  for (int adim = 0; adim < WIFI_PROFIL_SAYISI; ++adim) {
    const int sira = yeniTur && tercih >= 0 ? (tercih + adim) % WIFI_PROFIL_SAYISI :
        (onceki + 1 + adim) % WIFI_PROFIL_SAYISI;
    const String bilgi = wifiProfilleri.bilgi[sira];
    if (!wifiBilgisiGecerli(bilgi)) continue;
    WiFi.setAutoReconnect(false);
    WiFi.disconnect();
    wifiDenenenProfil = sira;
    ++wifiDenenenProfilSayisi;
    wifiBaglan(bilgi);
    return true;
  }
  return false;
}

void paneliBaslat() {
  if (panelHazir) return;
  webSunucusu.begin();
  panelHazir = true;
}

void dogrudanAgParolasiniHazirla() {
  const char *const anahtar = "directApPass";
  if (dogrudanAgParolasi[0]) return;
  if (ayarlarHazir) {
    const String kayitli = ayarlar.getString(anahtar, "");
    if (kayitli.length() == DOGRUDAN_PAROLA_UZUNLUGU) {
      kayitli.toCharArray(dogrudanAgParolasi, sizeof(dogrudanAgParolasi));
      return;
    }
  }
  constexpr char alfabe[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
  constexpr size_t alfabeBoyutu = sizeof(alfabe) - 1;
  static_assert(alfabeBoyutu == 32, "Use 32 unambiguous characters for uniform sampling");
  uint8_t baytlar[DOGRUDAN_PAROLA_UZUNLUGU];
  esp_fill_random(baytlar, sizeof(baytlar));
  for (size_t i = 0; i < sizeof(baytlar); ++i) {
    dogrudanAgParolasi[i] = alfabe[baytlar[i] % alfabeBoyutu];
  }
  if (!ayarlarHazir || ayarlar.putString(anahtar, dogrudanAgParolasi) != DOGRUDAN_PAROLA_UZUNLUGU) {
    Serial.println("Could not save the direct Wi-Fi password.");
  }
}

void dogrudanAgiBaslat() {
  dogrudanAgSonDeneme = millis();
  const bool yalnizDogrudan = elleDogrudanAcildi && !dogrudanInternetIstendi;
  const int kanal = wifiBagli ? WiFi.channel() : 1;
  if (!WiFi.mode(yalnizDogrudan ? WIFI_AP : WIFI_AP_STA)) return;
  WiFi.setSleep(false);
  dogrudanAgParolasiniHazirla();
  dogrudanAgHazir = WiFi.softAP(CIHAZ_ADI, dogrudanAgParolasi, kanal);
  if (!dogrudanAgHazir) {
    WiFi.mode(WIFI_STA);
    return;
  }
  paneliBaslat();
  sayfayiSec(Cihaz);
  sayfayiOnIzle();
  Serial.printf("Direct dashboard active: http://%s/\n", WiFi.softAPIP().toString().c_str());
}

void paneliDurdur() {
  if (mdnsHazir) MDNS.end();
  mdnsHazir = false;
  if (!dogrudanAgHazir && panelHazir) {
    webSunucusu.stop();
    panelHazir = false;
  }
}

void wifiBaglantisiniKapat(bool agiSil = false) {
  paneliDurdur();
  WiFi.disconnect(false, agiSil);
  wifiBagli = false;
  ntpBaslatildi = false;
}

void kayitKomutunuIsle(const String &istek) {
  if (wifiDeneme != WifiDeneme::Bosta || WiFi.scanComplete() == WIFI_SCAN_RUNNING) {
    wifiFormYaniti(409, "A network scan or connection attempt is in progress.");
    return;
  }
  String deger = istek.substring(istek.indexOf(' ') + 1);
  if (istek.startsWith("SAVE ")) {
    if (!wifiBilgisiGecerli(deger)) {
      wifiFormYaniti(400, "Invalid network setting.");
      return;
    }
    String ag = deger.substring(0, deger.indexOf('|'));
    int kayit = profilBul(ag);
    if (kayit >= 0 && kayit == wifiProfilleri.sonAg && deger != wifiBilgisi) {
      wifiFormYaniti(409, "Select Connect and save to change the last network's password.");
      return;
    }
    if (profilYeri(ag) < 0) {
      wifiFormYaniti(409, "Storage is full. Forget a network first.");
      return;
    }
    if (!profiliSakla(deger, false)) {
      wifiFormYaniti(503, "Could not save the network.");
      return;
    }
    wifiFormYaniti(200, "Network saved.");
    return;
  }
  int kayit = profilBul(deger);
  if (kayit < 0) {
    wifiFormYaniti(404, "This network is not saved.");
    return;
  }
  if (istek.startsWith("JOIN ")) {
    String bilgi = wifiProfilleri.bilgi[kayit];
    wifiAyariniDene(deger, bilgi.substring(bilgi.indexOf('|') + 1), true);
    return;
  }
  WifiProfilleri yeni = wifiProfilleri;
  memset(yeni.bilgi[kayit], 0, sizeof(yeni.bilgi[kayit]));
  bool sonAg = kayit == yeni.sonAg;
  if (sonAg) yeni.sonAg = -1;
  if (!profilleriSakla(yeni)) {
    wifiFormYaniti(503, "Could not remove the network.");
    return;
  }
  if (sonAg) {
    WiFi.setAutoReconnect(false);
    wifiBaglantisiniKapat(true);
  }
  wifiFormDurumu = "Network forgotten.";
  wifiFormYaniti(200, wifiFormDurumu);
}

void wifiDenemesiniGuncelle() {
  if (wifiDeneme == WifiDeneme::Bosta) return;
  if (wifiDeneme == WifiDeneme::Bekliyor) {
    if (millis() - wifiDenemeZamani < 500) return;
    WiFi.setAutoReconnect(false);
    wifiBaglantisiniKapat();
    wifiBaglan(denenenWifi);
    wifiDeneme = WifiDeneme::Baglaniyor;
    wifiDenemeZamani = millis();
    Serial.println("Web: Trying the new Wi-Fi network.");
    return;
  }

  if (WiFi.status() == WL_CONNECTED &&
      WiFi.SSID() == denenenWifi.substring(0, denenenWifi.indexOf('|')) &&
      WiFi.localIP() != IPAddress(0, 0, 0, 0)) {
    if (profiliSakla(denenenWifi, true)) {
      wifiFormDurumu = "New Wi-Fi settings saved.";
      Serial.println("Web: Saved the new Wi-Fi settings.");
    } else {
      wifiFormDurumu = wifiBilgisi.isEmpty() ? "Could not save the settings." :
                        "Could not save the settings. Restored previous network settings.";
      Serial.println("Web: Could not save settings. Restoring the previous network.");
      wifiBaglantisiniKapat();
      wifiBaglan(wifiBilgisi);
    }
  } else if (millis() - wifiDenemeZamani >= WIFI_DENEME_SURESI) {
    wifiFormDurumu = wifiBilgisi.isEmpty() ? "Could not connect to the new network." :
                      "Could not connect to the new network. Restored previous network settings.";
    Serial.println("Web: Connection failed. Restoring the previous network.");
    wifiBaglantisiniKapat();
    wifiBaglan(wifiBilgisi);
  } else {
    return;
  }

  denenenWifi = "";
  wifiDeneme = WifiDeneme::Bosta;
  WiFi.setAutoReconnect(true);
}

String panelDurumuJson() {
  time_t epoch = time(nullptr);
  char json[650];
  const char *mod = ekranModu == EkranModu::Otomatik ? "auto" :
                    ekranModu == EkranModu::Gece ? "night" : "day";
  snprintf(json, sizeof(json),
           "{\"ekran\":%lu,\"gece\":%lu,\"ekranBasili\":%s,\"geceBasili\":%s,"
           "\"geceModu\":%s,\"ekranKaranlik\":%s,\"olcumSayfasi\":%s,"
           "\"mod\":\"%s\",\"sayfa\":\"%s\",\"geceEkrani\":%s,\"odaSkoru\":%d,"
           "\"havaSehir\":%d,\"tahminSayisi\":%d,\"ilkTahminSaati\":%d,"
           "\"directAp\":%s,\"directClients\":%u,\"tftLanguage\":\"%s\",\"epoch\":%lld,\"sht31\":%s,\"bh1750\":%s,\"kayitBellek\":%s,\"sonOlcumKaydi\":%lld,"
           "\"baslangic\":{\"wifiMs\":%lu,\"saatMs\":%lu,\"havaMs\":%lu}}",
           static_cast<unsigned long>(ekranButonu.sayac),
           static_cast<unsigned long>(geceButonu.sayac),
           ekranButonu.basili ? "true" : "false", geceButonu.basili ? "true" : "false",
           geceModu() ? "true" : "false", uykuBekliyor ? "true" : "false",
           sayfa == Olcumler ? "true" : "false", mod, sayfaAdlari[sayfa],
           geceEkrani ? "true" : "false", odaDurumu(), hava.sehir, tahminSayisi(), saatlikTahmin[0].saat,
           dogrudanAgHazir ? "true" : "false",
           dogrudanAgHazir ? static_cast<unsigned>(WiFi.softAPgetStationNum()) : 0U,
           tftTurkish ? "tr" : "en", static_cast<long long>(epoch >= GECERLI_SAAT_BASLANGICI ? epoch : 0),
           shtHazir && isfinite(sonSicaklik) && isfinite(sonNem) ? "true" : "false",
           isfinite(sonLux) ? "true" : "false", olcumBellekHazir ? "true" : "false",
           static_cast<long long>(sonOlcumKaydi()), static_cast<unsigned long>(ilkWifiMs),
           static_cast<unsigned long>(ilkSaatMs), static_cast<unsigned long>(ilkHavaMs));
  return json;
}

void ekranGuncelle(bool yeniOlcum);
void panelOnayi(String komut) {
  ekranGuncelle(false);
  komut.toLowerCase();
  jsonYanitVer(200, "{\"mesaj\":\"Applied.\",\"applied\":\"" + komut + "\"," + panelDurumuJson().substring(1));
}

void panelKomutunuIsle(const String &komut) {
  if (uykuBekliyor || ownership.waiting()) { wifiFormYaniti(409, "Display unavailable."); return; }
  for (int sira = 0; sira < SayfaSayisi; ++sira) {
    if (komut != sayfaKomutlari[sira]) continue;
    sayfayiSec(static_cast<Sayfa>(sira));
    panelOnayi(komut);
    return;
  }
  if (komut == "NEXT" || komut == "PREV") {
    sayfayiKaydir(komut == "NEXT" ? 1 : -1);
  } else if (komut == "AUTO") {
    ekranModunuSec(EkranModu::Otomatik);
  } else if (komut == "DAY") {
    ekranModunuSec(EkranModu::Gunduz);
  } else if (komut == "NIGHT") {
    ekranModunuSec(EkranModu::Gece);
  } else if (komut == "WAKE") {
    if (geceModu()) sayfayiOnIzle();
  } else if (komut == "LANG-EN" || komut == "LANG-TR") {
    const bool turkce = komut == "LANG-TR";
    if (turkce != tftTurkish) {
      if (!ayarlarHazir || !ayarlar.putBool("tftTurkish", turkce)) {
        wifiFormYaniti(503, "Could not save the settings.");
        return;
      }
      tftTurkish = turkce;
      ekranYenile = true;
    }
  } else if (komut.startsWith("TIME ")) {
    const char *deger = komut.c_str() + 5;
    char *son;
    long long saniye = strtoll(deger, &son, 10);
    if (*son || saniye < GECERLI_SAAT_BASLANGICI || saniye > 4102444800LL) {
      wifiFormYaniti(400, "Invalid time.");
      return;
    }
    timeval zaman = {static_cast<time_t>(saniye), 0};
    if (settimeofday(&zaman, nullptr) != 0) {
      wifiFormYaniti(500, "Could not set the time.");
      return;
    }
  } else {
    wifiFormYaniti(400, "Unknown display command.");
    return;
  }
  panelOnayi(komut);
}

void havaSehriSec(const String &metin) {
  if (metin.length() != 1 || metin[0] < '0' || metin[0] >= '0' + HAVA_SEHIR_ADEDI) {
    wifiFormYaniti(400, "Invalid city.");
    return;
  }
  const int sehir = metin[0] - '0';
  if (sehir != seciliHavaSehri) {
    if (!ayarlarHazir || ayarlar.putUChar("weatherCity", sehir) != sizeof(uint8_t)) {
      wifiFormYaniti(503, "Could not save the city.");
      return;
    }
    seciliHavaSehri = sehir;
    internetHavasi = InternetHavasi();
    havaOnbellekten = false;
    hava = HavaDurumu();
    tahminleriTemizle();
    if (sayfa == Hava) ekranYenile = true;
  }
  ++havaSurumu;
  sonrakiHavaIstegi = millis();
  havaHatasi = false;
  wifiFormYaniti(202, "Updating the forecast.");
}

void havaVerisiniUygula(const InternetHavasi &veri, bool onbellekten) {
  internetHavasi = veri;
  havaOnbellekten = onbellekten;
  ++havaVerisiSurumu;
  hava = {veri.sehir, static_cast<int>(lroundf(veri.sicaklik)), veri.kod,
          static_cast<int>(lroundf(veri.enDusuk)), static_cast<int>(lroundf(veri.enYuksek)),
          veri.gunduz != 0};
  if (sayfa == Hava) ekranYenile = true;
}

void havaOnbelleginiYukle() {
  InternetHavasi veri;
  if (!ayarlarHazir || ayarlar.getBytesLength("weatherCache1") != sizeof(veri) ||
      ayarlar.getBytes("weatherCache1", &veri, sizeof(veri)) != sizeof(veri)) return;
  if (!veri.hazir || veri.sehir != seciliHavaSehri || veri.zaman < GECERLI_SAAT_BASLANGICI) return;
  sonHavaKaydi = veri.zaman;
  havaVerisiniUygula(veri, true);
}

void internetHavasiniGuncelle() {
  if (!havaIstekleri) return;
  InternetHavasi sonuc;
  if (xQueueReceive(havaSonuclari, &sonuc, 0) == pdTRUE) {
    havaIstegiSuruyor = false;
    if (sonuc.istekNo == havaSurumu) {
      havaHatasi = !sonuc.hazir;
      if (sonuc.hazir) {
        if (!ilkHavaMs) ilkHavaMs = millis();
        sonrakiHavaIstegi = millis() + 600000;
        const bool sehirDegisti = internetHavasi.sehir != sonuc.sehir;
        havaVerisiniUygula(sonuc, false);
        if (ayarlarHazir && (sehirDegisti || sonuc.zaman - sonHavaKaydi >= HAVA_KAYIT_ARALIGI) &&
            ayarlar.putBytes("weatherCache1", &sonuc, sizeof(sonuc)) == sizeof(sonuc)) {
          sonHavaKaydi = sonuc.zaman;
        }
      } else if (!ilkHavaMs && ilkHavaTekrari < 2) {
        ++ilkHavaTekrari;
        sonrakiHavaIstegi = millis() + (ilkHavaTekrari == 1 ? 2500 : 7500);
      } else {
        sonrakiHavaIstegi = millis() + 60000;
      }
    }
  }
  const time_t simdi = time(nullptr);
  if (havaOnbellekten && simdi >= GECERLI_SAAT_BASLANGICI &&
      (internetHavasi.zaman > simdi + 900 || simdi - internetHavasi.zaman > HAVA_KAYIT_OMRU)) {
    internetHavasi = InternetHavasi();
    havaOnbellekten = false;
    hava = HavaDurumu();
    tahminleriTemizle();
    if (sayfa == Hava) ekranYenile = true;
  }
  if (wifiBagli && simdi >= GECERLI_SAAT_BASLANGICI && !havaIstegiSuruyor &&
      static_cast<int32_t>(millis() - sonrakiHavaIstegi) >= 0) {
    const HavaIstegi istek{seciliHavaSehri, havaSurumu};
    havaIstegiSuruyor = xQueueSend(havaIstekleri, &istek, 0) == pdTRUE;
  }
  static time_t sonSaat = -1;
  static uint32_t sonTahminSurumu = 0;
  if (!internetHavasi.hazir || (simdi / 3600 == sonSaat &&
      havaVerisiSurumu == sonTahminSurumu)) return;
  sonSaat = simdi / 3600;
  sonTahminSurumu = havaVerisiSurumu;
  tahminleriTemizle();
  int adet = 0;
  for (const auto &tahmin : internetHavasi.saatler) {
    if (tahmin.zaman <= simdi) continue;
    struct tm yerel = {};
    if (localtime_r(&tahmin.zaman, &yerel)) {
      saatlikTahmin[adet++] = {yerel.tm_hour, static_cast<int>(lroundf(tahmin.sicaklik)), tahmin.kod, tahmin.gunduz};
    }
    if (adet == TFT_TAHMIN_SAATI) break;
  }
  if (sayfa == Hava) ekranYenile = true;
}

void internetHavasiniGonder() {
  jsonYanitVer(200, havaDurumuJson(seciliHavaSehri, internetHavasi, havaHatasi, havaOnbellekten));
}

void usbKomut(const String &satir) {
  if (satir.length() < 14 || satir[12] != ' ') return;
  String kimlik = satir.substring(4, 12);
  String istek = satir.substring(13);
  usbIstek = true;
  if (istek == "MEMORY") {
    char stats[154];
    snprintf(stats, sizeof(stats), "{\"free\":%u,\"min\":%u,\"largest\":%u,\"stackMin\":%u}",
             ESP.getFreeHeap(), ESP.getMinFreeHeap(), ESP.getMaxAllocHeap(),
             static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
    jsonYanitVer(200, stats);
  } else if (istek == "TEST-WIFI-DROP") {
    // Serial only. Let the regular profile scheduler restore the station.
    if (!wifiBagli || wifiDeneme != WifiDeneme::Bosta || ownership.waiting() ||
        WiFi.softAPgetStationNum() || !kayitliProfilSayisi()) wifiFormYaniti(409, "Busy.");
    else {
      wifiBaglantisiniKapat(false);
      sonWifiBaslatma = millis();
      wifiDenenenProfil = -1;
      wifiFormYaniti(200, "Reconnecting.");
    }
  } else if (istek == "CHALLENGE") {
    String result = ownership.challenge();
    if (result.isEmpty()) wifiFormYaniti(503, "Ownership unavailable.");
    else jsonYanitVer(200, result);
  } else if (istek.startsWith("CLAIM ")) {
    if (uykuBekliyor || ekranButonu.basili || geceButonu.basili ||
        digitalRead(ILERI_PIN) == LOW || digitalRead(geceButonu.pin) == LOW ||
        !ownership.request(istek.substring(6))) wifiFormYaniti(409, "Pairing unavailable.");
    else wifiFormYaniti(202, "Confirm on TFT.");
  } else if (istek.startsWith("OWNER ")) {
    const String action = istek.substring(71);
    if (action == "RELEASE" || action.startsWith("MOVE ")) {
      if (istek[70] != ' ' || uykuBekliyor || ekranButonu.basili || geceButonu.basili ||
          digitalRead(ILERI_PIN) == LOW || digitalRead(geceButonu.pin) == LOW ||
          !ownership.change(action, istek.substring(6,70))) wifiFormYaniti(403, "Access denied.");
      else wifiFormYaniti(202, "Confirm on TFT.");
    } else if (istek.length() <= 71 || istek[70] != ' ' || !ownership.verify(action, istek.substring(6,70))) {
      wifiFormYaniti(403, "Access denied.");
    } else if (action == "READ") {
      char t[16], h[16], l[16];
      jsonDegeriYaz(t, sizeof(t), sonSicaklik);
      jsonDegeriYaz(h, sizeof(h), sonNem);
      jsonDegeriYaz(l, sizeof(l), sonLux);
      jsonYanitVer(200, String("{\"temperature\":") + t + ",\"humidity\":" + h + ",\"lux\":" + l +
                   ",\"page\":\"" + sayfaAdlari[sayfa] + "\",\"night\":" + (geceModu() ? "true}" : "false}"));
    } else if (action == "NIGHT" || action == "DAY" || action == "AUTO" ||
               action == "CLOCK" || action == "SENSORS" || action == "WEATHER" || action == "DEVICE") {
      panelKomutunuIsle(action);
    } else wifiFormYaniti(400, "Invalid action.");
  } else if (istek == "SCAN") wifiTaramasiniBaslat();
  else if (istek == "NETWORKS") tarananWifiAglariniGonder();
  else if (istek == "SAVED") kayitliAglariGonder();
  else if (istek.startsWith("SAVE ") || istek.startsWith("JOIN ") || istek.startsWith("FORGET ")) {
    kayitKomutunuIsle(istek);
  }
  else if (istek.startsWith("SCHEDULE ")) programKaydet(istek.substring(9));
  else if (istek == "DAYS") jsonYanitVer(olcumBellekHazir ? 200 : 503, olcumBellekHazir ? kayitGunleriJson() : "{}");
  else if (istek.startsWith("HISTORY ")) gecmisIstegi(istek.substring(8));
  else if (istek == "STATUS") olcumleriGonder();
  else if (istek == "BUTTONS") jsonYanitVer(200, panelDurumuJson());
  else if (istek.startsWith("PANEL ")) panelKomutunuIsle(istek.substring(6));
  else if (istek == "WEATHER") internetHavasiniGonder();
  else if (istek.startsWith("CITY ")) havaSehriSec(istek.substring(5));
  else if (istek.startsWith("CONNECT ")) {
    String bilgi = istek.substring(8);
    int ayirac = bilgi.indexOf('|');
    if (ayirac < 1) wifiFormYaniti(400, "Invalid network setting.");
    else wifiAyariniDene(bilgi.substring(0, ayirac), bilgi.substring(ayirac + 1), true);
  } else if (istek == "I2C") {
    char json[96];
    snprintf(json, sizeof(json), "{\"sht31\":%s,\"bh1750\":%s}",
             cevapVar(0x44) ? "true" : "false",
             (cevapVar(0x23) || cevapVar(0x5C)) ? "true" : "false");
    jsonYanitVer(200, json);
  } else wifiFormYaniti(404, "Unknown USB command.");
  usbIstek = false;
  // Avoid a second page-sized formatting allocation while serving history.
  Serial.printf("USB %s %d ", kimlik.c_str(), usbYanitKodu);
  Serial.print(usbYanitGovdesi);
  Serial.write('\n');
  usbYanitGovdesi = "";
}

void seriKomut(const String &satir) {
  if (satir.startsWith("USB ")) {
    usbKomut(satir);
    return;
  }
  if ((satir == "DURUM" || satir == "STATUS")) {
    Serial.println(wifiBilgisi.isEmpty() ? "Wi-Fi setup: WIFI network_name|password" :
                   (wifiBagli ? "Wi-Fi connected." : "Waiting for Wi-Fi."));
    if (wifiBagli) webAdresiYazdir();
    struct tm suAn;
    time_t saniye = time(nullptr);
    if (saniye >= GECERLI_SAAT_BASLANGICI && localtime_r(&saniye, &suAn)) {
      char metin[24];
      strftime(metin, sizeof(metin), "%d.%m.%Y %H:%M:%S", &suAn);
      Serial.printf("Istanbul: %s\n", metin);
    }
    return;
  }
  if (!satir.startsWith("WIFI ")) {
    Serial.println("Commands: WIFI network_name|password or STATUS");
    return;
  }

  if (wifiDeneme != WifiDeneme::Bosta || WiFi.scanComplete() == WIFI_SCAN_RUNNING) {
    Serial.println("A Wi-Fi scan or connection attempt is in progress.");
    return;
  }
  String yeniBilgi = satir.substring(5);
  if (!wifiBilgisiGecerli(yeniBilgi)) {
    Serial.println("Format: WIFI network_name|password");
    return;
  }
  if (!profiliSakla(yeniBilgi, true)) {
    Serial.println("Could not store Wi-Fi settings.");
    return;
  }

  wifiFormDurumu = "";
  wifiBaglantisiniKapat();
  wifiBaglan(wifiBilgisi);
  WiFi.setAutoReconnect(true);
  Serial.println("Wi-Fi settings saved. Connecting.");
}

void seriOku() {
  while (Serial.available()) {
    char karakter = Serial.read();
    if (karakter == '\r') continue;
    if (karakter == '\n') {
      if (satirTasti) Serial.println("Command too long.");
      else if (!seriSatir.isEmpty()) seriKomut(seriSatir);
      seriSatir = "";
      satirTasti = false;
    } else if (!satirTasti) {
      if (seriSatir.length() < 160) seriSatir += karakter;
      else satirTasti = true;
    }
  }
}

void agVeSaatGuncelle() {
  const uint32_t simdi = millis();
  const bool bagli = wifiDeneme != WifiDeneme::Baglaniyor &&
                     WiFi.status() == WL_CONNECTED && WiFi.localIP() != IPAddress(0, 0, 0, 0);
  if (bagli != wifiBagli) {
    wifiBagli = bagli;
    Serial.println(bagli ? "Wi-Fi connected." : "Wi-Fi disconnected.");
    ntpBaslatildi = false;
    if (bagli) {
      if (!ilkWifiMs) ilkWifiMs = simdi;
      const int aktifProfil = profilBul(WiFi.SSID());
      if (aktifProfil >= 0 && aktifProfil != wifiProfilleri.sonAg) {
        WifiProfilleri yeni = wifiProfilleri;
        yeni.sonAg = aktifProfil;
        profilleriSakla(yeni);
      }
      wifiDenenenProfilSayisi = 0;
      wifiDenenenProfil = -1;
      wifiProfilTuruBitti = false;
      // A phone normally resyncs its archive immediately after Wi-Fi returns.
      // Keep the existing forecast deadline and avoid opening TLS during that burst.
      if (!ilkHavaMs) sonrakiHavaIstegi = simdi;
      else if (static_cast<int32_t>(sonrakiHavaIstegi - simdi) < 20000)
        sonrakiHavaIstegi = simdi + 20000;
      paneliBaslat();
      webAdresiYazdir();
    } else {
      sonWifiBaslatma = simdi;
      paneliDurdur();
    }
  }
  if (wifiBagli) {
    const bool saatBekliyor = time(nullptr) < GECERLI_SAAT_BASLANGICI;
    if (!ntpBaslatildi || (saatBekliyor && simdi - ntpSonDeneme >= 20000)) {
      configTzTime(ISTANBUL_SAAT_DILIMI, "time.google.com", "pool.ntp.org", "time.cloudflare.com");
      ntpSonDeneme = simdi;
      if (!ntpBaslatildi) {
        mdnsHazir = MDNS.begin(CIHAZ_ADI);
        if (mdnsHazir) MDNS.addService("http", "tcp", 80);
      }
      ntpBaslatildi = true;
    }
    return;
  }
  if (elleDogrudanAcildi && !dogrudanInternetIstendi) return;
  if (wifiDeneme != WifiDeneme::Bosta || WiFi.scanComplete() == WIFI_SCAN_RUNNING) return;
  const int profilSayisi = kayitliProfilSayisi();
  if (!profilSayisi) return;

  // The AP shares the station radio. Keep the management session stable while
  // clients are connected. A user can still start a network change from the panel.
  if (dogrudanAgHazir && (wifiProfilTuruBitti || ilkWifiMs) &&
      WiFi.softAPgetStationNum() && !WiFi.STA.connected()) return;
  if (wifiDenenenProfil < 0) {
    if (simdi - sonWifiBaslatma >= WIFI_PROFIL_BEKLEME) wifiProfiliniDene(true);
    return;
  }

  const uint32_t bekleme = WiFi.STA.connected() ? WIFI_DHCP_BEKLEME :
      wifiProfilTuruBitti ? WIFI_YENIDEN_DENEME : WIFI_PROFIL_BEKLEME;
  if (simdi - sonWifiBaslatma < bekleme) return;
  if (wifiProfilTuruBitti) {
    wifiProfiliniDene(true);
  } else if (wifiDenenenProfilSayisi >= profilSayisi) {
    wifiProfilTuruBitti = true;
  } else {
    wifiProfiliniDene(false);
  }

}

uint16_t ekranRengi(uint16_t renk) {
  return geceModu() ? (renk & 0xF7DE) >> 1 : renk;
}

void yazi(int x, int y, uint8_t boy, uint16_t renk, const char *metin) {
  ekran.setTextSize(boy);
  ekran.setTextColor(ekranRengi(renk));
  ekran.setCursor(x, y);
  ekran.print(metin);
}

void sensorIkonu(int x, int y, int sensor) {
  if (sensor == 0) {
    uint16_t mercan = ekranRengi(0xFCAB);
    ekran.drawRoundRect(x + 3, y, 5, 10, 2, mercan);
    ekran.drawFastVLine(x + 5, y + 3, 6, mercan);
    ekran.fillCircle(x + 5, y + 9, 3, mercan);
  } else if (sensor == 1) {
    uint16_t mavi = ekranRengi(0x6DDF);
    ekran.fillTriangle(x + 1, y + 7, x + 5, y, x + 9, y + 7, mavi);
    ekran.fillCircle(x + 5, y + 7, 4, mavi);
    ekran.drawPixel(x + 3, y + 7, ekranRengi(ST77XX_WHITE));
  } else {
    uint16_t sari = ekranRengi(0xFED0);
    ekran.fillCircle(x + 5, y + 5, 3, sari);
    ekran.drawFastHLine(x, y + 5, 2, sari);
    ekran.drawFastHLine(x + 9, y + 5, 2, sari);
    ekran.drawPixel(x + 5, y, sari);
    ekran.drawPixel(x + 5, y + 10, sari);
    ekran.drawPixel(x + 1, y + 1, sari);
    ekran.drawPixel(x + 9, y + 1, sari);
    ekran.drawPixel(x + 1, y + 9, sari);
    ekran.drawPixel(x + 9, y + 9, sari);
  }
}

void ibreCiz(int merkezX, int merkezY, float tur, int uzunluk, uint16_t renk) {
  float aci = tur * TWO_PI;
  ekran.drawLine(merkezX, merkezY,
                 merkezX + lroundf(sinf(aci) * uzunluk),
                 merkezY - lroundf(cosf(aci) * uzunluk), ekranRengi(renk));
}

void saatCiz(const struct tm &suAn, bool hazir) {
  constexpr int merkezX = 37, merkezY = 56;
  ekran.fillRect(6, 25, 146, 62, ARKA_PLAN);
  ekran.drawCircle(merkezX, merkezY, 27, CERCEVE);
  ekran.drawCircle(merkezX, merkezY, 26, CERCEVE);
  for (int saat = 0; saat < 12; ++saat) {
    float aci = saat * TWO_PI / 12;
    int x = merkezX + lroundf(sinf(aci) * 23);
    int y = merkezY - lroundf(cosf(aci) * 23);
    ekran.fillCircle(x, y, saat % 3 == 0 ? 2 : 1, ekranRengi(IKINCIL_YAZI));
  }
  if (hazir) {
    ibreCiz(merkezX, merkezY, (suAn.tm_hour % 12 + suAn.tm_min / 60.0f) / 12, 14, ST77XX_WHITE);
    ibreCiz(merkezX, merkezY, suAn.tm_min / 60.0f, 20, VURGU);
    ekran.fillCircle(merkezX, merkezY, 2, ekranRengi(VURGU));
  }

  char saat[8] = "--:--";
  char tarih[16] = "--.--.----";
  if (hazir) {
    strftime(saat, sizeof(saat), "%H:%M", &suAn);
    strftime(tarih, sizeof(tarih), "%d.%m.%Y", &suAn);
  }
  yazi(78, 35, 2, ST77XX_WHITE, saat);
  yazi(78, 59, 1, IKINCIL_YAZI, tarih);
}

void saatGuncelle(bool tamCiz) {
  static time_t sonDakika = -2;
  static int sonDurum = -1;
  time_t saniye = time(nullptr);
  struct tm suAn = {};
  bool hazir = saniye >= GECERLI_SAAT_BASLANGICI && localtime_r(&saniye, &suAn);
  time_t dakika = hazir ? saniye / 60 : -1;
  if (tamCiz || dakika != sonDakika) {
    saatCiz(suAn, hazir);
    sonDakika = dakika;
    sonDurum = -1;
  }
  int durum = wifiBagli ? 2 : (kayitliProfilSayisi() ? 1 : 0);
  if (durum == sonDurum) return;
  sonDurum = durum;
  ekran.fillRect(126, 6, 31, 8, ARKA_PLAN);
  ekran.fillRect(78, 75, 78, 9, ARKA_PLAN);
  yazi(126, 6, 1, wifiBagli ? VURGU : IKINCIL_YAZI, wifiBagli ? "WiFi" : "--");
  const char *bilgi = durum == 0 ? tftText("Set up Wi-Fi", "Wi-Fi ayarla") : (durum == 1 ? tftText("Connecting", "Baglaniyor") : tftText("Sync time", "Saat bekle"));
  if (!hazir) yazi(76, 75, 1, VURGU, bilgi);
  else if (!wifiBagli) yazi(78, 75, 1, IKINCIL_YAZI, tftText("Offline", "Cevrimdisi"));
}

void olcumGuncelle(float lux) {
  if (!shtHazir && cevapVar(0x44)) shtHazir = sht.begin(0x44);
  float sicaklik = NAN, nem = NAN;
  if (shtHazir && !sht.readBoth(&sicaklik, &nem)) {
    shtHazir = false;
    sicaklik = nem = NAN;
  }
  sonSicaklik = sicaklik;
  sonNem = nem;
  sonLux = lux;
}

void olcumleriCiz() {
  char degerler[3][16] = {"--", "--", "--"};
  if (isfinite(sonSicaklik)) snprintf(degerler[0], 16, "%.1f\xF8" "C", sonSicaklik);
  if (isfinite(sonNem)) snprintf(degerler[1], 16, "%.1f%%", sonNem);
  if (isfinite(sonLux)) snprintf(degerler[2], 16, sonLux < 100 ? "%.1f lx" : "%.0f lx", sonLux);
  if (sayfa == Olcumler) {
    ekran.fillRect(5, 115, 150, 10, ARKA_PLAN);
    yazi(7, 116, 1, IKINCIL_YAZI, tftText("Sleep: 15.6-19.4 C", "Uyku: 15.6-19.4 C"));
  }
  const OlcumDurumu durumlar[] = {aralikDurumu(sonSicaklik, 15.6f, 19.4f), nemDurumu(), isikDurumu()};
  const char *etiketler[3][5] = {
    {tftText("No data", "Veri yok"), tftText("Cold", "Soguk"), tftText("In range", "Uygun"), tftText("Hot", "Sicak"), tftText("Hot", "Sicak")},
    {tftText("No data", "Veri yok"), tftText("Dry", "Kuru"), tftText("In range", "Uygun"), tftText("Humid", "Nemli"), tftText("Humid", "Nemli")},
    {tftText("No data", "Veri yok"), tftText("Low", "Dusuk"), tftText("In range", "Uygun"), tftText("Bright", "Parlak"), tftText("Bright", "Parlak")}
  };
  for (int i = 0; i < 3; ++i) {
    if (sayfa == Olcumler) {
      int y = 33 + 30 * i;
      ekran.fillRect(25, y + 7, 48, 8, ARKA_PLAN);
      const OlcumDurumu durum = durumlar[i];
      const bool geceyeUygun = durum == OlcumDurumu::Uygun;
      const uint16_t renk = durum == OlcumDurumu::VeriYok ? IKINCIL_YAZI :
                            geceyeUygun ? 0x87CD : 0xFED0;
      const char *etiket = etiketler[i][static_cast<int>(durum)];
      if (i == 2 && durum == OlcumDurumu::VeriYok && isfinite(sonLux)) {
        // Descriptive ambient bands from Microsoft's Understanding and Interpreting Lux Values.
        if (sonLux <= 50) etiket = tftText("Dark", "Karanlik");
        else if (sonLux <= 400) etiket = tftText("Dim", "Los");
        else if (sonLux <= 1000) etiket = tftText("Normal", "Normal");
        else etiket = tftText("Bright", "Aydinlik");
      }
      yazi(25, y + 7, 1, renk, etiket);
      ekran.fillRect(73, y, 78, 16, ARKA_PLAN);
      int boy = strlen(degerler[i]) <= 6 ? 2 : 1;
      yazi(149 - 6 * boy * strlen(degerler[i]), y + (boy == 1 ? 4 : 0),
           boy, ST77XX_WHITE, degerler[i]);
    } else {
      int x = 5 + 53 * i;
      ekran.fillRect(x, 111, 49, 10, ARKA_PLAN);
      yazi(x, 112, 1, ST77XX_WHITE, degerler[i]);
    }
  }
}

const char *havaAciklamasi(int kod) {
  if (kod == 0) return tftText("Clear", "Acik");
  if (kod <= 3) return tftText("Cloudy", "Bulutlu");
  if (kod <= 48) return tftText("Fog", "Sisli");
  if ((kod >= 71 && kod <= 77) || (kod >= 85 && kod <= 86)) return tftText("Snow", "Kar");
  if (kod >= 95) return tftText("Storm", "Firtina");
  return tftText("Rain", "Yagmur");
}

void havaSimgesiCiz(int x, int y, int boy, int kod, bool gunduz) {
  uint16_t sari = ekranRengi(0xFED0), bulut = ekranRengi(0xBE7B), mavi = ekranRengi(0x6DDF);
  if (kod <= 2 && !gunduz) {
    const int my = kod == 0 ? y : y - 4 * boy;
    ekran.fillCircle(x, my, 5 * boy, sari);
    ekran.fillCircle(x + 2 * boy, my - 2 * boy, 4 * boy, ARKA_PLAN);
  } else if (kod <= 2) {
    int sx = kod == 0 ? x : x - 3 * boy;
    int sy = kod == 0 ? y : y - 3 * boy;
    ekran.fillCircle(sx, sy, 3 * boy, sari);
    for (int i = 0; i < 8; ++i) {
      float aci = i * TWO_PI / 8;
      ekran.drawLine(sx + lroundf(cosf(aci) * 4 * boy), sy + lroundf(sinf(aci) * 4 * boy),
                     sx + lroundf(cosf(aci) * 6 * boy), sy + lroundf(sinf(aci) * 6 * boy), sari);
    }
  }
  if (kod == 0) return;

  int taban = (kod >= 45) ? y - 2 * boy : y;
  ekran.fillCircle(x - 3 * boy, taban, 3 * boy, bulut);
  ekran.fillCircle(x + boy, taban - boy, 4 * boy, bulut);
  ekran.fillRoundRect(x - 6 * boy, taban, 13 * boy, 3 * boy, boy, bulut);
  if (kod >= 95) {
    ekran.fillTriangle(x, y + boy, x - 2 * boy, y + 4 * boy, x + boy, y + 4 * boy, sari);
    ekran.fillTriangle(x, y + 3 * boy, x + 3 * boy, y + 3 * boy, x - boy, y + 7 * boy, sari);
  } else if ((kod >= 71 && kod <= 77) || (kod >= 85 && kod <= 86)) {
    for (int i = -3; i <= 3; i += 3) ekran.fillCircle(x + i * boy, y + 5 * boy, boy, ekranRengi(ST77XX_WHITE));
  } else if (kod >= 51) {
    for (int i = -3; i <= 3; i += 3) {
      ekran.drawLine(x + i * boy, y + 3 * boy, x + (i - 1) * boy, y + 6 * boy, mavi);
    }
  } else if (kod >= 45) {
    ekran.drawFastHLine(x - 5 * boy, y + 3 * boy, 10 * boy, bulut);
    ekran.drawFastHLine(x - 4 * boy, y + 6 * boy, 10 * boy, bulut);
  }
}

int havaBeklemeDurumu() {
  if (!wifiBagli) return kayitliProfilSayisi() ? 1 : 0;
  if (time(nullptr) < GECERLI_SAAT_BASLANGICI) return 2;
  return havaHatasi ? 4 : 3;
}

void havaSayfasiniCiz(bool eski) {
  if (hava.sehir < 0) {
    yazi(10, 49, 1, VURGU, havaSehirleri[seciliHavaSehri]);
    const char *durumlar[] = {tftText("Set up Wi-Fi", "Wi-Fi ayarla"), tftText("Connecting to Wi-Fi", "Wi-Fi baglaniyor"), tftText("Syncing time", "Saat esleniyor"),
                            tftText("Getting forecast", "Tahmin aliniyor"), tftText("Retrying weather", "Hava tekrar denenecek")};
    yazi(10, 65, 1, IKINCIL_YAZI, durumlar[havaBeklemeDurumu()]);
    return;
  }
  char deger[28];
  yazi(9, 27, 1, VURGU, havaSehirleri[hava.sehir]);
  if (eski) yazi(93, 27, 1, VURGU, tftText("Stale data", "Eski veri"));
  havaSimgesiCiz(28, 50, 2, hava.kod, hava.gunduz);
  snprintf(deger, sizeof(deger), "%d\xF8" "C", hava.sicaklik);
  yazi(57, 38, 2, ST77XX_WHITE, deger);
  yazi(57, 57, 1, IKINCIL_YAZI, havaAciklamasi(hava.kod));
  snprintf(deger, sizeof(deger), tftText("Low %d / High %d", "Min %d / Maks %d"), hava.enDusuk, hava.enYuksek);
  yazi(9, 70, 1, IKINCIL_YAZI, deger);
  ekran.drawFastHLine(8, 80, 144, CERCEVE);

  if (!tahminSayisi()) {
    yazi(9, 96, 1, IKINCIL_YAZI, tftText("No hourly forecast", "Saatlik tahmin yok"));
    return;
  }
  for (int i = 0; i < TFT_TAHMIN_SAATI; ++i) {
    const auto &tahmin = saatlikTahmin[i];
    if (tahmin.saat < 0) continue;
    int x = 29 + 51 * i;
    snprintf(deger, sizeof(deger), "%02d:00", tahmin.saat);
    yazi(x - 15, 86, 1, IKINCIL_YAZI, deger);
    havaSimgesiCiz(x, 104, 1, tahmin.kod, tahmin.gunduz != 0);
    snprintf(deger, sizeof(deger), "%d\xF8" "C", tahmin.sicaklik);
    yazi(x - 3 * strlen(deger), 117, 1, ST77XX_WHITE, deger);
  }
}

uint16_t durumRengi(int durum) {
  return durum < 0 ? IKINCIL_YAZI : durum == 3 ? 0x87CD :
         durum == 2 ? 0xFED0 : 0xFCAB;
}

void yuzCiz(int x, int y, int yaricap, int durum) {
  uint16_t renk = durumRengi(durum);
  uint16_t cizgi = ekranRengi(renk);
  ekran.drawCircle(x, y, yaricap, cizgi);
  if (durum < 0) {
    yazi(x - 3, y - 4, 1, renk, "?");
    return;
  }

  const int yan = yaricap * 3 / 7;
  const int ic = yan / 2;
  ekran.fillCircle(x - yan, y - yaricap / 4, yaricap / 10, cizgi);
  ekran.fillCircle(x + yan, y - yaricap / 4, yaricap / 10, cizgi);
  const int ust = y + yaricap / 4;
  const int alt = y + yaricap / 2;
  const int orta = durum == 3 ? alt : ust;
  const int kenar = durum == 1 ? alt : ust;
  ekran.drawLine(x - yan, kenar, x - ic, orta, cizgi);
  ekran.drawFastHLine(x - ic, orta, 2 * ic + 1, cizgi);
  ekran.drawLine(x + ic, orta, x + yan, kenar, cizgi);
}

void cihazSatiri(int y, const char *etiket, const char *durum, uint16_t renk) {
  yazi(9, y, 1, IKINCIL_YAZI, etiket);
  yazi(151 - 6 * strlen(durum), y, 1, renk, durum);
}

void cihazTusunuCiz(int y, const char *etiket, bool basili, uint32_t sayac) {
  cihazSatiri(y, etiket, basili ? tftText("Held", "Basili") : sayac ? tftText("Detected", "Algilandi") : tftText("Not pressed", "Basilmadi"),
             sayac || basili ? 0x87CD : IKINCIL_YAZI);
}

void wifiSimgesiCiz(int x, int y, int seviye) {
  const uint16_t soluk = ekranRengi(CERCEVE);
  const uint16_t etkin = ekranRengi(ST77XX_WHITE);
  for (int kavis = 1; kavis <= 3; ++kavis) {
    const uint16_t renk = kavis <= seviye ? etkin : soluk;
    const int yaricap = 4 * kavis;
    int onceX = x - lroundf(yaricap * 0.71f);
    int onceY = y - lroundf(yaricap * 0.71f);
    for (int adim = -2; adim <= 3; ++adim) {
      const float aci = adim * PI / 12.0f;
      int yeniX = x + lroundf(yaricap * sinf(aci));
      int yeniY = y - lroundf(yaricap * cosf(aci));
      ekran.drawLine(onceX, onceY, yeniX, yeniY, renk);
      ekran.drawLine(onceX, onceY - 1, yeniX, yeniY - 1, renk);
      onceX = yeniX;
      onceY = yeniY;
    }
  }
  ekran.fillCircle(x, y, 1, seviye > 0 ? etkin : soluk);
}

void cihazSayfasiniCiz() {
  ekran.fillRect(8, 27, 144, 98, ARKA_PLAN);
  if (dogrudanAgHazir) {
    yazi(9, 28, 1, ST77XX_WHITE, CIHAZ_ADI);
    const String parola = String(tftText("Pass: ", "Sifre: ")) + dogrudanAgParolasi;
    yazi(9, 39, 1, VURGU, parola.c_str());
    const String apIp = String("IP: ") + WiFi.softAPIP().toString();
    yazi(9, 50, 1, VURGU, apIp.c_str());
  } else if (wifiBagli) {
    String ad = WiFi.SSID();
    const char *turkce[] = {"ç", "ğ", "ı", "ö", "ş", "ü", "Ç", "Ğ", "İ", "Ö", "Ş", "Ü"};
    const char *latin[] = {"c", "g", "i", "o", "s", "u", "C", "G", "I", "O", "S", "U"};
    for (int i = 0; i < 12; ++i) ad.replace(turkce[i], latin[i]);
    for (size_t i = 0; i < ad.length(); ++i) {
      if (ad[i] < ' ' || ad[i] > '~') ad[i] = '?';
    }
    yazi(9, 28, 1, ST77XX_WHITE, ad.substring(0, 23).c_str());
    if (ad.length() > 23) yazi(9, 39, 1, ST77XX_WHITE, ad.substring(23).c_str());
    const int seviye = wifiSinyalSeviyesi(WiFi.RSSI());
    wifiSimgesiCiz(19, 62, seviye);
    const String adres = WiFi.localIP().toString();
    yazi(34, 53, 1, VURGU, adres.c_str());
  } else {
    wifiSimgesiCiz(19, 45, 0);
    yazi(34, 36, 1, IKINCIL_YAZI, tftText("Wi-Fi offline", "Wi-Fi cevrimdisi"));
  }
  ekran.drawFastHLine(9, 67, 142, CERCEVE);
  const bool isiVar = shtHazir && isfinite(sonSicaklik) && isfinite(sonNem);
  const bool isikVar = isfinite(sonLux);
  cihazSatiri(74, tftText("Temp/Humidity", "Isi/nem SHT31"), isiVar ? tftText("Reading", "Olcum var") : tftText("No reading", "Olcum yok"), isiVar ? 0x87CD : 0xFCAB);
  cihazSatiri(87, tftText("Light BH1750", "Isik BH1750"), isikVar ? tftText("Reading", "Olcum var") : tftText("No reading", "Olcum yok"), isikVar ? 0x87CD : 0xFCAB);
  cihazTusunuCiz(100, tftText("Button 1", "Buton 1"), ekranButonu.basili, ekranButonu.sayac);
  cihazTusunuCiz(113, tftText("Button 2", "Buton 2"), geceButonu.basili, geceButonu.sayac);
}

void geceEkraniniCiz(bool tamCiz, time_t epoch, const struct tm &simdi) {
  static time_t sonDakika = -2;
  static int sonSkor = -2;
  const time_t dakika = epoch >= GECERLI_SAAT_BASLANGICI ? epoch / 60 : -1;
  const int skor = odaDurumu();
  if (tamCiz) {
    ekran.fillScreen(ST77XX_BLACK);
    yazi(50, 11, 1, IKINCIL_YAZI, "SleepAware");
  }
  if (tamCiz || dakika != sonDakika) {
    char saat[8] = "--:--";
    if (dakika >= 0) strftime(saat, sizeof(saat), "%H:%M", &simdi);
    ekran.fillRect(18, 29, 124, 34, ST77XX_BLACK);
    yazi(21, 31, 4, 0xC618, saat);
    sonDakika = dakika;
  }
  if (!tamCiz && skor == sonSkor) return;
  sonSkor = skor;
  ekran.fillRect(10, 69, 140, 55, ST77XX_BLACK);
  yuzCiz(80, 86, 14, skor < 0 ? -1 : skor == 0 ? 1 : skor);
  const char *etiket = skor < 0 ? tftText("Waiting for readings", "Olcum bekleniyor") : skor == 3 ? tftText("Room in range", "Oda uygun") :
                       skor == 2 ? tftText("Room is fair", "Oda orta") : tftText("Check the room", "Odayi kontrol et");
  yazi((160 - 6 * strlen(etiket)) / 2, 110, 1, durumRengi(skor), etiket);
}

void ekranGuncelle(bool yeniOlcum) {
  if (uykuBekliyor) return;
  if (ownership.waiting()) {
    if (!claimDrawn) {
      ekran.fillScreen(ARKA_PLAN);
      yazi(6, 8, 1, VURGU, ownership.removing() ? tftText("Remove owner?", "Sahip kaldirilsin mi?") :
           ownership.replacing() ? tftText("Transfer ownership?", "Sahip degissin mi?") :
           tftText("Pair account?", "Hesap eslensin mi?"));
      yazi(6, 32, 2, ST77XX_WHITE, ownership.fingerprint().c_str());
      yazi(6, 63, 1, ST77XX_WHITE, tftText("Match code on Mac", "Mac kodunu kontrol et"));
      yazi(6, 84, 1, VURGU, tftText("1 Confirm   2 Cancel", "1 Onayla   2 Iptal"));
      yazi(6, 106, 1, IKINCIL_YAZI, tftText("Expires in 60 seconds", "60 saniye gecerli"));
      claimDrawn = true;
    }
    return;
  }
  time_t epoch = time(nullptr);
  struct tm simdi = {};
  otomatikGece = epoch >= GECERLI_SAAT_BASLANGICI && localtime_r(&epoch, &simdi) &&
                 uykuAraligi(simdi.tm_hour * 60 + simdi.tm_min);
  if (onIzleme && millis() - onIzlemeZamani >= ON_IZLEME_MS) onIzleme = false;
  bool gece = geceModu() && !onIzleme;
  if (gece != geceEkrani) {
    geceEkrani = gece;
    ekranYenile = true;
  }
  if (geceEkrani) {
    geceEkraniniCiz(ekranYenile, epoch, simdi);
    ekranYenile = false;
    return;
  }

  static bool sonHavaEski = false;
  bool havaEski = hava.sehir >= 0 && (havaOnbellekten || epoch - internetHavasi.zaman >= 1800);
  static int sonHavaBekleme = -1;
  int havaBekleme = havaBeklemeDurumu();
  if (sayfa == Hava && hava.sehir < 0 && havaBekleme != sonHavaBekleme) ekranYenile = true;
  sonHavaBekleme = havaBekleme;
  if (sayfa == Hava && havaEski != sonHavaEski) ekranYenile = true;
  sonHavaEski = havaEski;

  if (ekranYenile) {
    ekran.fillScreen(ARKA_PLAN);
    const char *basliklar[] = {"SleepAware", tftText("Measurements", "Olcumler"), tftText("Weather", "Hava"), tftText("Device", "Cihaz")};
    yazi(5, 4, 2, ST77XX_WHITE, basliklar[sayfa]);
    ekran.drawFastHLine(5, 21, 150, CERCEVE);
  }
  if (sayfa == Hava) {
    if (ekranYenile) havaSayfasiniCiz(havaEski);
  } else if (sayfa == Cihaz) {
    static uint8_t sonDurum = 0;
    uint8_t durum = ekranButonu.basili | (geceButonu.basili << 1) | (wifiBagli << 2);
    if (ekranYenile || yeniOlcum || durum != sonDurum) cihazSayfasiniCiz();
    sonDurum = durum;
  } else {
    if (ekranYenile) {
      const char *etiketler[] = {tftText("Temp", "Isi"), tftText("Humidity", "Nem"), tftText("Light", "Isik")};
      if (sayfa == Saat) ekran.drawFastHLine(5, 90, 150, CERCEVE);
      for (int i = 0; i < 3; ++i) {
        if (sayfa == Olcumler) {
          int y = 31 + 30 * i;
          ekran.drawRoundRect(5, y - 4, 150, 25, 5, CERCEVE);
          sensorIkonu(11, y + 3, i);
          yazi(25, y + 1, 1, VURGU, etiketler[i]);
        } else {
          int x = 5 + 53 * i;
          sensorIkonu(x, 96, i);
          yazi(x + 14, 98, 1, VURGU, i == 1 ? tftText("RH", "Nem") : etiketler[i]);
        }
      }
    }
    if (sayfa == Saat) saatGuncelle(ekranYenile);
    if (ekranYenile || yeniOlcum) olcumleriCiz();
  }
  ekranYenile = false;
}

void uykuyaGir() {
  if (esp_sleep_enable_gpio_wakeup_on_hp_periph_powerdown(1ULL << ILERI_PIN, ESP_GPIO_WAKEUP_GPIO_LOW)
      != ESP_OK) {
    Serial.println("Could not configure GPIO wake from deep sleep.");
    uykuBekliyor = false;
    ekranYenile = true;
    return;
  }
  // Keep scanning the black frame while the TFT backlight is powered.
  gpio_hold_en(EKRAN_CS);
  gpio_hold_en(EKRAN_RST);
  gpio_deep_sleep_hold_en();
  if (panelHazir) webSunucusu.stop();
  WiFi.mode(WIFI_OFF);
  esp_deep_sleep_start();
}

void setup() {
  Serial.begin(115200);
  setenv("TZ", ISTANBUL_SAAT_DILIMI, 1);
  tzset();
  Wire.begin(4, 5);
  // Release any sleep holds after setting inactive levels for the TFT.
  for (gpio_num_t pin : {EKRAN_CS, EKRAN_RST}) {
    gpio_set_level(pin, 1);
    gpio_set_direction(pin, GPIO_MODE_OUTPUT);
    gpio_hold_dis(pin);
  }
  gpio_deep_sleep_hold_dis();
  SPI.begin(6, -1, 7, -1); // SCLK ve MOSI, CS ekran kütüphanesinde
  ekran.initR(INITR_BLACKTAB);
  ekran.setSPISpeed(8000000);
  ekran.setRotation(1);
  ekran.setTextWrap(false);
  ekran.cp437(true);
  ekranButonu.baslat(esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_GPIO);
  pinMode(geceButonu.pin, INPUT_PULLUP);
  const bool dogrudanAgIstendi = digitalRead(geceButonu.pin) == LOW;
  geceButonu.baslat(dogrudanAgIstendi);

  webYollariniAyarla();
  WiFi.onEvent([](arduino_event_id_t, arduino_event_info_t bilgi) {
    static int sonNeden = -1;
    static uint32_t sonBildirim = 0;
    const int neden = bilgi.wifi_sta_disconnected.reason;
    const uint32_t simdi = millis();
    if (neden != sonNeden || simdi - sonBildirim >= 10000) {
      Serial.printf("Wi-Fi disconnect reason: %d\n", neden);
      sonNeden = neden;
      sonBildirim = simdi;
    }
  }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  WiFi.persistent(false);
  WiFi.setHostname(CIHAZ_ADI);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  ownership.begin();
  ayarlarHazir = ayarlar.begin("sleepaware", false);
  wifiProfilleriniYukle();
  if (ayarlarHazir) {
    uint32_t program = ayarlar.getUInt("sleepWindow", (23U * 60 << 16) | (7 * 60));
    if ((program >> 16) < 1440 && (program & 65535) < 1440 && (program >> 16) != (program & 65535)) {
      uykuBaslangici = program >> 16;
      uyanmaDakikasi = program & 65535;
    }
    tftTurkish = ayarlar.getBool("tftTurkish", false);
    int kayitliSehir = ayarlar.getUChar("weatherCity", 0);
    if (kayitliSehir < HAVA_SEHIR_ADEDI) seciliHavaSehri = kayitliSehir;
  }
  elleDogrudanAcildi = dogrudanAgIstendi;
  if (elleDogrudanAcildi || !wifiProfiliniDene(true)) dogrudanAgiBaslat();
  havaOnbelleginiYukle();
  havaGoreviniBaslat();
  havaHatasi = !havaIstekleri;
  olcumBellekHazir = gecmisBaslat(ayarlar, ayarlarHazir);
}

void loop() {
  static bool bleBaslatmaDenendi = false;
  static uint32_t sonOlcum = 0;
  static bool ilkOlcum = true;
  static bool olcumSuruyor = false;
  static uint8_t isikAdresi = 0;
  seriOku();
  wifiDenemesiniGuncelle();
  agVeSaatGuncelle();
  // Give the saved Wi-Fi network its first association attempt before advertising BLE.
  // The timeout still makes BLE available when the network is out of range.
  if (!bleBaslatmaDenendi && (wifiBagli || millis() >= WIFI_PROFIL_BEKLEME)) {
    bleBaslatmaDenendi = true;
    bleBaslat(CIHAZ_ADI);
  }
  if (!ilkSaatMs && time(nullptr) >= GECERLI_SAAT_BASLANGICI) ilkSaatMs = millis();
  internetHavasiniGuncelle();
  const uint32_t simdi = millis();
  if (!dogrudanAgHazir && (ilkHavaMs || wifiProfilTuruBitti || simdi >= DOGRUDAN_AG_BEKLEME) &&
      simdi - dogrudanAgSonDeneme >= 1000) {
    dogrudanAgiBaslat();
  }
  butonlariOku();
  if (uykuBekliyor && !ekranButonu.basili) uykuyaGir();
  if (!olcumSuruyor && (ilkOlcum || millis() - sonOlcum >= 1500)) {
    isikAdresi = isikOlcumunuBaslat();
    sonOlcum = millis();
    ilkOlcum = false;
    olcumSuruyor = true;
  }
  bool olcumZamani = olcumSuruyor && (!isikAdresi || millis() - sonOlcum >= 180);
  if (olcumZamani) {
    olcumSuruyor = false;
    olcumGuncelle(isikOku(isikAdresi));
    bleOlcumYayinla(sonSicaklik, sonNem, sonLux);
    time_t zaman = time(nullptr);
    if (zaman >= GECERLI_SAAT_BASLANGICI) gecmiseKaydet(zaman, sonSicaklik, sonNem, sonLux, isikHedefi());
  }
  BleEkranKomutu bleKomutu{};
  if (!uykuBekliyor) {
    bleKomutu = bleEkranKomutunuAl();
    if (ownership.waiting()) bleKomutu = {};
    if (bleKomutu.istek && bleKomutu.islem == BleEkranIslemi::GeceModu) {
      constexpr EkranModu modlar[] = {EkranModu::Gunduz, EkranModu::Gece, EkranModu::Otomatik};
      ekranModunuSec(modlar[bleKomutu.deger]);
    } else if (bleKomutu.istek) {
      sayfayiSec(static_cast<Sayfa>(bleKomutu.deger));
    }
  }
  ekranGuncelle(olcumZamani);
  if (!uykuBekliyor) {
    const bool sayfaKomutu = bleKomutu.islem == BleEkranIslemi::Sayfa;
    bleIsikHedefiniYayinla(isikHedefi());
    bleEkranDurumunuYayinla(geceModu(), geceEkrani, sayfaKomutu ? 0 : bleKomutu.istek);
    const time_t zaman = time(nullptr);
    static int8_t rssi = 0;
    if (!wifiBagli) rssi = 0;
    else if (olcumZamani || !rssi) rssi = WiFi.RSSI();
    const IPAddress adres = wifiBagli ? WiFi.localIP() : IPAddress(0, 0, 0, 0);
    const uint8_t ip[] = {adres[0], adres[1], adres[2], adres[3]};
    uint8_t bayraklar = 0;
    if (wifiBagli) bayraklar |= BleWifi;
    if (zaman >= GECERLI_SAAT_BASLANGICI) bayraklar |= BleSaat;
    if (wifiBagli && hava.sehir >= 0 && !havaOnbellekten && !havaHatasi &&
        zaman - internetHavasi.zaman < 1800) bayraklar |= BleCanliHava;
    if (dogrudanAgHazir) bayraklar |= BleDogrudanAg;
    if (shtHazir && isfinite(sonSicaklik) && isfinite(sonNem)) bayraklar |= BleSht31;
    if (isfinite(sonLux)) bayraklar |= BleBh1750;
    if (olcumBellekHazir) bayraklar |= BleGecmis;
    if (ekranModu == EkranModu::Otomatik) bayraklar |= BleOtomatikEkran;
    bleCihazDurumunuYayinla(sayfa, bayraklar, rssi, ip, sayfaKomutu ? bleKomutu.istek : 0,
                           (bayraklar & BleSaat) ? static_cast<uint32_t>(zaman) : 0);
  }
  if (panelHazir) webSunucusu.handleClient();
  delay(20);
}
