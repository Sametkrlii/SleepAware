import SwiftUI

enum DevicePage: String, Hashable {
    case weather = "Dışarıda hava", schedule = "Uyku programı", wifi = "Bağlantılar", sensors = "Sensörler ve butonlar"
}

private struct Readings: Decodable {
    let bed, wake, ekran, gece: Int
    let ekranBasili, geceBasili, sht31, bh1750, wifiBagli: Bool
    let wifiAg, wifiMesaj: String
}
private struct Forecast: Decodable {
    struct Entry: Decodable {
        let temperature: Double
        let code, day: Int
        let observed, time, precipitation: Int?
        let feelsLike, wind, low, high: Double?
        var condition: (String,String) {
            switch code {
            case 0: day == 1 ? ("sun.max","Açık") : ("moon","Açık")
            case 1,2: day == 1 ? ("cloud.sun","Parçalı bulutlu") : ("cloud.moon","Parçalı bulutlu")
            case 3: ("cloud","Bulutlu")
            case 45,48: ("cloud.fog","Sisli")
            case 51...57: ("cloud.drizzle","Çisenti")
            case 61...67,80...82: ("cloud.rain","Yağmurlu")
            case 71...77,85,86: ("cloud.snow","Karlı")
            case 95...99: ("cloud.bolt.rain","Gök gürültülü")
            default: ("cloud","Hava durumu")
            }
        }
    }
    let location: Int
    let locations: [String]
    let cached, failed: Bool
    let current: Entry?
    let hourly: [Entry]?
}
private struct NetworkName: Decodable { let ad: String; let acik: Bool?; let rssi: Int? }
private struct Reply: Decodable { let mesaj: String? }
private struct ScheduleReply: Decodable { let bed, wake: Int }

struct DevicePageView: View {
    let page: DevicePage
    let address: String?
    @State private var readings: Readings?
    @State private var weather: Forecast?
    @State private var saved: [NetworkName] = []
    @State private var nearby: [NetworkName] = []
    @State private var ssid = ""
    @State private var password = ""
    @State private var message = ""
    @State private var forget: String?
    @State private var bed = Date()
    @State private var wake = Date()
    @State private var city = 0
    @State private var busy = false

    var body: some View {
        Form {
            if !message.isEmpty { Text(message).font(.callout).accessibilityAddTraits(.updatesFrequently) }
            if busy { ProgressView("Cihazla iletişim kuruluyor") }
            Group {
                switch page {
                case .weather: weatherContent
                case .schedule: scheduleContent
                case .wifi: wifiContent
                case .sensors: sensorContent
                }
            }.disabled(busy || address == nil)
            Button("Yenile") { perform { try await load() } }.disabled(busy)
        }.scrollContentBackground(.hidden).background(canvas)
        .navigationTitle(page.rawValue)
        .task(id: address) { await run { try await load() } }
        .alert("Kayıtlı ağ silinsin mi?", isPresented: Binding(get: { forget != nil }, set: { if !$0 { forget = nil } })) {
            if let name = forget {
                Button("Sil", role: .destructive) { perform { try await wifiCommand("unut", ["ag":name]) } }
            }
            Button("Vazgeç",role:.cancel) {}
        } message: { Text(forget ?? "") }
    }

