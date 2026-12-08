#include "sleepaware_ble.h"

#include <Arduino.h>
#include <BLE.h>
#include <freertos/queue.h>
#include <services/gatt/ble_svc_gatt.h>

namespace {
const BLEUUID hizmet("DF14889E-34D0-4BB5-B43C-723837EFB361");
const BLEUUID sicaklikUuid("DF14889E-34D0-4BB5-B43C-723837EFB362");
const BLEUUID nemUuid("DF14889E-34D0-4BB5-B43C-723837EFB363");
const BLEUUID luxUuid("DF14889E-34D0-4BB5-B43C-723837EFB364");
const BLEUUID ekranUuid("DF14889E-34D0-4BB5-B43C-723837EFB365");
const BLEUUID komutUuid("DF14889E-34D0-4BB5-B43C-723837EFB366");

const BLEUUID cihazUuid("DF14889E-34D0-4BB5-B43C-723837EFB367");
const BLEUUID sayfaKomutUuid("DF14889E-34D0-4BB5-B43C-723837EFB368");

BLECharacteristic sicaklikOzelligi, nemOzelligi, luxOzelligi, ekranOzelligi, cihazOzelligi;
BLECharacteristic hedefOzelligi;
QueueHandle_t ekranKomutuKuyrugu = nullptr;
bool bleHazir = false;

void olcumYayinla(BLECharacteristic &ozellik, float deger) {
  char metin[16] = "NA";
  if (isfinite(deger)) snprintf(metin, sizeof(metin), "%.2f", deger);
  ozellik.setValue(reinterpret_cast<const uint8_t *>(metin), strlen(metin));
  ozellik.notify();
}
void ekranKomutunuDinle(BLECharacteristic &ozellik, BleEkranIslemi islem, uint8_t enBuyukDeger) {
  ozellik.onWrite([islem, enBuyukDeger](BLECharacteristic &gelen, const BLEConnInfo &baglanti) {
    if (!baglanti.isEncrypted() || !baglanti.isBonded()) return;
    size_t boyut;
    const uint8_t *veri = gelen.getValue(&boyut);
    if (boyut != 2 || veri[0] > enBuyukDeger || veri[1] == 0) return;
    const BleEkranKomutu komut = {islem, veri[0], veri[1]};
    // The sketch task owns the TFT. Clients wait for confirmation between writes.
    xQueueOverwrite(ekranKomutuKuyrugu, &komut);
  });
}
}  // namespace

void bleBaslat(const char *cihazAdi) {
  ekranKomutuKuyrugu = xQueueCreate(1, sizeof(BleEkranKomutu));
  if (!ekranKomutuKuyrugu) {
    Serial.println("SleepAware BLE command queue failed.");
    return;
  }
  BTStatus sonuc = BLE.begin(cihazAdi);
  if (!sonuc) {
    Serial.printf("SleepAware BLE init failed: %s\n", sonuc.toString());
    return;
  }
  auto guvenlik = BLE.getSecurity();
  guvenlik.setIOCapability(BLEIOCapability::NoInputNoOutput);
  guvenlik.setAuthenticationMode(true, false, true);

  auto sunucu = BLE.createServer();
  auto servis = sunucu.createService(hizmet);
  constexpr auto olcumOzellikleri = BLEProperty::Read | BLEProperty::Notify;
  sicaklikOzelligi = servis.createCharacteristic(sicaklikUuid, olcumOzellikleri, BLEPermission::ReadOpen);
  nemOzelligi = servis.createCharacteristic(nemUuid, olcumOzellikleri, BLEPermission::ReadOpen);
  luxOzelligi = servis.createCharacteristic(luxUuid, olcumOzellikleri, BLEPermission::ReadOpen);
  ekranOzelligi = servis.createCharacteristic(ekranUuid, BLEProperty::Read | BLEProperty::Indicate, BLEPermission::ReadOpen);
  hedefOzelligi = servis.createCharacteristic(BLEUUID("DF14889E-34D0-4BB5-B43C-723837EFB369"), olcumOzellikleri, BLEPermission::ReadOpen);
  auto komut = servis.createCharacteristic(komutUuid, BLEProperty::Write, BLEPermission::WriteEncrypted);
  cihazOzelligi = servis.createCharacteristic(cihazUuid, BLEProperty::Read | BLEProperty::Indicate, BLEPermission::ReadOpen);
  auto sayfaKomutu = servis.createCharacteristic(sayfaKomutUuid, BLEProperty::Write, BLEPermission::WriteEncrypted);
  if (!sicaklikOzelligi || !nemOzelligi || !luxOzelligi || !ekranOzelligi || !komut ||
      !hedefOzelligi || !cihazOzelligi || !sayfaKomutu) {
    Serial.println("SleepAware BLE characteristics failed.");
    return;
  }
  sicaklikOzelligi.setValue("NA");
  nemOzelligi.setValue("NA");
  luxOzelligi.setValue("NA");
  const uint8_t ilkEkran[] = {0, 0, 0};
  ekranOzelligi.setValue(ilkEkran, sizeof(ilkEkran));
  const uint8_t ilkCihaz[12] = {};
  cihazOzelligi.setValue(ilkCihaz, sizeof(ilkCihaz));
  ekranKomutunuDinle(komut, BleEkranIslemi::GeceModu, 2);
  ekranKomutunuDinle(sayfaKomutu, BleEkranIslemi::Sayfa, 3);

  sonuc = sunucu.start();
  if (!sonuc) {
    Serial.printf("SleepAware BLE service failed: %s\n", sonuc.toString());
    return;
  }
  // Inform bonded clients that the firmware added attributes after the original service.
  ble_svc_gatt_changed(0x0001, 0xFFFF);
  auto reklam = BLE.getAdvertising();
  BLEAdvertisementData ilan, taramaYaniti;
  ilan.setFlags(BLEAdvFlag::GeneralDisc | BLEAdvFlag::BrEdrNotSupported);
  ilan.addServiceUUID(hizmet);
  taramaYaniti.setName(cihazAdi);
  reklam.setAdvertisementData(ilan);
  reklam.setScanResponseData(taramaYaniti);
  reklam.setScanResponse(true);
  sonuc = reklam.start();
  if (!sonuc) {
    Serial.printf("SleepAware BLE advertising failed: %s\n", sonuc.toString());
    return;
  }
  bleHazir = true;
  Serial.printf("SleepAware BLE advertising: %s\n", cihazAdi);
}

