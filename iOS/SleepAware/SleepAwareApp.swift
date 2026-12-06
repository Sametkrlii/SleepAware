import SwiftUI
import WebKit

private let ink = Color(red: 0.09, green: 0.15, blue: 0.12)
private let muted = Color(red: 0.31, green: 0.38, blue: 0.35)
private let canvas = Color(red: 0.94, green: 0.95, blue: 0.92)
private let cardBorder = Color(red: 0.86, green: 0.89, blue: 0.85)
private let green = Color(red: 0.10, green: 0.30, blue: 0.22)
private let heroGreen = Color(red: 0.08, green: 0.17, blue: 0.15)
private let lime = Color(red: 0.87, green: 0.95, blue: 0.59)

@main
struct SleepAwareApp: App {
    @StateObject private var device = SleepAwareConnection()

    var body: some Scene {
        WindowGroup {
            NavigationStack {
                Dashboard(device: device)
            }
            .preferredColorScheme(.light)
            .tint(green)
        }
    }
}

private struct Dashboard: View {
    @ObservedObject var device: SleepAwareConnection
    @Environment(\.dynamicTypeSize) private var dynamicTypeSize
    @State private var showWebPanel = false

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 16) {
                header
                hero
                metricGrid
                screenPanel
                if let status = device.deviceStatus { statusPanel(status) }
            }
            .frame(maxWidth: 700)
            .padding(.horizontal, 16)
            .padding(.top, 16)
            .padding(.bottom, 30)
            .frame(maxWidth: .infinity)
        }
        .background(canvas.ignoresSafeArea())
        .foregroundStyle(ink)
        .toolbar(.hidden, for: .navigationBar)
        .sheet(isPresented: $showWebPanel) {
            NavigationStack {
                if let address = device.deviceStatus?.localAddress,
                   let url = URL(string: "http://\(address)/") {
                    LocalPanel(url: url)
                        .navigationTitle("SleepAware web paneli")
                        .navigationBarTitleDisplayMode(.inline)
                        .toolbar {
                            ToolbarItem(placement: .confirmationAction) {
                                Button("Kapat") { showWebPanel = false }
                            }
                        }
                } else {
                    ContentUnavailableView("Yerel ağ bağlantısı yok", systemImage: "wifi.slash")
                        .toolbar {
                            ToolbarItem(placement: .confirmationAction) {
                                Button("Kapat") { showWebPanel = false }
                            }
                        }
                }
            }
        }
    }

    private var header: some View {
        VStack(alignment: .leading, spacing: 12) {
            HStack(spacing: 10) {
                Image(systemName: "moon.fill")
                    .font(.system(size: 15, weight: .semibold))
                    .foregroundStyle(lime)
                    .frame(width: 35, height: 35)
                    .background(green, in: RoundedRectangle(cornerRadius: 10))
                    .accessibilityHidden(true)
                Text("SleepAware").font(.title3.weight(.heavy))
                Spacer(minLength: 0)
                if device.canDisconnect {
                    Button("Bağlantıyı kes", action: device.disconnect)
                        .font(.footnote.weight(.semibold))
                        .frame(minHeight: 44)
                }
            }
            HStack(spacing: 7) {
                badge(device.isConnected ? "BLE bağlı" : "BLE", active: device.isConnected,
                      icon: "dot.radiowaves.left.and.right")
                if let status = device.deviceStatus {
                    badge(status.wifiConnected ? "Wi-Fi bağlı" : "Wi-Fi çevrimdışı", active: status.wifiConnected,
                          icon: status.wifiConnected ? "wifi" : "wifi.slash")
                }
            }
            .accessibilityElement(children: .contain)
        }
    }

    private var hero: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text("Cihaz paneli")
                .font(.largeTitle.weight(.heavy))
                .tracking(-1.6)
                .accessibilityAddTraits(.isHeader)
            Text(device.isConnected ? "SleepAware-Samet" : device.status)
                .font(.subheadline)
                .foregroundStyle(.white.opacity(0.78))
                .accessibilityAddTraits(.updatesFrequently)
            if let clock = device.deviceStatus?.clock {
                VStack(alignment: .leading, spacing: 3) {
                    Text(clock.formatted(istanbulFormat.hour(.twoDigits(amPM: .omitted)).minute(.twoDigits)))
                        .font(.system(size: 40, weight: .bold))
                        .monospacedDigit()
                        .foregroundStyle(lime)
                    Text(clock.formatted(istanbulFormat.day().month(.wide).weekday(.wide)))
                        .font(.caption)
                        .foregroundStyle(.white.opacity(0.78))
                }
                .accessibilityElement(children: .combine)
                .accessibilityLabel("ESP32 saati, " + clock.formatted(istanbulFormat.hour().minute()))
            }
            if device.canSearch {
                Button("SleepAware-Samet’i bul ve bağlan", action: device.find)
                    .font(.subheadline.weight(.bold))
                    .padding(.horizontal, 13)
                    .frame(minHeight: 44)
                    .foregroundStyle(heroGreen)
                    .background(lime, in: RoundedRectangle(cornerRadius: 9))
            }
        }
        .padding(22)
        .frame(maxWidth: .infinity, alignment: .leading)
        .foregroundStyle(.white)
        .background(heroGreen, in: RoundedRectangle(cornerRadius: 22))
    }

    private var istanbulFormat: Date.FormatStyle {
        .init(locale: Locale(identifier: "tr_TR"), timeZone: TimeZone(identifier: "Europe/Istanbul") ?? .current)
    }

    private var metricGrid: some View {
        ViewThatFits(in: .horizontal) {
            if !dynamicTypeSize.isAccessibilitySize {
                HStack(alignment: .top, spacing: 8) {
                    ForEach(Measurement.allCases) { measurement in
                        metric(for: measurement).frame(minWidth: 95)
                    }
                }
            }
            VStack(spacing: 8) {
                ForEach(Measurement.allCases) { metric(for: $0) }
            }
        }
    }

    private func metric(for measurement: Measurement) -> some View {
        let icon: String
        let target: String
        let range: ClosedRange<Double>
        switch measurement {
        case .temperature: (icon, target, range) = ("thermometer.medium", "17–22 °C", 17...22)
        case .humidity: (icon, target, range) = ("humidity", "%40–60", 40...60)
        case .light: (icon, target, range) = ("sun.max", "≤5 lx", 0...5)
        }
        let value = device.measurements[measurement]
        let inRange = value.map { range.contains($0) }
        return VStack(alignment: .leading, spacing: 5) {
            Label(measurement.label, systemImage: icon)
                .font(.caption.weight(.semibold))
                .foregroundStyle(muted)
            ViewThatFits(in: .horizontal) {
                HStack(alignment: .firstTextBaseline, spacing: 3) {
                    Text(device.displayValue(for: measurement)).font(.title2.weight(.bold)).monospacedDigit()
                    if value != nil { Text(measurement.unit).font(.caption.weight(.semibold)).foregroundStyle(muted) }
                }
                Text(device.displayValue(for: measurement) + (value == nil ? "" : " " + measurement.unit))
                    .font(.body.weight(.bold)).monospacedDigit()
            }
            Text(inRange.map { $0 ? "Uygun" : "Hedef dışı" } ??
                 (device.missingMeasurements.contains(measurement) ? "Ölçüm yok" : "Bekleniyor"))
                .font(.caption2.weight(.bold))
                .padding(.horizontal, 5)
                .padding(.vertical, 3)
                .background(inRange.map { $0 ? Color(red: 0.88, green: 0.94, blue: 0.88) :
                    Color(red: 0.96, green: 0.92, blue: 0.84) } ?? canvas, in: RoundedRectangle(cornerRadius: 5))
            Text("Hedef " + target).font(.caption2).foregroundStyle(muted)
        }
        .frame(maxWidth: .infinity, minHeight: 92, alignment: .topLeading)
        .padding(9)
        .cardSurface()
        .accessibilityElement(children: .combine)
    }

    private var screenPanel: some View {
        VStack(alignment: .leading, spacing: 13) {
            HStack {
                heading("TFT ekranı")
                Spacer(minLength: 4)
                badge(device.nightAppearance.map { $0 ? "Gece ekranı" : "Sayfa açık" } ?? "Bekleniyor",
                      active: device.nightAppearance != nil)
            }
            Text("Ekran sayfası").font(.subheadline.weight(.semibold)).foregroundStyle(muted)
            LazyVGrid(columns: [GridItem(.flexible(), spacing: 8), GridItem(.flexible(), spacing: 8)], spacing: 8) {
                ForEach(DisplayPage.allCases) { page in
                    control(page.title, icon: page.icon, selected: device.deviceStatus?.page == page) {
                        device.setPage(page)
                    }
                    .disabled(!device.canSetPage)
                }
                control("Önceki", icon: "arrow.left") { movePage(-1) }.disabled(!device.canSetPage)
                control("Sonraki", icon: "arrow.right") { movePage(1) }.disabled(!device.canSetPage)
            }
            Text("Ekran modu").font(.subheadline.weight(.semibold)).foregroundStyle(muted)
            let modes: [DisplayMode] = device.deviceStatus?.automaticMode == nil
                ? [.day, .night] : [.automatic, .day, .night]
            LazyVGrid(columns: [GridItem(.adaptive(minimum: 91), spacing: 8)], spacing: 8) {
                ForEach(modes) { mode in
                    control(mode.title, selected: device.displayMode == mode) { device.setDisplayMode(mode) }
                        .disabled(!device.canSetNightMode)
                }
            }
            if device.nightMode == true, let page = device.deviceStatus?.page {
                control("Sayfayı 10 saniye göster", icon: "eye") { device.setPage(page) }
                    .disabled(!device.canSetPage)
            }
            if let message = device.commandMessage {
                Text(message).font(.footnote).foregroundStyle(muted)
            }
        }
        .padding(16)
        .cardSurface()
    }

    private func movePage(_ step: Int) {
        guard let page = device.deviceStatus?.page else { return }
        let count = DisplayPage.allCases.count
        if let next = DisplayPage(rawValue: UInt8((Int(page.rawValue) + count + step) % count)) {
            device.setPage(next)
        }
    }

    private func statusPanel(_ status: DeviceStatus) -> some View {
        VStack(alignment: .leading, spacing: 12) {
            heading("Cihaz durumu")
            detail("ESP32 Wi-Fi", status.wifiConnected ? "Bağlı" : "Çevrimdışı")
            if status.wifiConnected, status.signal != 0 { detail("Sinyal", "\(status.signal) dBm") }
            detail("Saat", status.clockReady ? "Hazır" : "Bekleniyor")
            detail("Canlı hava", status.liveWeather ? "Güncel" : "Canlı veri yok")
            detail("Cihaz ağı", status.directNetwork ? "Açık" : "Kapalı")
            detail("SHT31", status.temperatureSensorReady ? "Ölçüm var" : "Ölçüm yok")
            detail("BH1750", status.lightSensorReady ? "Ölçüm var" : "Ölçüm yok")
            detail("Ölçüm geçmişi", status.historyReady ? "Hazır" : "Kullanılamıyor")
            if let address = status.localAddress {
                control("Tam web panelini aç", icon: "globe") { showWebPanel = true }
                Text(address).font(.caption.monospacedDigit()).foregroundStyle(muted)
            }
        }
        .padding(16)
        .cardSurface()
    }

    private func heading(_ title: String) -> some View {
        Text(title).font(.title3.weight(.bold)).accessibilityAddTraits(.isHeader)
    }

    private func detail(_ title: String, _ value: String) -> some View {
        LabeledContent(title, value: value).font(.subheadline)
            .padding(.top, 9)
            .overlay(alignment: .top) { Rectangle().fill(cardBorder).frame(height: 1) }
    }

    private func badge(_ text: String, active: Bool, icon: String = "circle.fill") -> some View {
        Label(text, systemImage: icon)
            .font(.caption.weight(.semibold))
            .foregroundStyle(active ? green : muted)
            .padding(.horizontal, 10).padding(.vertical, 6)
            .background(active ? Color(red: 0.87, green: 0.94, blue: 0.87) : cardBorder, in: Capsule())
    }

    private func control(_ title: String, icon: String? = nil, selected: Bool = false,
                         action: @escaping () -> Void) -> some View {
        Button(action: action) {
            Group {
                if let icon { Label(title, systemImage: icon) } else { Text(title) }
            }
            .font(.footnote.weight(.semibold))
            .multilineTextAlignment(.center)
            .frame(maxWidth: .infinity, minHeight: 44)
            .padding(.horizontal, 6)
        }
        .buttonStyle(DashboardChoiceStyle(selected: selected))
        .accessibilityAddTraits(selected ? .isSelected : [])
    }
}

