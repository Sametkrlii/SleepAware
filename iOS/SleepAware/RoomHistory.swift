import SwiftUI
import Charts
import Network

struct RoomSample: Codable, Identifiable {
    let epoch: Int
    let temperature, humidity, light: Double?
    var id: Int { epoch }

    static func merge(_ csv: String, day: Int, into records: inout [Int: RoomSample]) throws {
        for line in csv.split(separator: "\n") {
            let fields = line.split(separator: ",", omittingEmptySubsequences: false)
            guard fields.count >= 4, let epoch = Int(fields[0]), epoch / 86400 == day else { throw URLError(.cannotParseResponse) }
            func number(_ index: Int) -> Double? {
                guard let v = Double(fields[index]), v.isFinite else { return nil }
                return v
            }
            records[epoch / 60] = RoomSample(epoch: epoch, temperature: number(1), humidity: number(2), light: number(3))
        }
    }

    func value(_ metric: Measurement) -> Double? {
        switch metric { case .temperature: temperature; case .humidity: humidity; case .light: light }
    }
}

struct RoomClock: Codable {
    let epoch, bed, wake: Int
    let kayitBellek: Bool
    var lastNight: Range<Int> {
        var end = (epoch + 10800) / 86400 * 86400 - 10800 + wake * 60
        if end > epoch { end -= 86400 }
        return (end - ((wake - bed + 1440) % 1440) * 60)..<end
    }
}

struct RoomSnapshot: Codable {
    let clock: RoomClock
    let synced: Date
    let rows: [RoomSample]
}

@MainActor
final class RoomArchive: ObservableObject {
    @Published private(set) var snapshot: RoomSnapshot?
    @Published private(set) var busy = false
    @Published private(set) var message = ""
    var syncLabel: String {
        let last = snapshot.map { "Son eşitleme · " + $0.synced.formatted() } ?? "Henüz eşitlenmedi"
        if busy { return "Wi-Fi üzerinden eşitleniyor · " + last }
        if snapshot != nil && (address == nil || wifiAvailable == false || !message.isEmpty) { return "Kayıtlı kopya · " + last }
        return last
    }
    private let wifi = NWPathMonitor(requiredInterfaceType: .wifi)
    private var wifiAvailable: Bool?
    init() {
        wifi.pathUpdateHandler = { [weak self] path in
            Task { @MainActor in
                guard let self else { return }
                let reachable = path.status == .satisfied
                let previous = self.wifiAvailable
                self.wifiAvailable = reachable
                if previous != reachable && (previous != nil || !reachable) {
                    self.generation = UUID()
                    self.busy = false
                    if !reachable { self.message = "Wi-Fi bağlantısı yok." }
                }
            }
        }
        wifi.start(queue: .main)
    }
    deinit { wifi.cancel() }
    private var peer: UUID?
    private var address: String?
    @Published private var generation = UUID()
    var syncSource: UUID { generation }
    private func file(_ peer: UUID) throws -> URL {
        try FileManager.default.url(for: .applicationSupportDirectory, in: .userDomainMask,
                                    appropriateFor: nil, create: true).appendingPathComponent("history-\(peer).json")
    }
    func configure(address: String?) {
        let id = UserDefaults.standard.string(forKey: "roomPeripheral").flatMap(UUID.init(uuidString:))
        if peer != id || address != self.address {
            generation = UUID()
            busy = false
            message = ""
        }
        if peer != id {
            peer = id
            snapshot = id.flatMap { try? JSONDecoder().decode(RoomSnapshot.self, from: Data(contentsOf: file($0))) }
        }
        self.address = address
    }
    private func fetch<T: Decodable>(_ path: String, host: String) async throws -> T {
        guard let url = URL(string: "http://\(host)\(path)") else { throw URLError(.badURL) }
        let request = URLRequest(url: url, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 8)
        let (data, response) = try await URLSession.shared.data(for: request)
        guard (response as? HTTPURLResponse)?.statusCode == 200 else { throw URLError(.badServerResponse) }
        return try JSONDecoder().decode(T.self, from: data)
    }
    func sync() async {
        guard !busy else { return }
        guard let peer, let address, wifiAvailable != false else {
            message = "Kayıtları almak için cihaza bağlan ve aynı Wi-Fi ağını kullan."
            return
        }
        let token = generation
        busy = true
        defer { if token == generation { busy = false } }
        do {
            let clock: RoomClock = try await fetch("/api/olcumler", host: address)
            guard clock.kayitBellek, clock.epoch > 0, (0..<1440).contains(clock.bed),
                  (0..<1440).contains(clock.wake), clock.bed != clock.wake else { throw URLError(.badServerResponse) }
            struct Page: Decodable { let csv: String; let next: Int; let more: Bool }
            let first = min(clock.lastNight.lowerBound - 6 * 86400, clock.epoch - 43200) / 86400
            var records = [Int: RoomSample]()
            for row in snapshot?.rows ?? [] where (first...(clock.epoch / 86400)).contains(row.epoch / 86400) {
                records[row.epoch / 60] = row
            }
            for day in first...(clock.epoch / 86400) {
                var csv = "", offset = 0
                while true {
                    try Task.checkCancellation()
                    let page: Page = try await fetch("/api/history?day=\(day)&offset=\(offset)", host: address)
                    guard page.next == offset + page.csv.utf8.count, !page.more || page.next > offset else { throw URLError(.cannotParseResponse) }
                    csv += page.csv
                    offset = page.next
                    if !page.more { break }
                }
                try RoomSample.merge(csv, day: day, into: &records)
            }
            guard token == generation else { return }
            try Task.checkCancellation()
            let result = RoomSnapshot(clock: clock, synced: Date(), rows: records.values.sorted { $0.epoch < $1.epoch })
            try JSONEncoder().encode(result).write(to: file(peer), options: .atomic)
            snapshot = result
            message = ""
        } catch {
            if token == generation && !Task.isCancelled { message = "Eşitlenemedi. Cihazla aynı Wi-Fi ağına bağlan." }
        }
    }
}

