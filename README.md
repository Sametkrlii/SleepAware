# SleepAware

SleepAware, yatak odasının sıcaklığını, nemini ve ışığını ölçen bir ESP32‑C3 prototipidir. Cihaz ölçümleri kendi ekranında gösterir ve dakikalık geçmişi saklar. Yerel web paneli ve SwiftUI iPhone uygulaması üzerinden son yedi geceyi karşılaştırabilir, TFT sayfasını ve gece modunu değiştirebilirsin.

**Güncel sürüm** bu deponun varsayılan dalı olan `main` üzerinde geliştiriliyor. `legacy/wifi` dalı ve `stable-before-bluetooth` etiketi, Bluetooth eklenmeden önceki Wi‑Fi sürümünü gösterir.

![SleepAware web panelinde cihazdan alınan sıcaklık, nem ve ışık ölçümleri](design/screens/web-desktop.png)

## Hızlı başlangıç

| Elindeki kurulum | İlk adım |
|---|---|
| Yazılım yüklü SleepAware | Aynı Wi‑Fi ağında cihazın TFT ekranında gösterdiği yerel IP adresini tarayıcıda aç. |
| ESP32‑C3 ve Mac | Kartı USB ile bağla. Arduino IDE’de bu klasördeki sketch’i, aşağıdaki kart ayarları ve bölüm tablosuyla derle. Seri monitörü kapatıp depo kökünde `python3 sleepaware_usb.py` çalıştır. Paneli `http://localhost:8080/` adresinde aç. |
| iPhone ve Mac | Xcode’da `iOS/SleepAware.xcodeproj` dosyasını aç. İmzalama takımını ve iPhone’u seçip **Run** düğmesine bas. Canlı ölçümler ve ekran kontrolü BLE üzerinden, geçmiş eşitlemesi yerel Wi‑Fi üzerinden çalışır. |

Firmware, Arduino-ESP32 4.0.0 ile **ESP32C3 Dev Module** hedefi için derlendi. Arduino Library Manager üzerinden **Adafruit SHT31 Library**, **Adafruit GFX Library**, **Adafruit ST7735 and ST7789 Library**, bunların bağımlılıkları ve **ESP_SSLClient 3.1.4** kurulmalı. Arduino IDE sketch’i aynı adlı klasörde bekler. Klonlarken `git clone https://github.com/Sametkrlii/SleepAware.git` komutunu kullanıp `SleepAware/SleepAware.ino` dosyasını açabilirsin.

## Telefonda SleepAware

| Mobil tarayıcı | iPhone uygulaması |
| --- | --- |
| <img src="design/screens/web-mobile.png" alt="Mobil tarayıcıda Türkçe oda paneli" width="280"> | <img src="design/screens/iphone-dark.png" alt="iPhone uygulamasında koyu görünüm ve üç ölçüm kartı" width="280"> |
| ESP32’den USB köprüsüyle alınan canlı veriler, telefon genişliğinde tarayıcı görünümü. | SwiftUI uygulamasının iPhone simülatöründe örnek verilerle açılan cihaz ekranı. |

iPhone uygulaması canlı ölçümleri Bluetooth üzerinden alır. Ekran sayfasını veya gece modunu değiştirdiğinde seçimi karttan gelen onayla gösterir. Ölçüm geçmişi, gece raporu ve yedi gecenin karşılaştırması uygulamanın kendi ekranlarında açılır. Geçmişi eşitlemek için telefonun cihaza yerel ağdan erişebilmesi gerekir. [iPhone kurulumu ve açık görünüm](iOS/README.md) · [BLE protokolü ve donanım testleri](BLE_TEST.md)

## Gece raporu ve ölçüm geçmişi

SHT31 sıcaklık ve bağıl nemi, BH1750 ise ortam ışığını ölçer. Son 1, 3 veya 12 saatin grafiğinde basılı tutup sürükleyerek bir kaydın saatini ve değerini görebilirsin. Web panelinde ok tuşları da aynı işi yapar.

![Örnek verilerle oluşturulmuş sekiz saatlik gece raporu](design/screens/night-report-example.png)

Gece raporu, seçilen uyku aralığında her sensörün ortalamasını ve hedefte geçen dakikaları gösterir. Saat geçerliyken cihaz dakikada en fazla bir satır kaydeder. Dokuz UTC takvim gününe ait dosyalar, gece yarısını aşan son yedi tamamlanmış uyku aralığını karşılaştırmak için kullanılır. Her sensörün yüzdesi kendi geçerli ölçüm sayısına göre hesaplanır. Kart kapalıysa ilgili zaman aralığı boş kalır. Örnek geceler ayrı bir sayfada gösterilir.

