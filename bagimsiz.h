#pragma once

#include <Arduino.h>
#include <freertos/queue.h>

class Preferences;
class WebServer;

constexpr int HAVA_SAAT_ADEDI = 16;
constexpr int HAVA_SEHIR_ADEDI = 7;

struct HavaSaati {
  time_t zaman = 0;
  float sicaklik = 0;
  int kod = 0;
  int gunduz = 0;
  int yagis = -1;
};

struct HavaIstegi {
  int sehir;
  uint32_t istekNo;
};

struct InternetHavasi {
  int sehir = -1;
  uint32_t istekNo = 0;
  bool hazir = false;
  time_t zaman = 0;
  float sicaklik = 0, hissedilen = 0, ruzgar = 0, enDusuk = 0, enYuksek = 0;
  int kod = 0, gunduz = 0;
  HavaSaati saatler[HAVA_SAAT_ADEDI];
};

extern const char *const havaSehirleri[HAVA_SEHIR_ADEDI];
extern QueueHandle_t havaIstekleri;
extern QueueHandle_t havaSonuclari;

void havaGoreviniBaslat();
String havaDurumuJson(int sehir, const InternetHavasi &hava, bool hata, bool onbellekten);
bool gecmisBaslat(Preferences &ayarlar, bool ayarlarHazir);
time_t sonOlcumKaydi();
void gecmiseKaydet(time_t zaman, float sicaklik, float nem, float lux, int hedef);
void gecmisiIndir(WebServer &sunucu);

String gecmisParcasi(long gun, long konum);

String kayitGunleriJson();
