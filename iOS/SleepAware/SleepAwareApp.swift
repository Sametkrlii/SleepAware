import SwiftUI
import WebKit

func surfaceColor(_ day: UInt32, _ night: UInt32) -> Color {
    Color(uiColor: UIColor { traits in
        let rgb = traits.userInterfaceStyle == .dark ? night : day
        return UIColor(red: CGFloat(rgb >> 16) / 255, green: CGFloat((rgb >> 8) & 255) / 255,
                       blue: CGFloat(rgb & 255) / 255, alpha: 1)
    })
}

private let ink = surfaceColor(0x192a35, 0xf0eadf)
private let muted = surfaceColor(0x52616a, 0xbac2c3)
let canvas = surfaceColor(0xf4f0e7, 0x111b29)
private let paper = surfaceColor(0xfffaf1, 0x1a2838)
private let cardBorder = surfaceColor(0xd8d4c8, 0x374552)
private let green = surfaceColor(0x385749, 0xc0d3b5)
private let selectedSurface = surfaceColor(0xe1e9d9, 0x30483f)
private let amber = surfaceColor(0xf4e5c9, 0x493b2d)
private let navy = Color(red: 0.08, green: 0.13, blue: 0.19)

@main
struct SleepAwareApp: App {
    @StateObject private var archive = RoomArchive()
    @StateObject private var device = SleepAwareConnection()

    var body: some Scene {
        WindowGroup {
            NavigationStack {
                Dashboard(device: device)
            }
            .environmentObject(archive)
            #if DEBUG
            .task {
                let args = ProcessInfo.processInfo.arguments
                if args.contains("-check-links") || args.contains("-check-night") {
                    await device.checkHardware(archive, links: args.contains("-check-links"))
                }
            }
            #endif
            .tint(green)
        }
    }
}