Sıcaklık için uyku döneminde 15,6–19,4 °C, bağıl nem için %30–50 referansı kullanılır. Gece ışığı karşılaştırmasında komodindeki sensörün ölçtüğü değer 5 lx sınırıyla karşılaştırılır. Göz hizasındaki melanopik ışık maruziyeti farklı bir ölçümdür. Referansların kaynakları ve hesaplama yöntemi panelde **Geceleri karşılaştır** bölümündedir.

## Bağlantı yolları

- **Yerel Wi‑Fi.** ESP32 adaptörle çalışırken aynı ağdaki telefondan veya bilgisayardan `http://sleepaware-samet.local/` adresini aç. Ad çözümlenmezse TFT’nin **Cihaz** sayfasındaki yerel IP adresini kullan. Wi‑Fi ağı değişirse adresi yeniden kontrol et. Yalıtılmış misafir ağları cihazların birbirine erişmesini engelleyebilir.
- **Cihazın kendi ağı.** ESP32 önce son başarılı profilden başlayarak kayıtlı ağları dener. Kayıtlı profil yoksa doğrudan erişimi hemen açar. Diğer durumlarda ilk canlı tahminden, ilk bağlantı turunun başarısız olmasından veya 35 saniyelik beklemeden sonra kendi ağını açar. TFT’deki ağ adı ve 12 karakterlik cihaz parolasıyla bağlanıp `http://192.168.4.1/` adresini aç. Parola cihazda üretilir ve yeniden başlatmalar arasında saklanır. Açılışta ikinci düğmeyi basılı tutarak doğrudan bu modu seçebilirsin.
- **Mac üzerinden USB.** Depo kökünden `python3 sleepaware_usb.py` çalıştırıp `http://localhost:8080/` adresini aç. Hizmet panel isteklerini seri komutlara dönüştürür. HTML dosyasını doğrudan açmak da bu adrese yönlendirir.
- **Bluetooth.** Telefon kendi Wi‑Fi ağında kalırken BLE ile ölçümleri okuyabilir ve TFT’yi kontrol edebilir. İlk ekran komutunda iOS eşleştirme onayı isteyebilir.

Panel altı Wi‑Fi profili saklayabilir. **Bağlan ve kaydet** seçimi bağlantı başarıyla kurulunca profili kaydeder. **Yalnızca kaydet** profili daha sonra kullanmak üzere saklar. Etkin ağı unutmak bağlantıyı keser. Doğrudan ağa bir istemci bağlıyken ilk deneme turundan sonra arka planda yeniden bağlanma bekletilir. Ağ değiştirirken USB paneline erişim sürer.

## Saat, hava ve dışa aktarma

ESP32 saati kendi internet bağlantısıyla eşitler ve İstanbul saat dilimini kullanır. Saat geçerli olunca Open-Meteo’dan HTTPS üzerinden yaklaşık on dakikada bir tahmin ister. TFT’de önümüzdeki üç saat, panelde on iki saat gösterilir. Otuz dakikayı geçen tahmin eski olarak işaretlenir. Yeniden açılışta saklanmış bir tahmin varsa canlı veri gelene kadar önbellek bilgisi görünür. **Wi‑Fi ayarları → Detaylar**, açılıştan Wi‑Fi, saat ve ilk canlı tahmin hazır olana kadar geçen süreleri gösterir.

**CSV indir** ile kayıtları cihazdan alabilirsin. İlk sütun UTC tabanlı Unix zaman damgasıdır. Mac paneli dosyaları USB üzerinden okur. Kart Wi-Fi ağına bağlı olmasa da kayıtları indirebilirsin. Aktarım kesilirse eksik bir CSV sunulmaz. Saat eşitlendikten sonra kısa Wi‑Fi kesintilerinde ve gece görüntüsünde kayıt devam eder. Derin uykuda kayıt durur.

## Cihaz sahipliği ve yerel deneme

Yerel panel ve BLE denetimleri eskisi gibi çalışır. Gelecekteki uzaktan erişim için ayrı bir sahiplik kanalı vardır. Bu sürümde hesap, Mac’in Anahtar Zinciri’ndeki anahtarla tanınır. Hesap adını bilmek tek başına yetmez. Bir Mac kullanıcısının Anahtar Zinciri’ni paylaşan kişiler birbirinden yalıtılmış sayılmaz. İnternet servisi veya dışarıdan erişim yoktur. Yerel paneli internete açma.