private struct DashboardChoiceStyle: ButtonStyle {
    let selected: Bool
    @Environment(\.isEnabled) private var enabled

    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .foregroundStyle(selected ? green : ink)
            .background(selected ? Color(red: 0.89, green: 0.94, blue: 0.81) : .white,
                        in: RoundedRectangle(cornerRadius: 9))
            .overlay { RoundedRectangle(cornerRadius: 9).strokeBorder(selected ? green.opacity(0.62) : cardBorder) }
            .contentShape(Rectangle())
            .opacity(enabled ? (configuration.isPressed ? 0.7 : 1) : 0.5)
    }
}

private extension View {
    func cardSurface() -> some View {
        background(.white, in: RoundedRectangle(cornerRadius: 16))
            .overlay { RoundedRectangle(cornerRadius: 16).strokeBorder(cardBorder) }
    }
}

private struct LocalPanel: View {
    let url: URL
    @State private var failed = false
    @State private var load = UUID()

    var body: some View {
        ZStack {
            PanelWebView(url: url, didFail: { failed = true }).id(load)
            if failed {
                ContentUnavailableView {
                    Label("Web paneli açılamadı", systemImage: "wifi.slash")
                } description: {
                    Text("iPhone’u ESP32 ile aynı Wi-Fi ağına bağla ve yerel ağ iznini kontrol et.")
                } actions: {
                    Button("Tekrar dene") {
                        failed = false
                        load = UUID()
                    }
                    Link("Tarayıcıda aç", destination: url)
                }
                .background(canvas)
            }
        }
    }
}

