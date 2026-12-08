#pragma once

#include <stdint.h>

void bleBaslat(const char *cihazAdi);
void bleOlcumYayinla(float sicaklik, float nem, float lux);
enum class BleEkranIslemi : uint8_t { GeceModu, Sayfa };
struct BleEkranKomutu {
  BleEkranIslemi islem;
  uint8_t deger;
  uint8_t istek;
};
BleEkranKomutu bleEkranKomutunuAl();

enum BleCihazBayragi : uint8_t {
  BleWifi = 1 << 0,
  BleSaat = 1 << 1,
  BleCanliHava = 1 << 2,
  BleDogrudanAg = 1 << 3,
  BleSht31 = 1 << 4,
  BleBh1750 = 1 << 5,
  BleGecmis = 1 << 6,
  BleOtomatikEkran = 1 << 7,
};
void bleCihazDurumunuYayinla(uint8_t sayfa, uint8_t bayraklar, int8_t rssi,
                           const uint8_t (&ip)[4], uint8_t istek, uint32_t zaman);
void bleEkranDurumunuYayinla(bool geceModu, bool geceEkrani, uint8_t istek = 0);

void bleIsikHedefiniYayinla(int hedef);