1. Kartı USB ile bağla. Güncel Python köprüsünü başlat. Mac’te hizmet kuruluysa hizmetin çalıştırdığı kopyayı da güncelle.
2. Depo kökünde `swift tools/Account.swift ev claim` çalıştır. `ev` yerel hesap adıdır. Komut bir kart anahtarı türetir. İlk aktarım için güvendiğin Mac’i ve USB bağlantısını kullan.
3. Mac ve TFT’deki 10 karakteri karşılaştır. Eşleşiyorsa 60 saniye içinde 1. düğmeye kısa bas. 2. düğme iptal eder. Süre dolarsa cihaz sahipsiz kalır.
4. `swift tools/Account.swift ev read` ile sonucu doğrula. Aynı komutta `read` yerine `day`, `night`, `auto`, `clock`, `sensors`, `weather` veya `device` kullanabilirsin. Her istek kart kimliği, tek kullanımlık doğrulama değeri ve eylemle imzalanır. Kart doğrulama değerini 10 saniye sonra reddeder.

### Hesap kurtarma ve devir

Kart başına bir sahip vardır. Anahtar Zinciri’ni kaybetmeden önce hesabını yedekle. Depo kökünden çalıştırılan örnekler aşağıdadır. Hesap adları yerel etiketlerdir.

| İşlem | Komut |
| --- | --- |
| Şifreli yedek oluştur | `swift tools/Account.swift ev backup ~/ev.sak` |
| Yedeği boş bir hesap adına geri yükle | `swift tools/Account.swift yeni restore ~/ev.sak` |
| Geri yüklemeyi kartla doğrula | `swift tools/Account.swift yeni read` |
| Aynı Mac’te farklı bir hesaba devret | `swift tools/Account.swift ev transfer hedef` |
| Sahipliği kaldır | `swift tools/Account.swift ev release` |

Yedek hesabın tüm cihazlarına erişim sağlayan anahtarı içerir. Terminal’de en az 16 karakterlik güçlü, benzersiz bir parola kullan. Yedek AES-GCM ile şifrelenir, anahtar rastgele tuz ve 600.000 tur PBKDF2-HMAC-SHA256 ile türetilir. Dosyanın açılabildiği yazımdan sonra doğrulanır. Parolayı ayrı tut ve yedek dosyasını güvenli bir harici ortama kopyala. Yedekler mevcut dosyayı, geri yükleme mevcut hesabı değiştirmez. Anahtar, yedek veya parola kaybı için bulut kurtarma hizmeti yoktur.

Devir ve kaldırma mevcut sahibin imzasını ve TFT’de doğru işlemle kodu görüp 60 saniye içinde 1. düğmeye kısa basmanı gerektirir. 2. düğme iptal eder. Devirde yeni hesap kart anahtarını tek yazımda değiştirir. Hedef hesapla `read` komutunu çalıştırarak doğrula. Başka bir Mac’e kendi hesabını taşımak için yedeği geri yükle. Başka bir kişiye devredeceksen kendi yedeğini paylaşma.

**Gizlilik** Sahiplik değişimi Wi-Fi profillerini, BLE eşleşmelerini, ölçüm geçmişini veya Mac’teki anahtarları silmez. Fiziksel kartı başkasına vermeden önce bu bilgileri ayrıca temizle. Cihazdaki kayıtlar NVS ve LittleFS üzerinde bulunur. Yerel arayüzler güvenilen bir ortam gerektirir.

## Otomatik doğrulama

Mac’te Xcode komut satırı araçları, Python 3, Node.js ve Chromium kurulu Playwright ile depo kökünden çalıştır.

```sh
python3 -B -m unittest discover -s tests
node tests/night.cjs
```

İlk komut USB indirmesini ve sahiplik kodunu sınar. Mac testi ESP32 belleği ve zamanını taklit eder, imza kontrolünde CommonCrypto kullanır. İkinci komut aynı örnek geceleri web paneli ve uygulamanın Swift hesapları ile karşılaştırır. Ayrıca geçici bir önbellekte kesinti, tekrar eşitleme ve cihaz değişimini kontrol eder. Testler karta kayıt göndermez.

### Gerçek kart ve iPhone testleri