private struct PanelWebView: UIViewRepresentable {
    let url: URL
    let didFail: () -> Void

    func makeCoordinator() -> Coordinator { Coordinator(host: url.host, didFail: didFail) }
    func makeUIView(context: Context) -> WKWebView {
        let view = WKWebView()
        view.navigationDelegate = context.coordinator
        view.load(URLRequest(url: url, timeoutInterval: 12))
        return view
    }
    func updateUIView(_ view: WKWebView, context: Context) {}

    final class Coordinator: NSObject, WKNavigationDelegate {
        let host: String?
        let didFail: () -> Void

        init(host: String?, didFail: @escaping () -> Void) {
            self.host = host
            self.didFail = didFail
        }

        func webView(_ webView: WKWebView, decidePolicyFor action: WKNavigationAction,
                     decisionHandler: @escaping (WKNavigationActionPolicy) -> Void) {
            let url = action.request.url
            decisionHandler(url?.host == host && url?.scheme == "http" ? .allow : .cancel)
        }
        func webView(_ webView: WKWebView, didFailProvisionalNavigation navigation: WKNavigation!, withError error: Error) {
            if (error as NSError).code != NSURLErrorCancelled { didFail() }
        }
        func webView(_ webView: WKWebView, didFail navigation: WKNavigation!, withError error: Error) {
            if (error as NSError).code != NSURLErrorCancelled { didFail() }
        }
    }
}
