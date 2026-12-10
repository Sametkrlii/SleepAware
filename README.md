# SleepAware

SleepAware, yatak odasının sıcaklığını, nemini ve ışığını ölçen bir ESP32‑C3 prototipidir. Cihaz ölçümleri kendi ekranında gösterir ve dakikalık geçmişi saklar. Yerel web paneli ve SwiftUI iPhone uygulaması üzerinden son yedi geceyi karşılaştırabilir, TFT sayfasını ve gece modunu değiştirebilirsin.

**Güncel sürüm** bu deponun varsayılan dalı olan `feature/bluetooth` üzerinde geliştiriliyor. `main` ve `stable-before-bluetooth` etiketi, Bluetooth eklenmeden önceki Wi‑Fi sürümünü gösterir.

![SleepAware web panelinde örnek verilerle sekiz saatlik gece raporu](design/screens/night-report-example.png)

## Hızlı başlangıç

| Elindeki kurulum | İlk adım |
|---|---|
| Yazılım yüklü SleepAware | Aynı Wi‑Fi ağında cihazın TFT ekranında gösterdiği yerel IP adresini tarayıcıda aç. |
| ESP32‑C3 ve Mac | Kartı USB ile bağla. Arduino IDE’de bu klasördeki sketch’i, aşağıdaki kart ayarları ve bölüm tablosuyla derle. Seri monitörü kapatıp depo kökünde `python3 sleepaware_usb.py` çalıştır. Paneli `http://localhost:8080/` adresinde aç. |
| iPhone ve Mac | Xcode’da `iOS/SleepAware.xcodeproj` dosyasını aç. İmzalama takımını ve iPhone’u seçip **Run** düğmesine bas. Canlı ölçümler ve ekran kontrolü BLE üzerinden, geçmiş eşitlemesi yerel Wi‑Fi üzerinden çalışır. |

Firmware, Arduino-ESP32 4.0.0 ile **ESP32C3 Dev Module** hedefi için derlendi. Arduino Library Manager üzerinden **Adafruit SHT31 Library**, **Adafruit GFX Library**, **Adafruit ST7735 and ST7789 Library**, bunların bağımlılıkları ve **ESP_SSLClient 3.1.4** kurulmalı. Arduino IDE sketch’i aynı adlı klasörde bekler. Klonlarken `git clone https://github.com/Sametkrlii/SleepAware.git 08_USB_Mac_Demosu` komutunu kullanabilirsin.

## Odanın durumunu izle

SHT31 sıcaklık ve nemi, BH1750 ise ışığı ölçer. Web panelinde son 12 saati inceleyebilir, CSV indirebilir ve son yedi gecenin ölçümlerini karşılaştırabilirsin. Her ölçümün kendi sekmesi vardır. Gölgeli bant referans aralığını, her nokta bir gecenin ortalamasını gösterir.

![Nem sekmesinde yedi gecenin karşılaştırması](design/screens/seven-nights.png)

## Cihaza bağlan

- **Wi‑Fi:** Yerel ağdan veya cihazın kendi ağından web panelini aç. Cihaz internete bağlıyken saati ve hava tahminini alır.
- **USB:** Mac üzerindeki USB servisi çalışırken paneli `http://localhost:8080/` adresinde aç.
- **iPhone:** SwiftUI uygulamasından **SleepAware-Samet** cihazına Bluetooth ile bağlan. Canlı ölçümleri oku, TFT sayfasını seç ve gece modunu değiştir. [Xcode kurulumu](iOS/README.md) · [BLE protokolü ve test notları](BLE_TEST.md)

<img src="design/screens/iphone-dark.png" alt="SleepAware iPhone uygulamasının koyu görünümü" width="300">

## USB paneli ve teknik notlar

Connect the ESP32-C3 to your Mac over USB and open http://localhost:8080/.
Opening `dashboard.html` directly redirects to the same address. The Mac USB
service relays commands and readings between the dashboard and the device.

The dashboard defaults to English. Use **EN / TR** to switch to Turkish or back
to English. Each panel remembers the language in the browser. The TFT also defaults to English. Double-tap Button 2 to switch the TFT language independently of the web panels. The device remembers its TFT language after restarting. Serial diagnostics are in English.

The dashboard shows live temperature, humidity and light readings, sensor status,
the device clock and button press counts. The TFT has Clock, Measurements,
Weather and Device pages. Adult sleep temperature is compared with 15.6–19.4 °C (60–67 °F), and indoor relative humidity with 30–50% throughout the day. The board stores the selected sleep window (initially 23:00–07:00, Istanbul time). Brown et al. recommend at-eye melanopic EDI ≥250 lx during the day, ≤10 lx during the three hours before bed and ≤1 lx during sleep. The BH1750 measures bedside photopic lux. The dashboard reports the fraction of night samples below 5 ordinary lx separately, using the dark-group boundary in the older-adult HEIJO-KYO observational study. It does not grade daytime lux against melanopic EDI.

The comparison uses seven completed sleep windows under the selected schedule. Each recorded minute contributes one sample. Percentages use valid samples for each sensor, and the joint percentage uses minutes with all three readings. The device retains nine UTC date files to cover nights that cross midnight. Missing history is shown explicitly. The separate demo nights page displays illustrative averages only. Those values never enter device history, night reports or CSV exports. Tap a chart or use its arrow keys to inspect a timestamped reading. Sources are linked in the panel.