Geliştirme imzalı iPhone uygulaması, daha önce eşitlenmiş kart ve Xcode gerekir. iPhone kilidi açık olmalı. `xcrun devicectl list devices` ile telefonu, `ls /dev/cu.usbmodem*` ile kartı belirle.

- **Kesinti testi** için USB köprüsünü ve seri monitörü geçici olarak kapat. `python3 -B tests/hardware.py IPHONE_KIMLIGI SERI_PORT` çalıştır. Komut uygulamayı test bayrağıyla açar. BLE bağlantısını kesip geri kurar, kartın Wi-Fi istasyonunu kısa süreli ayırır ve USB aktarımını sınar. Kullanılan köprüyü testten sonra yeniden başlat.
- **Gece karşılaştırması** için köprü çalışırken ve telefon kartla aynı ağdayken `node tests/real-night.cjs IPHONE_KIMLIGI` çalıştır. Son yedi tamamlanmış geceyi gerçek iPhone raporu, ESP32 web paneli ve USB CSV üzerinden karşılaştırır. Son gecenin tam olmasını da şart koşmak için `--require-full` ekle. Fiziksel test komutları uygulamayı yeniden başlatır. İşlem sırasında kişisel verileri paylaşma.

## TFT ve fiziksel düğmeler

| Düğme | Kısa basış | Diğer hareketler |
| --- | --- | --- |
| 1 · GPIO0 | Sonraki sayfa | 1 saniye basılı tutunca ekran kararır. Bırakınca kart derin uykuya geçer. Yeniden basınca uyanır. |
| 2 · GPIO20 | Önceki sayfa | 400 ms içinde çift basış TFT dilini değiştirir. 2 saniye basılı tutmak gece modunu açar veya kapatır. |

Düğmeler ilgili GPIO ile GND arasına bağlanır ve dahili yukarı çekme dirençlerini kullanır. TFT’de **Saat**, **Ölçümler**, **Hava** ve **Cihaz** sayfaları bulunur. Yeniden başlatmada ekran otomatik modda açılır. Varsayılan uyku aralığı 23.00–07.00’dir. Gece görünümünde sayfa seçimi on saniyelik önizleme açar. Arka ışığın fiziksel denetimi BLK bağlantısına bağlıdır. Derin uykuda ölçüm, Wi‑Fi ve USB iletişimi durur. Düğme sayaçları açılışta sıfırlanır ve USB’de `/api/buttons` yolundan okunabilir.

Panelin **TR / EN** seçimi tarayıcıda, TFT dil tercihi kartta saklanır. USB ve Wi‑Fi adresleri ayrı tarayıcı tercihleri kullanır. Seri tanılama mesajları İngilizcedir.

## Derleme ve bakım

Arduino IDE’de **ESP32C3 Dev Module**, **USB CDC On Boot → Enabled** ve **Partition Scheme → No OTA (2MB APP/2MB SPIFFS)** ayarlarını seç. **Erase All Flash Before Sketch Upload → Disabled** olmalı. Depodaki `partitions.csv` ölçüm geçmişi ve cihaz ayarları için ayrı bölümler tanımlar.

Web panelinin kaynağı `dashboard.html`, yerel kapak görseli `design/cover-web.jpg` dosyasıdır. İkisinden biri değişince derlemeden önce `python3 embed_dashboard.py` çalıştır. Bu komut ESP32’nin sunduğu sıkıştırılmış paneli `cihaz_paneli.h` içinde üretir.

Mac hizmetini önceden otomatik başlatılacak şekilde kurduysan çalışan kopya `~/Library/Application Support/SleepAware/` altında bulunur. Bu dizinde Python dosyası, HTML ve `design/cover-web.jpg` birlikte bulunmalıdır. Kartı programlamadan veya seri monitörü açmadan önce portu serbest bırak:

```sh
launchctl bootout "gui/$(id -u)/local.sleepaware.usb"
```

Arduino IDE portu bıraktığında hizmeti yeniden başlat:

```sh
launchctl bootstrap "gui/$(id -u)" "$HOME/Library/LaunchAgents/local.sleepaware.usb.plist"
```

Geri dönüş etiketi, uygulama bölümünü yükleme komutu ve geçmiş sürümlerin fiziksel test sonuçları [BLE test notunda](BLE_TEST.md) yer alır.

## Lisans

SleepAware'in özgün kaynak kodu [PolyForm Noncommercial 1.0.0](LICENSE) koşullarıyla paylaşılır. Ticari kullanım için ayrıca izin gerekir. Üçüncü taraf bileşenler kendi lisanslarına tabidir.
