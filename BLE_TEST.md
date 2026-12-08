# SleepAware BLE test notu

ESP32-C3 için Arduino ESP32 4.0.0 çekirdeğinin yerleşik BLE kütüphanesi (NimBLE) kullanılır. Tarama adı `SleepAware-Samet`. Hizmet UUID’si ana ilanda, tam cihaz adı tarama yanıtındadır.

| Öğe | UUID | İşlem ve biçim |
| --- | --- | --- |
| SleepAware hizmeti | `DF14889E-34D0-4BB5-B43C-723837EFB361` | Birincil hizmet |
| Sıcaklık | `DF14889E-34D0-4BB5-B43C-723837EFB362` | Read / Notify, °C |
| Bağıl nem | `DF14889E-34D0-4BB5-B43C-723837EFB363` | Read / Notify, % |
| Işık | `DF14889E-34D0-4BB5-B43C-723837EFB364` | Read / Notify, lx |
| TFT durumu | `DF14889E-34D0-4BB5-B43C-723837EFB365` | Read / Indicate, 3 bayt |
| Gece modu komutu | `DF14889E-34D0-4BB5-B43C-723837EFB366` | Şifreli ve eşleştirilmiş bağlantıda Write With Response, 2 bayt |
| Cihaz durumu | `DF14889E-34D0-4BB5-B43C-723837EFB367` | Read / Indicate, 1.2’de 12 bayt |
| TFT sayfa komutu | `DF14889E-34D0-4BB5-B43C-723837EFB368` | Şifreli ve eşleştirilmiş bağlantıda Write With Response, 2 bayt |

Ölçümler UTF-8 düz metin olarak, noktalı ve iki ondalık basamakla gönderilir. Örnek `20.50`. `NA`, ilgili sensörden geçerli veri alınamadığını gösterir. Her üç özellik mevcut ölçüm döngüsünden yaklaşık 1,5 saniyede bir güncellenir.

Komutun birinci baytı modu seçer (`01` gece, `00` gündüz, 1.2’de `02` otomatik), ikinci baytı sıfırdan farklı istek numarasıdır. Ekran ayarı mevcut USB/Wi-Fi komutları gibi çalışma süresince geçerlidir. İlk yazma LE Secure Connections / Just Works eşleştirmesini başlatabilir. Telefon eşleştirme sorarsa onaylayın. Yazma hata verirse eşleştirme tamamlandıktan sonra tekrarlayın.

TFT durumunun ilk baytı etkin gece modunu, ikincisi TFT’nin gece görünümünde olup olmadığını gösterir. İlk iki baytta `01` açık, `00` kapalıdır. Önizleme sırasında gece modu açıkken gece görünümü geçici olarak kapalı olabilir. Üçüncü bayt, TFT çizildikten sonra gönderilen onayda komutun istek numarasıdır. Read yanıtında ve düğme, panel veya otomatik saat değişikliklerinin bildiriminde bu bayt `00` olur. Her seferinde bir komut gönderip ilgili Indicate onayını bekleyin. ATT yazma yanıtı tek başına TFT onayı değildir.

## TFT sayfası ve cihaz durumu

Sayfa komutunun ilk baytı `00` Saat, `01` Ölçümler, `02` Hava Durumu veya `03` Cihaz sayfasını seçer. İkinci bayt sıfırdan farklı istek numarasıdır. Gece modunda seçilen sayfa mevcut TFT işleviyle 10 saniye önizlenir.

Cihaz durumu sırasıyla sayfa numarası, durum bitleri, işaretli 8 bit Wi-Fi RSSI (dBm), dört IPv4 baytı, istek numarası ve 1.2’de eklenen dört bayt little-endian Unix saatidir. Saat geçersizse bu son dört bayt sıfırdır. Durum bitleri en düşük bitten itibaren kayıtlı ağa bağlantı, eşitlenmiş saat, güncel canlı hava, doğrudan cihaz ağı, SHT31, BH1750, geçmiş belleği ve 1.2’de otomatik ekran modunu gösterir. Ağ bağlantısı yokken RSSI ve IPv4 sıfırdır. İstek numarası yalnızca TFT sayfa çiziminden sonraki onayda geri yansıtılır. Read ve bağımsız durum değişiklikleri sıfır kullanır.

## iPhone’da nRF Connect