The Device page shows the current network and signal strength,
whether the SHT31 and BH1750 are reporting, and whether each button has been
detected since startup.

Use the dashboard to choose a display page or switch between Automatic, Day and
Night. The device synchronizes its clock over Wi-Fi.

Use **Scan networks** and **Connect and save** to test a network and save it
after a successful connection. **Save only** adds the network without testing it.
The device stores up to six profiles and joins the last successful network on
startup. You can connect to a saved network without entering its password or
forget it. Forgetting the current network disconnects the device. The USB panel
stays available while the device changes networks.

## Standalone use with a USB power adapter

Power the ESP32 using a USB adapter. It joins the saved Wi-Fi network, syncs
time over the internet and fetches a forecast from Open-Meteo about every ten
minutes. The TFT shows current conditions and the next three hours. Open the
IP address shown by the device from a phone or computer on the same local
network to view live readings, a 12-hour forecast and the city setting. The
default city is Istanbul. Weather data older than 30 minutes is marked stale.

The device records one sample per minute while its clock is valid and retains
the last nine UTC calendar days. Use **Download CSV** on the device-hosted
panel to export it. The first column is a Unix UTC timestamp. Brief Wi-Fi
interruptions do not stop logging once the clock is set. Logging continues
in night mode and pauses during deep sleep.

## Firmware and Mac USB service

Install **ESP_SSLClient 3.1.4** from the Arduino Library Manager for the BLE firmware. Upload `08_USB_Mac_Demosu.ino` with **USB CDC On Boot** enabled and
**Partition Scheme** set to **No OTA (2MB APP/2MB SPIFFS)**. The supplied
`partitions.csv` reserves storage for history and preserves the Wi-Fi settings
partition. Keep **Erase All Flash Before Sketch Upload** disabled.

The Mac service starts automatically at sign-in. It runs
`sleepaware_usb.py` and serves `dashboard.html` from
`~/Library/Application Support/SleepAware/`. Stop the service before uploading
firmware or opening Serial Monitor:

    launchctl bootout "gui/$(id -u)/local.sleepaware.usb"

Once Arduino IDE releases the port, start it again:

    launchctl bootstrap "gui/$(id -u)" "$HOME/Library/LaunchAgents/local.sleepaware.usb.plist"

## Physical buttons

Connect Button 1 between GPIO0 and GND and Button 2 between GPIO20 and GND.
Both use the ESP32's internal pull-up resistors.

- Tap Button 1 for the next page. Hold for one second to blank the display,
  then release to enter deep sleep. Press Button 1 again to wake.
- Tap Button 2 for the previous page. Double-tap within 400 ms to switch the TFT language. Hold for two seconds to toggle night mode.
  Select **Automatic** in the dashboard to return to the 23:00–07:00 schedule.

The display starts in Automatic mode after a restart. Night mode shows the
clock and a room-conditions icon. A short press previews a page for ten seconds.
Physical control of the TFT backlight requires the BLK connection. During deep
sleep, measurements, Wi-Fi and USB communication pause.

Use http://localhost:8080/api/buttons to check the button counters. They reset
when the device restarts.

## Manage SleepAware from a phone or laptop

With the ESP32 on a USB power adapter, connect your browser device to the
same local network. Open **http://sleepaware-samet.local/** or enter the IPv4
address shown on the TFT **Device** page. The ESP32 serves the full dashboard.
No Mac service is required for that address. The USB dashboard remains
available at **http://localhost:8080/** while connected to the Mac.
The two dashboard addresses store language preferences separately.

The dashboard can switch TFT pages, set display mode or language, sync the
clock from the browser, manage saved networks, change the weather city, read
measurements and button counters, and download history as CSV. If you switch
Wi-Fi networks, reconnect your phone or laptop to the new network and use the
address shown on the TFT. Use the panel on a trusted local network. Devices
on an isolated guest network may be unable to reach the ESP32.

The Startup line reports milliseconds-to-ready as seconds for Wi-Fi, clock,
and the first successful live forecast. The panel becomes available as soon
as the device has a local IP address. The clock is synced independently, and
live weather is fetched over TLS after the clock is valid. After a restart,
an available saved forecast is marked as cached until the live request succeeds.

The header uses the local concept image in `design/cover-web.jpg`. Include that file under `design/` alongside `sleepaware_usb.py` and `dashboard.html` when installing the Mac service. The firmware embeds the image inside the compressed page.

After editing the cover or `dashboard.html`, run `python3 embed_dashboard.py` before
compiling the sketch. This generates the compressed page served by the ESP32.

### Direct access from a phone or laptop

At normal startup, SleepAware tries saved Wi-Fi networks, starting with the
most recent successful network. It starts its own password-protected network
after the first live forecast, after the first round of network attempts fails,
or after 35 seconds. With no saved networks it starts direct access immediately.

Find the **SleepAware-Samet** network name, twelve-character password, and IP
address on the TFT **Device** page. The device generates its password on first
use and saves it across restarts. Join that network from
your phone or laptop and open **http://192.168.4.1/**. If the phone reports that
this Wi-Fi has no internet, stay connected to it to use the device dashboard.
The ESP32 uses its own upstream connection for the clock and weather.

After the first round of attempts, background reconnection pauses while a
browser device is on the direct network. You can still start a network change
from the dashboard. Hold Button 2 while powering up to start direct access
immediately, without automatically trying an upstream network.