private extension Measurement {
    var color: Color {
        switch self {
        case .temperature: surfaceColor(0x995040, 0xf0ab93)
        case .humidity: surfaceColor(0x24698d, 0x8bc9ea)
        case .light: surfaceColor(0x88620c, 0xedca76)
        }
    }
    var icon: String {
        switch self { case .temperature: "thermometer.medium"; case .humidity: "drop"; case .light: "sun.max" }
    }
}
private func stamp(_ epoch: Int, day: Bool = false) -> String {
    let format = DateFormatter()
    format.locale = Locale(identifier: "tr_TR")
    format.timeZone = TimeZone(identifier: "Europe/Istanbul")
    format.dateFormat = day ? "d MMM" : "HH:mm"
    return format.string(from: Date(timeIntervalSince1970: Double(epoch)))
}
private func decimal(_ v: Double) -> String { v.formatted(.number.locale(Locale(identifier:"tr_TR")).precision(.fractionLength(0...2))) }

private struct MetricButtons: View {
    @Binding var metric: Measurement
    var body: some View {
        ViewThatFits(in: .horizontal) {
            HStack { buttons }
            VStack(alignment: .leading) { buttons }
        }
    }
    @ViewBuilder var buttons: some View {
        ForEach(Measurement.allCases) { m in
            Button { metric = m } label: { Label(m.label, systemImage: m.icon) }
                .buttonStyle(.bordered).tint(m.color).font(.subheadline)
                .background(metric == m ? m.color.opacity(0.17) : .clear, in: RoundedRectangle(cornerRadius: 8))
                .accessibilityAddTraits(metric == m ? .isSelected : [])
        }
    }
}

private struct SyncStatus: View {
    @EnvironmentObject var archive: RoomArchive
    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            Text(archive.syncLabel).font(.caption)
            if !archive.message.isEmpty { Text(archive.message).font(.subheadline) }
            if archive.busy { ProgressView("Eşitleniyor") }
            else { Button(archive.message.isEmpty ? "Eşitle" : "Tekrar dene") { Task { await archive.sync() } } }
        }
    }
}