void bleOlcumYayinla(float sicaklik, float nem, float lux) {
  if (!bleHazir) return;
  olcumYayinla(sicaklikOzelligi, sicaklik);
  olcumYayinla(nemOzelligi, nem);
  olcumYayinla(luxOzelligi, lux);
}

BleEkranKomutu bleEkranKomutunuAl() {
  BleEkranKomutu komut{};
  if (bleHazir) xQueueReceive(ekranKomutuKuyrugu, &komut, 0);
  return komut;
}

void bleEkranDurumunuYayinla(bool geceModu, bool geceEkrani, uint8_t istek) {
  if (!bleHazir) return;
  static uint8_t sonMod = 0;
  static uint8_t sonEkran = 0;
  if (!istek && sonMod == geceModu && sonEkran == geceEkrani) return;
  sonMod = geceModu;
  sonEkran = geceEkrani;

  uint8_t durum[] = {sonMod, sonEkran, 0};
  ekranOzelligi.setValue(durum, sizeof(durum));
  durum[2] = istek;
  ekranOzelligi.indicate(durum, sizeof(durum));
}

void bleCihazDurumunuYayinla(uint8_t sayfa, uint8_t bayraklar, int8_t rssi,
                           const uint8_t (&ip)[4], uint8_t istek, uint32_t zaman) {
  if (!bleHazir) return;
  static uint8_t sonDurum[7] = {};
  static uint32_t sonZaman = 0;
  uint8_t durum[] = {sayfa, bayraklar, static_cast<uint8_t>(rssi), ip[0], ip[1], ip[2], ip[3], 0,
                     static_cast<uint8_t>(zaman), static_cast<uint8_t>(zaman >> 8),
                     static_cast<uint8_t>(zaman >> 16), static_cast<uint8_t>(zaman >> 24)};
  if (!istek && zaman / 60 == sonZaman / 60 &&
      memcmp(durum, sonDurum, sizeof(sonDurum)) == 0) return;
  sonZaman = zaman;
  memcpy(sonDurum, durum, sizeof(sonDurum));
  cihazOzelligi.setValue(durum, sizeof(durum));
  durum[7] = istek;
  cihazOzelligi.indicate(durum, sizeof(durum));
}

void bleIsikHedefiniYayinla(int hedef) {
  static int onceki = -999;
  if (!bleHazir || hedef == onceki) return;
  onceki = hedef;
  String metin(hedef);
  hedefOzelligi.setValue(reinterpret_cast<const uint8_t *>(metin.c_str()), metin.length());
  hedefOzelligi.notify();
}