private struct Dashboard: View {
    @ObservedObject var device: SleepAwareConnection
    @Environment(\.dynamicTypeSize) private var dynamicTypeSize
    @EnvironmentObject private var archive: RoomArchive
    @State private var selectedMetric: Measurement = .light
    @State private var showNight = false
    @State private var showHistory = false
    @State private var showDisplay = false
    @State private var showStatus = false
    @State private var showWebPanel = false
    @State private var localPage: DevicePage?

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 16) {
                header
                if device.isConnected {
                    VStack(alignment: .leading, spacing: 4) {
                        Text("Odanın durumu").font(.system(.largeTitle, design: .serif))
                            .accessibilityAddTraits(.isHeader)
                        if let updated = device.updated {
                            Text("Son güncelleme · " + updated.formatted(date: .omitted, time: .standard))
                                .font(.caption).foregroundStyle(muted)
                        }
                    }
                    metricGrid
                    sectionCards
                } else {
                    if archive.snapshot != nil {
                        heading("Kayıtlı oda verileri")
                        historyCard
                        sectionCard("Gece raporu", "moon.stars", "Son eşitlenen gece") { showNight = true }
                    }
                    welcome
                }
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
        .navigationDestination(isPresented: $showNight) {
            NightScreen()
        }
        .navigationDestination(isPresented: $showHistory) {
            HistoryScreen(metric: selectedMetric)
        }
        .onAppear { archive.configure(address: device.deviceStatus?.localAddress) }
        .onChange(of: device.isConnected) { _, _ in archive.configure(address: device.deviceStatus?.localAddress) }
        .onChange(of: device.deviceStatus?.localAddress) { _, address in archive.configure(address: address) }
        .navigationDestination(isPresented: $showDisplay) {
            ScrollView { screenPanel.padding() }.navigationTitle("TFT ekran").background(canvas)
        }
        .navigationDestination(isPresented: $showStatus) {
            ScrollView {
                if let status = device.deviceStatus { statusPanel(status).padding() }
                else { Text("Cihaz durumu bekleniyor") }
                Button("Sensörler ve fiziksel butonlar") { localPage = .sensors }
            }.navigationTitle("Cihaz durumu").background(canvas)
        }
        .navigationDestination(item: $localPage) { page in
            DevicePageView(page: page, address: device.deviceStatus?.localAddress ?? (device.deviceStatus?.directNetwork == true ? "192.168.4.1" : nil))
        }
        .navigationDestination(isPresented: $showWebPanel) {
            if let address = device.deviceStatus?.localAddress,
               let url = URL(string: "http://\(address)/?lang=tr") {
                LocalPanel(url: url).navigationTitle("SleepAware").navigationBarTitleDisplayMode(.inline)
            } else {
                ContentUnavailableView("Yerel ağ bağlantısı yok", systemImage: "wifi.slash")
            }
        }
    }

    private var header: some View {
        VStack(alignment: .leading, spacing: 12) {
            HStack(spacing: 10) {
                Image(systemName: "moon.fill")
                    .font(.system(size: 15, weight: .semibold))
                    .foregroundStyle(.white)
                    .frame(width: 35, height: 35)
                    .background(navy, in: RoundedRectangle(cornerRadius: 10))
                    .accessibilityHidden(true)
                Text("SleepAware").font(.system(.title, design: .serif))
                Spacer(minLength: 0)
                if device.canDisconnect {
                    Button("Bağlantıyı kes", action: device.disconnect)
                        .font(.footnote.weight(.semibold))
                        .frame(minHeight: 44)
                }
            }
            if device.isConnected {
                let layout = dynamicTypeSize.isAccessibilitySize ? AnyLayout(VStackLayout(alignment: .leading)) : AnyLayout(HStackLayout())
                layout {
                    badge(device.previewLabel ?? "Bluetooth bağlı", active: true, icon: "dot.radiowaves.left.and.right")
                    if let status = device.deviceStatus {
                        badge(status.wifiConnected ? "Wi-Fi bağlı" : "Wi-Fi çevrimdışı", active: status.wifiConnected,
                              icon: status.wifiConnected ? "wifi" : "wifi.slash")
                    }
                }
            }
        }
    }

    private static let cover: UIImage? = Bundle.main.url(forResource: "cover-mobile", withExtension: "jpg")
        .flatMap { UIImage(contentsOfFile: $0.path) }

    private var welcome: some View {
        VStack(alignment: .leading, spacing: 18) {
            Color.clear.aspectRatio(1.12, contentMode: .fit)
                .overlay {
                    if let cover = Self.cover {
                        Image(uiImage: cover).resizable().scaledToFill().accessibilityHidden(true)
                    }
                }
                .clipped()
                .overlay(alignment: .bottomTrailing) {
                    Text("Konsept görsel").font(.caption2).foregroundStyle(.white)
                        .padding(5).background(navy.opacity(0.85), in: Capsule()).padding(10)
                }
                .clipShape(RoundedRectangle(cornerRadius: 20))
            Text("Odanın durumu").font(.system(.largeTitle, design: .serif)).accessibilityAddTraits(.isHeader)
            Text("Sıcaklığı, nemi ve ışığı gör. Komodindeki ekranı telefonundan ayarla.")
                .font(.body).foregroundStyle(muted)
            Divider()
            Label("SleepAware-Samet", systemImage: "dot.radiowaves.left.and.right")
                .font(.headline)
            Text(device.status).font(.subheadline).foregroundStyle(muted)
                .accessibilityAddTraits(.updatesFrequently)
            if let sample = device.lastSample {
                Text("Son kayıt · " + sample).font(.caption).foregroundStyle(muted)
            }
            Button(action: device.find) {
                Label("Bağlan", systemImage: "link").font(.headline)
                    .frame(maxWidth: .infinity, minHeight: 50)
            }
            .buttonStyle(.plain).foregroundStyle(paper)
            .background(green, in: RoundedRectangle(cornerRadius: 14))
            .disabled(!device.canSearch)
            .opacity(device.canSearch ? 1 : 0.65)
        }
    }

    private var metricGrid: some View {
        VStack(spacing: 0) {
            ForEach(Measurement.allCases) { measurement in
                Button {
                    selectedMetric = measurement
                    showHistory = true
                } label: {
                    metric(for: measurement).padding(.horizontal, 16).padding(.vertical, 10)
                        .frame(maxWidth: .infinity, alignment: .leading).contentShape(Rectangle())
                }.buttonStyle(.plain).accessibilityHint("Son 12 saati göster")
                if measurement != .light { Divider().padding(.horizontal, 16) }
            }
        }.cardSurface()
    }

    private func metric(for measurement: Measurement) -> some View {
        let icon: String
        let target: String
        let range: ClosedRange<Double>?
        switch measurement {
        case .temperature: (icon, target, range) = ("thermometer.medium", "Uykuda 15,6–19,4 °C", device.lightTarget == -5 ? 15.6...19.4 : nil)
        case .humidity: (icon, target, range) = ("humidity", "%30–50", 30...50)
        case .light:
            switch device.lightTarget {
            case 250, -10:
                let lux = device.measurements[.light] ?? 0
                let description = lux <= 50 ? "Karanlık" : lux <= 400 ? "Loş" : lux <= 1000 ? "Normal" : "Aydınlık"
                (icon, target, range) = ("lightbulb", description, nil)
            case -5: (icon, target, range) = ("moon", "Gece · karanlık <5 lx", 0...Double(5).nextDown)
            default: (icon, target, range) = ("clock", "Hedef bekleniyor", nil)
            }
        }
        let value = device.measurements[measurement]
        let inRange = value.flatMap { range?.contains($0) }
        let readingState = inRange.map { $0 ? "Hedef aralığında" : "Hedef dışında" }
            ?? (device.missingMeasurements.contains(measurement) ? "Sensör yanıt vermiyor" : "Ölçüm bekleniyor")
        let state: String
        if measurement == .humidity, let value, let range {
            let humidityState: String
            // Emphasize readings more than ten percentage points outside the target.
            switch value {
            case ..<(range.lowerBound - 10): humidityState = "Fazla kuru"
            case ..<range.lowerBound: humidityState = "Kuru"
            case ...range.upperBound: humidityState = "Hedefte"
            case ...(range.upperBound + 10): humidityState = "Nemli"
            default: humidityState = "Fazla nemli"
            }
            state = humidityState + " · Hedef " + target
        } else {
            state = value != nil ? (range == nil ? target : target + " · " + readingState) : readingState
        }
        return ViewThatFits(in: .horizontal) {
            HStack(spacing: 10) {
                metricLabel(measurement.label, icon: icon, state: state, inRange: inRange)
                Spacer(minLength: 12)
                metricValue(measurement)
            }
            VStack(alignment: .leading, spacing: 6) {
                metricLabel(measurement.label, icon: icon, state: state, inRange: inRange)
                metricValue(measurement)
            }.frame(maxWidth: .infinity, alignment: .leading)
        }
        .accessibilityElement(children: .combine)
        .accessibilityHint(target)
    }

    private func metricLabel(_ label: String, icon: String, state: String, inRange: Bool?) -> some View {
        HStack(spacing: 12) {
            Image(systemName: icon).frame(width: 34, height: 34)
                .background(inRange == false ? amber : selectedSurface, in: Circle())
                .accessibilityHidden(true)
            VStack(alignment: .leading, spacing: 2) {
                Text(label).font(.headline)
                Text(state).font(.caption).foregroundStyle(muted)
            }
        }
    }

    private func metricValue(_ measurement: Measurement) -> some View {
        HStack(alignment: .firstTextBaseline, spacing: 3) {
            Text(device.displayValue(for: measurement)).font(.system(.largeTitle, design: .serif)).monospacedDigit()
            Text(measurement.unit).font(.subheadline).foregroundStyle(muted)
        }
    }

    private var historyCard: some View {
        VStack(alignment: .leading, spacing: 6) {
            sectionCard("Ölçüm geçmişi", "chart.xyaxis.line", "1 · 3 · 12 saat") { showHistory = true }
            Label(archive.syncLabel, systemImage: "clock.arrow.circlepath")
                .font(.footnote).foregroundStyle(muted).fixedSize(horizontal: false, vertical: true)
        }
    }

    private var sectionCards: some View {
        VStack(alignment: .leading, spacing: 10) {
            heading("Oda ve çevre")
            historyCard
            sectionCard("Dışarıda hava", "cloud", device.deviceStatus?.liveWeather == true ? "Güncel" : "Tahmin") { localPage = .weather }
            heading("Gece ve uyku")
            sectionCard("Gece raporu", "moon.stars", "Son gece ve haftalık karşılaştırma") { showNight = true }
            sectionCard("Uyku programı", "bed.double", "Yatma ve uyanma saatleri") { localPage = .schedule }
            heading("Cihaz ve bağlantı")
            sectionCard("TFT ekran", "display", device.displayMode?.title ?? "Bekleniyor") { showDisplay = true }
            sectionCard("Bağlantılar", "wifi", device.deviceStatus?.wifiConnected == true ? "Wi-Fi bağlı" : "Wi-Fi ayarları") { localPage = .wifi }
            sectionCard("Cihaz durumu", "sensor", device.isConnected ? "Bluetooth bağlı" : "Bağlantı yok") { showStatus = true }
        }
    }

    private func sectionCard(_ title: String, _ icon: String, _ summary: String, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            HStack(spacing: 12) {
                Image(systemName: icon).foregroundStyle(green).frame(width: 32)
                VStack(alignment: .leading) {
                    Text(title).font(.subheadline.weight(.semibold))
                    Text(summary).font(.caption).foregroundStyle(muted)
                }
                Spacer()
                Image(systemName: "chevron.right").font(.caption).foregroundStyle(muted)
            }.padding(12).cardSurface()
        }.buttonStyle(.plain)
    }

    private var screenPanel: some View {
        VStack(alignment: .leading, spacing: 13) {
            HStack {
                heading("TFT ekranı")
                Spacer(minLength: 4)
                badge(device.nightAppearance.map { $0 ? "Gece ekranı" : "Sayfa açık" } ?? "Bekleniyor",
                      active: device.nightAppearance != nil)
            }
            Toggle(isOn: Binding(get: { device.nightMode == true }, set: {
                device.setDisplayMode($0 ? .night : .day)
            })) {
                Label("Gece Modu", systemImage: "moon")
            }
            .disabled(!device.canSetNightMode)
            .accessibilityValue(device.nightMode.map { $0 ? "Açık" : "Kapalı" } ?? "Bekleniyor")
            .tint(Color(red: 0.32, green: 0.45, blue: 0.36))
            if let message = device.commandMessage {
                Text(message).font(.footnote).foregroundStyle(muted).accessibilityAddTraits(.updatesFrequently)
            }
            Divider()
            Text("Ekran sayfası").font(.subheadline.weight(.semibold)).foregroundStyle(muted)
            LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 8), count: dynamicTypeSize.isAccessibilitySize ? 1 : 2), spacing: 8) {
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
            detail("Wi-Fi", status.wifiConnected ? "Bağlı" : "Çevrimdışı")
            if status.wifiConnected, status.signal != 0 { detail("Sinyal", "\(status.signal) dBm") }
            detail("Saat", status.clock?.formatted(date: .abbreviated, time: .shortened) ?? (status.clockReady ? "Hazır" : "Bekleniyor"))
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
        Text(title).font(.system(.title2, design: .serif)).accessibilityAddTraits(.isHeader)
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
            .background(active ? selectedSurface : cardBorder, in: Capsule())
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
            .background(selected ? selectedSurface : paper,
                        in: RoundedRectangle(cornerRadius: 9))
            .overlay { RoundedRectangle(cornerRadius: 9).strokeBorder(selected ? green.opacity(0.62) : cardBorder) }
            .contentShape(Rectangle())
            .opacity(enabled ? (configuration.isPressed ? 0.7 : 1) : 0.5)
    }
}

extension View {
    func cardSurface() -> some View {
        background(paper, in: RoundedRectangle(cornerRadius: 16))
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
                    Text("iPhone’u SleepAware ile aynı Wi-Fi ağına bağla ve yerel ağ iznini kontrol et.")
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
        view.allowsBackForwardNavigationGestures = true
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
