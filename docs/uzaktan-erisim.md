# SleepAware uzaktan erişim kararı için taslak

15 Aralık 2026 · Aşama 6 için öneri. Henüz hizmet kurulmadı veya veri gönderilmedi.

## İlk sürümde telefonda ne görünecek?

Yakındayken BLE öncelikli kalır. Ev dışındayken iPhone son oda ölçümünü, ölçüm saatini ve verinin kaynağını gösterir. İlk denemede kart her 60 saniyede bir mevcut sensör döngüsünün sonucunu HTTPS ile gönderir. İki gönderim aralığı geçince uygulama “Son kayıt” ve geçen süreyi gösterir. Telefonun internete ulaşamaması ile karttan güncel kayıt gelmemesi ayrı belirtilir. Eksik sensör alanı boş kalır.

Yerel Wi-Fi geçmişi ve buluttan gelen son ölçüm ayrı tutulur. İlk sürümde sunucu cihaz başına tek satırı günceller. Tüm gece geçmişi, uyku saati, ağ adı, parola, yerel IP, konum ve BLE kimliği gönderilmez. İstek gövdeleri ve erişim anahtarları günlüklere yazılmaz. Sağlayıcının erişim günlükleri ve saklama bölgesi kurulumdan önce incelenir.

## Sunucu seçimi

Tek cihaz 30 günde 43.200 gönderim yapar. Uygulama günde 30 dakika açıkken dakikada bir okursa 900 ek istek oluşur. Tekrar denemeler, oturum açma ve servis içi işlemler bu hesaba dahil değildir.

| Seçenek | Başlangıç sınırları | Uygulama maliyeti |
| --- | --- | --- |
| Supabase Auth, Edge Functions ve Postgres | Ücretsiz planda ayda 500.000 fonksiyon çağrısı, 500 MB veritabanı. Bir haftalık hareketsizlikten sonra proje duraklatılabilir. | Hazır kullanıcı yönetimi ve satır bazlı erişim kuralları. Küçük pilot için önerim. |
| Cloudflare Workers ve D1 | Ücretsiz planda günlük 100.000 Worker isteği, 100.000 satır yazımı ve 5 milyon satır okuması | Kullanıcı oturumlarını ayrıca entegre etmek gerekir. D1 yazım hesabına indeksler de girebilir. |

Bu hacim her iki seçeneğin belirtilen ücretsiz kotalarına sığıyor. E-posta gönderimi, alan adı, yedekleme ve ücretli planlar ayrı değerlendirilir. [Supabase fiyatları](https://supabase.com/pricing), [fonksiyon kotaları](https://supabase.com/docs/guides/platform/manage-your-usage/edge-function-invocations), [Workers fiyatları](https://developers.cloudflare.com/workers/platform/pricing/), [D1 fiyatları](https://developers.cloudflare.com/d1/platform/pricing/).

## Mevcut sahipliği telefona bağlama

1. Kullanıcı iPhone’da [e-postayla tek kullanımlık kod](https://supabase.com/docs/guides/auth/auth-email-passwordless) ile oturum açar. Yerel Mac hesap adı bulut kullanıcı kimliği olarak kabul edilmez.
2. Sunucu kullanıcıya, karta ve kısa bir süreye bağlı tek kullanımlık eşleştirme isteği üretir. Mac’teki mevcut sahip isteği yetkilendirir. Kart TFT’deki kod ve fiziksel onaydan sonra ayrı bir cihaz anahtarı oluşturur. Özel anahtar kartta kalır. İlk kayıt sırasında güvenilen Mac, cihazın açık anahtarını doğrulanmış oturuma bağlar. Mevcut yerel anahtar sunucuya gönderilmez.
3. Sunucu, cihaz kimliği başına tek sahip uygular. Telefona yalnız kendi cihazının satırlarını okumak için [satır düzeyi erişim](https://supabase.com/docs/guides/database/postgres/row-level-security) verilir. Cihaz kaydı ve ölçüm yazımı yalnızca doğrulanmış sunucu işlemlerinden geçer. Başka hesapla okuma, yazma ve yeniden sahiplenme testleri zorunludur.
4. Kaybolan telefon için oturum iptali, Mac değişimi için fiziksel onaylı anahtar yenileme ve cihaz devrinde eski erişimin kaldırılması tasarlanır. Yerel sürümde şifreli hesap yedeği ve fiziksel onaylı devir mevcuttur. Uzak oturum iptali ve bulut bağlantılı cihaz devri ayrıca tasarlanmalıdır.

## Kart kaynakları ve ikinci sürüm

Mevcut derleme 2.097.152 baytlık uygulama alanının 1.810.665 baytını kullanıyor. Yaklaşık 280 KiB boş. Bu değer çalışma zamanı RAM miktarını göstermez. İlk prototip mevcut HTTPS altyapısını kullanmalı. BLE, TFT, hava tahmini ve kayıt birlikte çalışırken en düşük boş RAM, en büyük boş blok ve bağlantı sonrası bellek geri kazanımı ölçülmeli. Kayıt bölümünü küçültmeden uygulamanın sığdığı doğrulanmalı.

İlk aşamada modem portu açılmaz ve gelen bağlantı dinlenmez. Kart sunucu sertifikasını doğrular. Çevrimdışı kaldığında yerel kayıt devam eder. Yeniden bağlantıda yalnız güncel ölçüm gönderilir.

Kontrol sürümünde yalnız açık hedefler kullanılır. Örneğin “Gece modunu aç” veya “Ölçümler sayfasını seç”. Komutun cihaz kimliği, benzersiz numarası, bağlantı oturumu ve kısa geçerlilik süresi denetlenir. Çevrimdışı cihaza komut biriktirilmez. Saat güvenilir değilse ya da oturum değişmişse komut reddedilir. Telefon başarıyı ancak kart uygulanan durumu geri bildirdiğinde gösterir. Bir dakikalık gönderim ritmi etkileşimli kontrol için yavaş kalacağından kontrol aşamasında bağlantı gecikmesi ayrıca ölçülür.
