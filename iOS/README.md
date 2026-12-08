# SleepAware iPhone uygulaması

SwiftUI ve Core Bluetooth kullanan proje iOS 17 ve üzerini hedefler. Sürüm 1.2, web paneli düzenini, TFT sayfa düğmelerini ve Otomatik/Gündüz/Gece seçimlerini kullanır. ESP32 saati ve Otomatik seçimi için 1.2 firmware gerekir. Cihaz durumu altındaki **Tam web panelini aç** düğmesi, aynı Wi-Fi ağındayken ESP32’nin mevcut panelini uygulama içinde gösterir. İlk açılışta iOS yerel ağ izni isteyebilir. Hizmet kimlikleri, ölçüm biçimi ve Gece Modu komutu [BLE test notundaki](../BLE_TEST.md) sözleşmeyi kullanır.

## Mac’te derleme

```sh
xcodebuild -project iOS/SleepAware.xcodeproj -scheme SleepAware \
  -destination 'generic/platform=iOS' CODE_SIGNING_ALLOWED=NO build
```

Bu komutu depo kökünden çalıştır. iPhone’a yükleme için aşağıdaki Xcode imzalama adımlarını tamamla.

## iPhone’da çalıştırma

1. `iOS/SleepAware.xcodeproj` dosyasını Xcode’da aç. **Xcode → Settings → Apple Accounts** altında Apple hesabını ekle.
2. **SleepAware → Signing & Capabilities** ekranında **Automatically manage signing** açıkken kendi **Team** veya **Personal Team** seçeneğini seç. Xcode paket kimliği çakışması bildirirse `com.sametkarli.SleepAware` değerini sana ait benzersiz bir kimlikle değiştir.
3. iPhone’un kilidini açıp USB ile Mac’e bağla. Telefon güven sorarsa **Bu Bilgisayara Güven** seçeneğini onayla. Gerekirse iPhone’da **Ayarlar → Gizlilik ve Güvenlik → Geliştirici Modu** seçeneğini aç, telefonu yeniden başlat ve açılışta onayla.
4. Xcode’un çalıştırma hedefi olarak iPhone’u seçip **Run** düğmesine bas. iOS ilk açılışta geliştiriciye güvenilmediğini bildirirse **Ayarlar → Genel → VPN ve Aygıt Yönetimi** altında kendi geliştirici profilini açıp **Güven** seçeneğini onayla. Uygulamaya Bluetooth iznini ver. nRF Connect bağlıysa **Disconnect** ile kartı serbest bırak.
5. **SleepAware-Samet’i bul ve bağlan** düğmesine dokun. Üç canlı değeri ve Otomatik, Gündüz ve Gece düğmelerini kontrol et. İlk komutta iOS eşleştirme isterse onayla. Seçim karttan gelen TFT durumuna göre güncellenir. TFT sayfası düğmelerinden Saat, Ölçümler, Hava Durumu ve Cihaz sayfalarını dene. Cihaz durumu bölümünde Wi-Fi, saat, hava ve sensör durumlarını kontrol et. Bağlantıyı kesip değerlerin temizlendiğini ve tekrar bağlanınca yeni değerlerin geldiğini kontrol et.

- [Xcode ile fiziksel aygıtta çalıştırma](https://developer.apple.com/documentation/xcode/running-your-app-on-simulated-or-physical-devices)
- [iPhone’da Geliştirici Modu](https://developer.apple.com/documentation/xcode/enabling-developer-mode-on-a-device)

Sürüm 1.3, ilk başarılı bağlantıdan sonra cihaz kimliğini saklar ve yeniden arar. Elle bağlantıyı kesmek o oturumda otomatik aramayı durdurur. Son kayıt zaman damgasıyla gösterilir. Gece özeti, uyku programı ve ölçüme dokununca açılan grafikler cihazın yerel web panelini kullanır.