struct HistoryScreen: View {
    @EnvironmentObject var archive: RoomArchive
    @State var metric: Measurement
    var night: Range<Int>?
    @State private var hours = 12
    @State private var picked: Int?
    private struct Point: Identifiable {
        let epoch: Int, segment: Int
        let value: Double
        var id: Int { epoch }
    }
    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 16) {
                MetricButtons(metric: $metric)
                if night == nil {
                    Picker("Süre", selection: $hours) {
                        ForEach([1,3,12], id: \.self) { Text("\($0) saat").tag($0) }
                    }.pickerStyle(.segmented)
                }
                if let data = archive.snapshot {
                    let end = data.clock.epoch
                    let range = night ?? ((end - hours * 3600)..<(end + 1))
                    plot(data.rows, range)
                }
                SyncStatus()
            }.padding()
        }.background(canvas).navigationTitle(night == nil ? "Ölçüm geçmişi" : "Geceyi incele")
        .task(id: archive.syncSource) { await archive.sync() }
        .onChange(of: metric) { picked = nil }.onChange(of: hours) { picked = nil }
    }
    private func plot(_ rows: [RoomSample], _ range: Range<Int>) -> some View {
        var points: [Point] = [], segment = 0
        for row in rows where range.contains(row.epoch) {
            guard let v = row.value(metric) else { continue }
            if let last = points.last, row.epoch / 60 != last.epoch / 60 + 1 { segment += 1 }
            points.append(Point(epoch: row.epoch, segment: segment, value: v))
        }
        let selected = points.first { $0.epoch == picked }
        return VStack(alignment: .leading) {
            if night != nil {
                Label(metric.label+" ("+metric.unit+")", systemImage: metric.icon).font(.headline)
                Text(stamp(range.upperBound, day: true)+" · "+stamp(range.lowerBound)+"–"+stamp(range.upperBound))
                    .font(.subheadline).foregroundStyle(.secondary)
            }
            if points.isEmpty { Text("Bu aralıkta kayıt yok.").foregroundStyle(.secondary) }
            Chart {
                ForEach(points) { p in
                    LineMark(x: .value("Saat", p.epoch), y: .value(metric.label, p.value), series: .value("Kesit", p.segment))
                    PointMark(x: .value("Saat", p.epoch), y: .value(metric.label, p.value)).symbolSize(5)
                }
                if let p = selected {
                    RuleMark(xStart: .value("Başlangıç", range.lowerBound), xEnd: .value("Saat", p.epoch), y: .value(metric.label, p.value))
                        .lineStyle(StrokeStyle(lineWidth: 1, dash: [3,3]))
                        .annotation(position: .leading, spacing: 0) { Text(decimal(p.value)+" "+metric.unit).font(.caption2).padding(3).background(.regularMaterial) }
                    PointMark(x: .value("Saat", p.epoch), y: .value(metric.label, p.value)).symbolSize(65)
                }
            }.foregroundStyle(metric.color).chartXScale(domain: range.lowerBound...range.upperBound)
            .chartYAxis { AxisMarks(position: .leading) }
            .chartXAxis { AxisMarks(values: [range.lowerBound,(range.lowerBound+range.upperBound)/2,range.upperBound]) { tick in
                AxisGridLine()
                if let t = tick.as(Int.self) { AxisValueLabel { Text(stamp(t)) } }
            }}
            .chartOverlay { proxy in GeometryReader { geometry in
                if let frame = proxy.plotFrame {
                    let rect = geometry[frame]
                    Rectangle().fill(.clear).contentShape(Rectangle()).simultaneousGesture(
                        LongPressGesture(minimumDuration: 0.3).sequenced(before: DragGesture(minimumDistance: 0))
                            .onChanged { state in
                                if case .second(true, let drag?) = state, let epoch: Int = proxy.value(atX: drag.location.x - rect.minX) {
                                    picked = points.first { $0.epoch / 60 == epoch / 60 }?.epoch
                                }
                            })
                    if let selected, let x = proxy.position(forX: selected.epoch) {
                        Text(stamp(selected.epoch)).font(.caption2).padding(2).background(.regularMaterial)
                            .position(x: min(max(rect.minX+x,20),geometry.size.width-20), y: rect.maxY+8).allowsHitTesting(false)
                    }
                }
            }}.frame(height: 240)
            .accessibilityElement(children: .ignore).accessibilityLabel(metric.label)
            .accessibilityValue(selected.map { decimal($0.value)+" "+metric.unit+", "+stamp($0.epoch) } ?? "Ölçüm seç")
            .accessibilityAdjustableAction { direction in
                guard !points.isEmpty else { return }
                let index = points.firstIndex { $0.epoch == picked } ?? -1
                picked = points[min(points.count-1,max(0,index + (direction == .increment ? 1 : -1)))].epoch
            }
        }.padding().cardSurface()
    }
}

