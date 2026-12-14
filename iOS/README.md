# SleepAware iPhone uygulaması

SwiftUI ve Core Bluetooth ile geliştirilen uygulama iOS 17 ve üzerini destekler. Oda ölçümleri, gece modu ve TFT sayfa seçimi BLE üzerinden çalışır. Ölçüm geçmişi, gece raporu, yedi gece karşılaştırması, hava durumu, uyku programı, ağ ayarları ve sensör ayrıntıları uygulamanın içinde açılır. Yeni kayıtları eşitlemek ve ağ ayarlarını değiştirmek için kartın yerel adresine erişim gerekir. Ana ekranda son geçmiş eşitlemesinin zamanı canlı Bluetooth verisinden ayrı görünür. Wi-Fi bağlantısı kesildiğinde son başarılı eşitleme korunur. Daha önce eşitlediysen Bluetooth kapalıyken de kayıtlı geçmişi ve gece raporunu açabilirsin. Wi-Fi geri geldiğinde açık geçmiş veya son gece ekranı tekrar eşitlenir. Gerekirse “Tekrar dene” düğmesini kullan.

TFT sayfası ve modu karttan okunur. Ekran komutunun istek numarası ve uygulanan değer eşleşmelidir. Kart 25 saniye içinde onay vermezse uygulama uyarı gösterip durumu yeniden okur.

<img src="../design/screens/iphone-light.png" alt="SleepAware iPhone uygulamasının açık görünümünde örnek oda ölçümleri" width="300">

*Güncel uygulamanın iPhone simülatöründe örnek verilerle alınan ekran görüntüsü.*

## Uzun süreli kullanım için dağıtım

Ücretsiz Personal Team profili oluşturulduktan yedi gün sonra sona erer. Aynı hesap ve uygulama kimliğiyle yeniden derleyip kurmak geçici çözümdür. [Apple üyelik karşılaştırması](https://developer.apple.com/support/compare-memberships/)

Günlük kullanım için önerilen yol Apple Developer Program üyeliğiyle App Store üzerinden dağıtımdır. Üyelik tek başına Xcode’dan kurulan geliştirme sürümünü mağaza sürümüne dönüştürmez. İmzalama ve dağıtım yetkileri yapılandırılmalı, gizlilik beyanı ve donanım gereksinimleri hazırlanmalı, uygulama App Store Connect üzerinden incelemeye gönderilmelidir. Hedef kitle sınırlıysa Apple’dan listelenmeyen dağıtım talep edilebilir. Bağlantıyı bilen herkes bu sürümü indirebileceğinden hesap yetkilendirmesi yine gerekir. [Apple Developer Program](https://developer.apple.com/programs/whats-included/) · [Listelenmeyen uygulamalar](https://developer.apple.com/support/unlisted-app-distribution/)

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

İlk başarılı bağlantıdan sonra uygulama cihaz kimliğini saklar ve yeniden arar. Elle bağlantıyı kesmek o oturumdaki otomatik aramayı durdurur. Son kaydın zamanı ekranda gösterilir.