    private var scheduleContent: some View {
        Section("Gece saatleri") {
            DatePicker("Yatma", selection: $bed, displayedComponents: .hourAndMinute)
            DatePicker("Uyanma", selection: $wake, displayedComponents: .hourAndMinute)
            Button("Programı kaydet") {
                perform {
                    let b = minute(bed), w = minute(wake)
                    let reply: ScheduleReply = try await read("/api/schedule", ["bed":String(b),"wake":String(w)])
                    guard reply.bed == b, reply.wake == w else { throw URLError(.badServerResponse) }
                    message = "Uyku programı kartta kaydedildi."
                }
            }.disabled(readings == nil || minute(bed) == minute(wake))
        }
    }
    private var sensorContent: some View {
        Group {
            if let r = readings {
                Section("Sensörler") {
                    LabeledContent("Sıcaklık ve nem · SHT31",value:r.sht31 ? "Hazır" : "Yanıt yok")
                    LabeledContent("Işık · BH1750",value:r.bh1750 ? "Hazır" : "Yanıt yok")
                }
                Section("Fiziksel butonlar") {
                    buttonInfo("Buton 1",r.ekran,r.ekranBasili,"Kısa basış sonraki sayfayı açar. Bir saniye basılı tutup bırakınca cihaz uyur. Tekrar basarak uyandırabilirsin.")
                    buttonInfo("Buton 2",r.gece,r.geceBasili,"Kısa basış önceki sayfayı açar. Çift basış ekran dilini değiştirir. İki saniye basılı tutarak gece modunu değiştirebilirsin.")
                }
            }
        }
    }
    private func buttonInfo(_ title:String,_ count:Int,_ pressed:Bool,_ help:String) -> some View {
        VStack(alignment:.leading,spacing:5) {
            LabeledContent(title,value:pressed ? "Basılı" : "\(count) basış")
            Text(help).font(.footnote).foregroundStyle(.secondary)
        }
    }
    @ViewBuilder private var weatherContent: some View {
        if let w = weather {
            Section {
                if let c = w.current {
                    Label(c.condition.1,systemImage:c.condition.0)
                    Text(c.temperature.formatted()+" °C").font(.largeTitle)
                    if let felt=c.feelsLike { LabeledContent("Hissedilen",value:felt.formatted()+" °C") }
                    if let low=c.low, let high=c.high { LabeledContent("En düşük / yüksek",value:"\(low.formatted()) / \(high.formatted()) °C") }
                    if let wind=c.wind { LabeledContent("Rüzgâr",value:wind.formatted()+" km/sa") }
                    if let time=c.observed { LabeledContent(w.cached ? "Son kayıt" : "Gözlem",value:clock(time)) }
                } else { Text("Hava verisi bekleniyor.") }
                if w.failed { Text("Son güncelleme başarısız.").font(.caption) }
            } header: { Text(w.locations.indices.contains(w.location) ? w.locations[w.location] : "Güncel hava") }
            if let hours=w.hourly, !hours.isEmpty {
                Section("Önümüzdeki 12 saat") {
                    ScrollView(.horizontal) {
                        HStack(spacing:18) {
                            ForEach(Array(hours.prefix(12).enumerated()),id:\.offset) { _, h in
                                VStack(spacing:7) {
                                    if let time=h.time { Text(clock(time)).font(.caption) }
                                    Image(systemName:h.condition.0).accessibilityLabel(h.condition.1)
                                    Text(h.temperature.formatted()+"°")
                                    if let rain=h.precipitation, rain >= 0 { Label("%\(rain)",systemImage:"drop").font(.caption).foregroundStyle(.blue) }
                                }.accessibilityElement(children:.combine)
                            }
                        }
                    }
                    Text("Open-Meteo").font(.caption).foregroundStyle(.secondary)
                }
            }
            Section("Konum") {
                Picker("Şehir",selection:$city) { ForEach(w.locations.indices,id:\.self) { Text(w.locations[$0]).tag($0) } }
                Button("Uygula ve yenile") { perform {
                    _ = try await request("/api/weather",["city":String(city)])
                    try await load()
                    message = "Yenileme isteği karta iletildi."
                } }
            }
        }
    }
    @ViewBuilder private var wifiContent: some View {
        if let r=readings {
            Section("Wi-Fi") { LabeledContent("Bağlantı",value:r.wifiBagli ? r.wifiAg : "Çevrimdışı")
                if !r.wifiMesaj.isEmpty { Text(r.wifiMesaj).font(.caption) }
            }
        }
        Section("Kayıtlı ağlar") {
            if saved.isEmpty { Text("Kayıtlı ağ yok.").foregroundStyle(.secondary) }
            ForEach(saved,id:\.ad) { network in
                HStack { Text(network.ad); Spacer()
                    Menu("İşlemler") {
                        Button("Bağlan") { perform { try await wifiCommand("baglan",["ag":network.ad]) } }
                        Button("Ağı unut",role:.destructive) { forget=network.ad }
                    }
                }
            }
        }
        Section("Ağ ekle") {
            Button("Yakındaki ağları tara") { perform { try await scan() } }
            ForEach(nearby,id:\.ad) { net in Button { ssid=net.ad; password="" } label: {
                Label(net.ad,systemImage:net.acik == true ? "wifi" : "lock")
            } }
            TextField("Ağ adı",text:$ssid).textInputAutocapitalization(.never).autocorrectionDisabled()
            SecureField("Wi-Fi parolası",text:$password)
            Button("Yalnızca kaydet") { perform { try await wifiCommand("kaydet",["ag":ssid,"sifre":password]) } }.disabled(ssid.isEmpty)
            Button("Bağlan ve kaydet") { perform { try await wifiCommand("",["ag":ssid,"sifre":password]) } }.disabled(ssid.isEmpty)
        }
    }
    private func minute(_ date:Date) -> Int { Calendar.current.component(.hour,from:date)*60 + Calendar.current.component(.minute,from:date) }
    private func clock(_ epoch:Int) -> String {
        let f=DateFormatter(); f.timeZone=TimeZone(identifier:"Europe/Istanbul"); f.dateFormat="HH:mm"
        return f.string(from:Date(timeIntervalSince1970:Double(epoch)))
    }
    @MainActor private func load() async throws {
        if page == .weather {
            let w: Forecast = try await read("/api/weather")
            weather=w; city=w.location
        } else {
            let r: Readings = try await read("/api/olcumler")
            readings=r
            if page == .schedule {
                bed=Calendar.current.date(bySettingHour:r.bed/60,minute:r.bed%60,second:0,of:Date()) ?? bed
                wake=Calendar.current.date(bySettingHour:r.wake/60,minute:r.wake%60,second:0,of:Date()) ?? wake
            }
            if page == .wifi { saved = try await read("/api/wifi/kayitli") }
        }
    }
    private func wifiCommand(_ action:String,_ fields:[String:String]) async throws {
        let reply:Reply = try await read("/api/wifi"+(action.isEmpty ? "" : "/"+action),fields)
        password=""
        message=reply.mesaj ?? "İstek karta iletildi."
        saved = try await read("/api/wifi/kayitli")
    }
    private func scan() async throws {
        _ = try await request("/api/wifi/aglar",[:])
        for _ in 0..<20 {
            let (data,status) = try await request("/api/wifi/aglar")
            if status != 202 {
                var seen=Set<String>()
                nearby=try JSONDecoder().decode([NetworkName].self,from:data).sorted { ($0.rssi ?? -100) > ($1.rssi ?? -100) }.filter { seen.insert($0.ad).inserted }
                message="\(nearby.count) ağ bulundu."
                return
            }
            try await Task.sleep(for:.milliseconds(500))
        }
        throw URLError(.timedOut)
    }
    private func perform(_ operation:@escaping () async throws -> Void) { Task { await run(operation) } }
    @MainActor private func run(_ operation:() async throws -> Void) async {
        guard !busy else { return }
        busy=true;message=""
        defer { busy=false }
        do { try await operation() }
        catch { if !Task.isCancelled { message=(error as? PanelError)?.text ?? "Cihaza ulaşılamadı. Aynı Wi-Fi ağını ve yerel ağ iznini kontrol et." } }
    }
    private struct PanelError: Error { let text:String }
    private func read<T:Decodable>(_ path:String,_ fields:[String:String]?=nil) async throws -> T {
        let (data,_) = try await request(path,fields)
        return try JSONDecoder().decode(T.self,from:data)
    }
    private func request(_ path:String,_ fields:[String:String]?=nil) async throws -> (Data,Int) {
        guard let address, let url=URL(string:"http://\(address)\(path)") else { throw URLError(.notConnectedToInternet) }
        var r=URLRequest(url:url,cachePolicy:.reloadIgnoringLocalCacheData,timeoutInterval:8)
        if let fields {
            r.httpMethod="POST"; r.setValue("1",forHTTPHeaderField:"X-SleepAware")
            r.setValue("application/x-www-form-urlencoded",forHTTPHeaderField:"Content-Type")
            let allowed=CharacterSet.alphanumerics.union(CharacterSet(charactersIn:"-._~"))
            func encode(_ s:String)->String { s.addingPercentEncoding(withAllowedCharacters:allowed) ?? "" }
            r.httpBody=Data(fields.map { encode($0.key)+"="+encode($0.value) }.joined(separator:"&").utf8)
        }
        let (data,response)=try await URLSession.shared.data(for:r)
        let code=(response as? HTTPURLResponse)?.statusCode ?? 0
        guard (200..<300).contains(code) else { throw PanelError(text:(try? JSONDecoder().decode(Reply.self,from:data))?.mesaj ?? "Cihaz isteği kabul etmedi.") }
        return (data,code)
    }
}
