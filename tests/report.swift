struct Fixture: Decodable {
    let epoch, bed, wake: Int
    let csv: String
}
let fixtures = try JSONDecoder().decode([Fixture].self, from: FileHandle.standardInput.readDataToEndOfFile())
let results: [[String: Any]] = try fixtures.map { f in
    let clock = RoomClock(epoch: f.epoch, bed: f.bed, wake: f.wake, kayitBellek: true)
    var records = [Int:RoomSample]()
    let days = Dictionary(grouping: f.csv.split(separator: "\n")) { Int($0.split(separator: ",")[0])! / 86400 }
    for _ in 0..<2 {
        for (day, rows) in days {
            try RoomSample.merge(rows.joined(separator: "\n"), day: day, into: &records)
        }
    }
    let snapshot = RoomSnapshot(clock: clock, synced: Date(), rows: records.values.sorted { $0.epoch < $1.epoch })
    let report = NightSummary(clock.lastNight, snapshot)
    return ["range":[report.id,report.interval.upperBound], "coverage":report.coverage,
            "highlight":report.highlight, "count":report.recorded,
            "metrics":report.metrics.map { m -> [Any] in
                [m.count,m.inside,m.mean.map { ($0*10).rounded()/10 } as Any]
            }]
}
FileHandle.standardOutput.write(try JSONSerialization.data(withJSONObject: results))