private struct NightMetric {
    let metric: Measurement
    let count, below, above: Int
    let mean: Double?
    let target: String
    var inside: Int { count - below - above }
    var percent: Double? { count > 0 ? 100 * Double(inside) / Double(count) : nil }
    init(_ metric: Measurement, rows: [RoomSample]) {
        self.metric = metric
        let values = rows.compactMap { $0.value(metric) }
        count = values.count
        mean = values.isEmpty ? nil : values.reduce(0,+) / Double(values.count)
        let low, high: Double
        switch metric {
        case .temperature: (low,high,target) = (15.6,19.4,"15,6–19,4 °C")
        case .humidity: (low,high,target) = (30,50,"%30–50")
        case .light: (low,high,target) = (0,5,"<5 lx")
        }
        below = values.filter { $0 < low }.count
        above = values.filter { metric == .light ? $0 >= high : $0 > high }.count
    }
}

private struct NightSummary: Identifiable {
    let interval: Range<Int>
    let metrics: [NightMetric]
    let recorded: Int
    var id: Int { interval.lowerBound }
    var date: String { stamp(interval.upperBound, day: true) }
    var minutes: Int { interval.count / 60 }
    init(_ interval: Range<Int>, _ snapshot: RoomSnapshot) {
        self.interval = interval
        let rows = snapshot.rows.filter { interval.contains($0.epoch) }
        recorded = rows.count
        metrics = Measurement.allCases.map { NightMetric($0, rows: rows) }
    }
    var coverage: String {
        if metrics.allSatisfy({ $0.count == 0 }) { return "Kayıt yok" }
        return metrics.contains { $0.count < minutes } ? "Kısmi kayıt" : "Tam kayıt"
    }
    var highlight: String {
        var longest = 0
        var result = ""
        for item in metrics {
            for (count, direction) in [(item.below,"altındaydı"),(item.above,"üzerindeydi")] where count > longest {
                longest = count
                let name = item.metric == .humidity ? "Nem" : item.metric.label
                result = "\(name) \(count) dakika hedefin \(direction)."
            }
        }
        if longest > 0 { return result }
        return coverage == "Kayıt yok" ? "Bu gece için kayıt yok." : "Kaydedilen tüm ölçümler hedefteydi."
    }
}

struct NightScreen: View {
    @EnvironmentObject var archive: RoomArchive
    var interval: Range<Int>?
    var metric: Measurement = .light
    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 12) {
                if let data = archive.snapshot {
                    let night = NightSummary(interval ?? data.clock.lastNight, data)
                    Text(night.date+" · "+night.coverage).font(.headline)
                    Text(night.highlight).font(.title3.bold())
                    Text("\(stamp(night.id))–\(stamp(night.interval.upperBound)) · \(night.recorded)/\(night.minutes) dk kayıt").font(.caption)
                    ForEach(night.metrics, id: \.metric) { item in
                        VStack(alignment: .leading, spacing: 6) {
                            Label(item.metric.label, systemImage: item.metric.icon).foregroundStyle(item.metric.color)
                            if let mean = item.mean {
                                Text("Gece ortalaması · "+decimal((mean*10).rounded()/10)+" "+item.metric.unit)
                                    .font(.headline)
                                ProgressView(value: Double(item.inside), total: Double(item.count)).tint(item.metric.color)
                                Text("Hedef \(item.target) · \(item.inside)/\(item.count) dk hedefte").font(.caption)
                            } else { Text("Ölçüm yok") }
                        }.frame(maxWidth: .infinity, alignment: .leading).padding().cardSurface()
                    }
                    NavigationLink { HistoryScreen(metric: metric, night: night.interval) } label: {
                        Label("Geceyi incele", systemImage: "waveform.path.ecg").frame(maxWidth: .infinity, minHeight: 36)
                    }.buttonStyle(.borderedProminent)
                    if interval == nil {
                        NavigationLink { WeekScreen() } label: {
                            Label("Geceleri karşılaştır", systemImage: "chart.xyaxis.line").frame(maxWidth: .infinity, minHeight: 36)
                        }.buttonStyle(.bordered)
                    }
                }
                SyncStatus()
            }.padding()
        }.background(canvas).navigationTitle("Gece raporu")
        .task(id: archive.syncSource) { if interval == nil { await archive.sync() } }
    }
}