1. Kart Mac’te USB ile açıkken iPhone’u kendi Wi-Fi ağında tutun. nRF Connect’te taramayı başlatın, `SleepAware-Samet` cihazına bağlanın ve UUID’si `…B361` ile biten hizmeti açın.
2. `…B362`, `…B363` ve `…B364` özelliklerini kendi satırlarındaki ↓ ile okuyun ve ⤓ ile bildirimleri açın. Metin görünümünde en az iki güncelleme gözleyin.
3. `…B365` için ↑↓ ile Indicate aboneliğini açın. `…B366` satırındaki ↑ ile **Write Value** penceresini açın. **Byte Array** seçiliyken `0101` yazıp **Write** düğmesine dokunun. `01 01 01` ve TFT’nin gece görünümünü doğrulayın. Aynı pencereden `0002` yazınca `00 00 02` ve gündüz sayfasını doğrulayın.
4. Kartı USB adaptörüne alın. iPhone aynı Wi-Fi ağında kalsın ve testleri tekrarlayın. BLE bağlantısı açıkken Safari’de cihazın TFT’deki yerel IPv4 adresiyle Wi-Fi panelini açın. Üç değer, saat ve canlı hava tahmini görünsün. BLE komutunun hem TFT’de hem Wi-Fi panelinde karşılığını görün. Test bitince iPhone uygulamasını denemek için nRF Connect bağlantısını kapatın.

## Mac’te derleme ve Wi-Fi sürümüne dönüş

Arduino IDE Library Manager’dan **ESP_SSLClient 3.1.4** sürümünü yükleyin. Arduino IDE’de **ESP32C3 Dev Module**, **USB CDC On Boot → Enabled** ve **Partition Scheme → No OTA (2MB APP/2MB SPIFFS)** seçin. Depodaki `partitions.csv` uygulama bölümünü `0x10000` adresinde 2 MiB olarak tanımlar. **Erase All Flash Before Sketch Upload → Disabled** kalmalı.

Bu BLE çalışmasında tablo değişmediği için yalnız uygulama bölümünü yazmak yeterli. Aynı düzeni kullanan kartı saklanan Wi-Fi derlemesine döndürmek için önce Mac USB hizmetini durdurun ve aygıt yolunu kartınızın portuna göre seçin.

```sh
launchctl bootout "gui/$(id -u)/local.sleepaware.usb"
esptool="$HOME/Library/Arduino15/packages/esp32/tools/esptool_py/5.3.1/esptool"
recovery="$HOME/Desktop/SleepAware/Firmware_Recovery/stable-before-bluetooth"
"$esptool" --chip esp32c3 --port /dev/cu.usbmodem3101 --after watchdog-reset write-flash \
  0x10000 "$recovery/08_USB_Mac_Demosu.ino.bin"
launchctl bootstrap "gui/$(id -u)" "$HOME/Library/LaunchAgents/local.sleepaware.usb.plist"
```

Kaynak koddan dönmek için `stable-before-bluetooth` (`8c2ab60`) etiketini ayrı bir kontrol kopyasında açın veya aynı commit’teki mevcut `main` kopyasını kullanın. Yukarıdaki seçeneklerle derleyip komuttaki uygulama .bin yolunu üretilen dosyayla değiştirin. Uygulama bölümüne yapılan bu yazma NVS ve geçmiş bölümlerini korur. Kart yeniden başlayınca USB panelinde ve cihazın yerel Wi-Fi panelinde ölçümleri kontrol edin.

## Doğrulama kaydı

- ESP32-C3 derlemesi 1.826.025 / 2.097.152 bayt. Karttan okunan bölüm tablosu saklanan Wi-Fi sürümüyle eşleşti. Yalnızca uygulama bölümü yazıldı ve yazma özeti doğrulandı.
- Kart Mac’e USB ile bağlıyken iPhone’da nRF Connect ile tarama ve bağlantı geçti. BLE okumaları 20,70 °C, %60,08 ve 17,50 lx. Gece ve gündüz komutlarının TFT’ye yansıdığı, USB panelinin bildirdiği gerçek ekran durumundan doğrulandı.
- USB paneli ve yerel IPv4 paneli çalıştı. Yerel panelin CSV dosyasında yükleme öncesi kayıtlar görüldü. ESP32 kayıtlı Wi-Fi ağına bağlandıktan sonra saati eşitledi ve kendi Wi-Fi ağının etkin olduğunu bildirdi. Canlı hava isteği başarısız oldu, panel önbellekteki veriyi gösterdi.
- Kart adaptördeyken iPhone’dan nRF Connect ile `0101` ve `0002` gönderildi. TFT sırasıyla gece ve gündüz görünümüne geçti. Mac, aynı adaptör oturumunda yerel paneli ve üç ölçümü HTTP üzerinden okudu. ESP32 yeniden Wi-Fi’a bağlanıp saati eşitledi. Hava verisi önbellekten geldi.
- iPhone’daki canlı ölçüm bildirimleri, iPhone Safari’de BLE ile eşzamanlı panel erişimi ve SwiftUI uygulamasının fiziksel telefon testi için doğrulama bekleniyor. Uygulama kurulumu [iOS/README.md](iOS/README.md) içinde.

### SleepAware 1.1

- Güncellenen ESP32 derlemesi 1.827.465 / 2.097.152 bayt. Bölüm tablosu tekrar karşılaştırıldı. Uygulama bölümü yazıldı ve flash özeti doğrulandı.
- İmzalı SleepAware 1.1 (derleme 2) iPhone’a kuruldu ve açıldı. TFT sayfa testi sırasında USB panelinde Ölçümler ve Hava Durumu sırasıyla görüldü.
- Yeni yazılımla ESP32 ağdan saati eşitledi. USB ve yerel Wi-Fi panelleri HTTP 200 döndürdü. Cihazın kendi Wi-Fi ağı yeniden açıldı.

### SleepAware 1.2

- ESP32 yazılımı 1.827.565 / 2.097.152 bayt. Yalnızca uygulama bölümü güncellendi ve yazma özeti doğrulandı.
- SleepAware 1.2 (derleme 3) fiziksel iPhone’a kuruldu ve açıldı. USB paneli test sırasında Gece, Gündüz ve Otomatik modlarını, ayrıca Saat, Hava Durumu ve Cihaz sayfalarını bildirdi.
- Yerel panel HTTP 200 döndürdü. ESP32 kayıtlı ağa bağlandı, saatini eşitledi ve kendi Wi-Fi ağını açtı.
- Fiziksel iPhone’da SleepAware 1.2 ekranı, TFT kontrolleri ve uygulama içindeki tam web paneli kullanıcı tarafından doğrulandı.

### Canlı hava düzeltmesi

- ESP32 Open-Meteo isteğini ESP_SSLClient 3.1.4 ile HTTPS üzerinden yapar. İstemci ISRG Root YR, sunucu adı ve eşitlenmiş saatle doğrulama yapar. 4 KiB TLS parçaları Wi-Fi erişim noktası açıkken bellek kullanımını azaltır.
- Son ESP32 derlemesi 1.754.243 / 2.097.152 bayt. Yazma özeti doğrulandı. USB ve yerel Wi-Fi ilk açılışta 12 saatlik canlı tahmini `failed: false` ve `cached: false` ile döndürdü. Cihazın kendi Wi-Fi ağı açıkken iki ek yenileme de geçti. CSV’de BLE öncesi geçmiş kayıtları görüldü.
- Adaptörde son testte Wi-Fi 4,6 saniyede bağlandı, saat 5,3 saniyede ve ilk canlı tahmin 6,6 saniyede hazırdı. iPhone’dan Gece ve Otomatik geçişleri yerel panelin bildirdiği TFT durumunda gözlendi. iPhone’daki web paneli İstanbul için 21.30 ölçüm saatli 3,1 °C tahminini gösterdi. Adaptörde ek yenileme de 12 saatlik canlı tahmin döndürdü.
- Kaynak geri dönüş noktası `stable-ble-1.2`. Bu sürümün ESP32 uygulama imajının SHA-256 özeti `1ecb6587320b23ee748b8d59970c9a43724961511019efc0a2cb60564c375c52`.

1.3 sürümünde …B369 (Read/Notify) kartın geçerli ışık hedefini UTF-8 ondalık sayı olarak iletir. Pozitif değer alt sınır, negatif değer üst sınırdır. Saat hazır değilken değer 0 olur.

Yapı 6: B369 değeri 250 (gündüz) veya -10 (akşam) ise büyüklük göz hizasında melanopik referanstır. -5 uyku döneminde komodin sensörünün <5 lx karşılaştırmasını, 0 saat beklemeyi belirtir.