private struct WeekScreen: View {
    @EnvironmentObject var archive: RoomArchive
    @State private var metric: Measurement = .temperature
    @State private var timeMode = false
    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 16) {
                MetricButtons(metric: $metric)
                Picker("Karşılaştırma", selection: $timeMode) {
                    Text("Gece ortalaması").tag(false)
                    Text("Hedefte geçen süre").tag(true)
                }.pickerStyle(.segmented)
                if let data = archive.snapshot {
                    let latest = data.clock.lastNight
                    let nights = (0..<7).map { index in
                        let offset = (6-index)*86400
                        return NightSummary((latest.lowerBound-offset)..<(latest.upperBound-offset),data)
                    }
                    let unit = timeMode ? "%" : metric.unit
                    let means = nights.compactMap { $0.metrics.first { $0.metric == metric }?.mean }
                    let lower = timeMode ? 0.0 : min(0, floor(means.min() ?? 0))
                    let upper = timeMode ? 100.0 : max(1, ceil(means.max() ?? 1))
                    let mode = timeMode ? "Hedefte geçen süre" : "Gece ortalaması"
                    Text("\(metric.label) · \(mode) (\(unit))").font(.headline)
                    Chart {
                        ForEach(Array(nights.enumerated()), id: \.offset) { index, night in
                            if let item = night.metrics.first(where: { $0.metric == metric }),
                               let value = timeMode ? item.percent : item.mean {
                                BarMark(x: .value("Gece", index), y: .value(metric.label, value))
                                    .foregroundStyle(metric.color).cornerRadius(4)
                            }
                        }
                    }.chartYScale(domain: lower...upper).chartXScale(domain: -0.5...6.5)
                    .chartXAxis { AxisMarks(values: Array(0..<7)) { tick in
                        if let index = tick.as(Int.self) { AxisValueLabel { Text(nights[index].date).font(.caption2) } }
                    }}.chartYAxis { AxisMarks(position: .leading) }.frame(height: 180)
                    .chartOverlay { proxy in GeometryReader { geo in
                        if let frame = proxy.plotFrame {
                            HStack(spacing: 0) {
                                ForEach(nights) { night in
                                    NavigationLink { NightScreen(interval: night.interval, metric: metric) } label: { Color.clear.contentShape(Rectangle()) }
                                        .accessibilityLabel(night.date+" gece raporu")
                                }
                            }.frame(width: geo[frame].width,height: geo[frame].height).position(x: geo[frame].midX,y: geo[frame].midY)
                        }
                    }}
                    ForEach(nights.reversed()) { night in
                        NavigationLink {
                            NightScreen(interval: night.interval, metric: metric)
                        } label: {
                            let item = night.metrics.first { $0.metric == metric }
                            let value = timeMode ? item?.percent : item?.mean
                            HStack {
                                VStack(alignment: .leading) { Text(night.date); Text(night.coverage).font(.caption) }
                                Spacer()
                                Text(value.map { decimal(($0*10).rounded()/10)+" "+unit } ?? "—")
                                Image(systemName:"chevron.right").font(.caption)
                            }.frame(minHeight: 44).padding(.horizontal,12).cardSurface()
                        }
                    }
                }
            }.padding()
        }.background(canvas).navigationTitle("Geceleri karşılaştır")
    }
}

#if DEBUG
extension RoomSnapshot {
    // Aggregates only. Use the same seven completed windows as the UI.
    func exportNightCheck() throws {
        let reports: [[String: Any]] = (0..<7).map { offset in
            let recent = clock.lastNight
            let interval = (recent.lowerBound-offset*86400)..<(recent.upperBound-offset*86400)
            let report = NightSummary(interval, self)
            return ["range":[report.id,interval.upperBound], "coverage":report.coverage,
                    "highlight":report.highlight, "count":report.recorded,
                    "metrics":report.metrics.map { m -> [Any] in
                        [m.count,m.inside,m.mean.map { ($0*10).rounded()/10 } as Any]
                    }]
        }
        try JSONSerialization.data(withJSONObject: ["reports":reports, "generated":Date().timeIntervalSince1970]).write(
            to: URL.documentsDirectory.appendingPathComponent("hardware-night.json"), options: .atomic)
    }
}
#endif
