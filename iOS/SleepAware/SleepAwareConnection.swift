import CoreBluetooth
import Foundation
import SwiftUI

private func sleepAwareUUID(_ suffix: String) -> CBUUID {
    CBUUID(string: "DF14889E-34D0-4BB5-B43C-723837EFB36" + suffix)
}

enum Measurement: String, CaseIterable, Identifiable {
    case temperature = "2"
    case humidity = "3"
    case light = "4"

    var id: Self { self }
    var uuid: CBUUID { sleepAwareUUID(rawValue) }
    var label: String {
        switch self {
        case .temperature: "Sıcaklık"
        case .humidity: "Bağıl nem"
        case .light: "Işık"
        }
    }
    var unit: String {
        switch self {
        case .temperature: "°C"
        case .humidity: "%"
        case .light: "lx"
        }
    }
}

enum DisplayMode: UInt8, CaseIterable, Identifiable {
    case day, night, automatic
    var id: Self { self }
    var title: String {
        switch self {
        case .day: "Gündüz"
        case .night: "Gece"
        case .automatic: "Otomatik"
        }
    }
}

enum DisplayPage: UInt8, CaseIterable, Identifiable {
    case clock, measurements, weather, device

    var id: Self { self }
    var title: String {
        switch self {
        case .clock: "Saat"
        case .measurements: "Ölçümler"
        case .weather: "Hava Durumu"
        case .device: "Cihaz"
        }
    }
    var icon: String {
        switch self {
        case .clock: "clock"
        case .measurements: "chart.bar"
        case .weather: "cloud"
        case .device: "cpu"
        }
    }
}

struct DeviceStatus {
    let page: DisplayPage
    let wifiConnected: Bool
    let clockReady: Bool
    let liveWeather: Bool
    let directNetwork: Bool
    let temperatureSensorReady: Bool
    let lightSensorReady: Bool
    let historyReady: Bool
    let automaticMode: Bool?
    let clock: Date?
    let signal: Int8
    let localAddress: String?

    init?(bytes: [UInt8]) {
        guard (bytes.count == 8 || bytes.count == 12), let page = DisplayPage(rawValue: bytes[0]) else { return nil }
        self.page = page
        let flags = bytes[1]
        wifiConnected = flags & 1 != 0
        clockReady = flags & 2 != 0
        liveWeather = flags & 4 != 0
        directNetwork = flags & 8 != 0
        temperatureSensorReady = flags & 16 != 0
        lightSensorReady = flags & 32 != 0
        historyReady = flags & 64 != 0
        automaticMode = bytes.count == 12 ? (flags & 128 != 0) : nil
        if bytes.count == 12 {
            let seconds = UInt32(bytes[8]) | (UInt32(bytes[9]) << 8) |
                (UInt32(bytes[10]) << 16) | (UInt32(bytes[11]) << 24)
            clock = seconds > 0 ? Date(timeIntervalSince1970: TimeInterval(seconds)) : nil
        } else {
            clock = nil
        }
        signal = Int8(bitPattern: bytes[2])
        let octets = bytes[3...6]
        localAddress = wifiConnected && octets.contains(where: { $0 != 0 })
            ? octets.map { String($0) }.joined(separator: ".") : nil
    }
}

// Core Bluetooth delivers all callbacks on the main queue so state and timers
// are serialized with SwiftUI interactions.
final class SleepAwareConnection: NSObject, ObservableObject {
    private enum Phase {
        case unavailable, idle, scanning, connecting, connected, closing
    }

    @Published private(set) var status = "Bluetooth hazırlanıyor"
    @Published private(set) var nightMode: Bool?
    @Published private(set) var nightAppearance: Bool?
    @Published private(set) var deviceStatus: DeviceStatus?
    @Published private(set) var supportsPageControl = false
    @Published private(set) var commandMessage: String?
    @Published private var phase = Phase.unavailable
    @Published private(set) var measurements: [Measurement: Double] = [:]
    @Published private(set) var missingMeasurements = Set<Measurement>()
    @Published private var displaySubscribed = false
    @Published private var pendingRequest: UInt8?

    private let serviceUUID = sleepAwareUUID("1")
    private let displayUUID = sleepAwareUUID("5")
    private let commandUUID = sleepAwareUUID("6")
    private let deviceStatusUUID = sleepAwareUUID("7")
    private let pageCommandUUID = sleepAwareUUID("8")
    private var central: CBCentralManager!
    private var peripheral: CBPeripheral?
    private var displayCharacteristic: CBCharacteristic?
    private var commandCharacteristic: CBCharacteristic?
    private var deviceStatusCharacteristic: CBCharacteristic?
    private var pageCommandCharacteristic: CBCharacteristic?
    private var pendingWriteUUID: CBUUID?
    private var pendingValue: UInt8?
    private var checkingMode = false
    private var pendingStatusUUID: CBUUID?
    private var subscriptions = Set<CBUUID>()
    private var requestID: UInt8 = .random(in: 0...254)
    private var commandTimeout: DispatchWorkItem?
    private var connectionTimeout: DispatchWorkItem?

    @Published private(set) var updated: Date?
    private(set) var previewLabel: String?
    @Published private(set) var lightTarget: Int?
    @Published private(set) var lastSample: String?
    private let targetUUID = sleepAwareUUID("9")
    private var observesTarget = false
    private var automaticSearch = false
    private var pausedReconnect = false
    private var retry: DispatchWorkItem?
    private var lastSnapshotSave = Date.distantPast
    private let savedPeerKey = "roomPeripheral"
    private let snapshotKey = "roomLastSample"

    var isConnected: Bool { phase == .connected }
    var displayMode: DisplayMode? {
        if deviceStatus?.automaticMode == true { return .automatic }
        return nightMode.map { $0 ? .night : .day }
    }
    var canSearch: Bool { phase == .idle }
    var canDisconnect: Bool { previewLabel == nil && (phase == .scanning || phase == .connecting || phase == .connected) }
    var canSetNightMode: Bool {
        phase == .connected && displaySubscribed && nightMode != nil && pendingRequest == nil
    }

    var canSetPage: Bool {
        phase == .connected && supportsPageControl && deviceStatus != nil && pendingRequest == nil
    }

    override init() {
        super.init()
        #if DEBUG && targetEnvironment(simulator)
        if ProcessInfo.processInfo.arguments.contains("-sample-room") {
            previewLabel = "Önizleme · Örnek veri"
            phase = .connected
            measurements = [.temperature: 20.7, .humidity: 56.4, .light: 2.5]
            updated = Date()
            nightMode = false
            nightAppearance = false
            deviceStatus = DeviceStatus(bytes: [1, 255, 198, 0, 0, 0, 0, 0, 0, 0, 0, 0])
            return
        }
        #endif
        lastSample = UserDefaults.standard.string(forKey: snapshotKey)
        central = CBCentralManager(delegate: self, queue: .main)
    }

    func displayValue(for measurement: Measurement) -> String {
        measurements[measurement]?.formatted(.number.precision(.fractionLength(0...1))) ?? "—"
    }

    func find() {
        pausedReconnect = false
        startSearch(automatic: false)
    }

    private func scheduleReconnect() {
        retry?.cancel()
        guard !pausedReconnect, UserDefaults.standard.string(forKey: savedPeerKey) != nil else { return }
        let task = DispatchWorkItem { [weak self] in self?.startSearch(automatic: true) }
        retry = task
        DispatchQueue.main.asyncAfter(deadline: .now() + 5, execute: task)
    }

    private func startSearch(automatic: Bool) {
        guard canSearch, central.state == .poweredOn else { return }
        retry?.cancel()
        automaticSearch = automatic
        phase = .scanning
        status = automatic ? "Kayıtlı cihaz aranıyor…" : "Aranıyor…"
        central.scanForPeripherals(withServices: [serviceUUID])
        scheduleConnectionTimeout(after: 12, message: "Cihaz bulunamadı. Kartın açık olduğunu kontrol et.")
    }

    func disconnect() {
        pausedReconnect = true
        retry?.cancel()
        endSession(message: "Bağlantı kesildi")
    }

    func setDisplayMode(_ mode: DisplayMode) {
        guard canSetNightMode, let commandCharacteristic, let displayCharacteristic else { return }
        guard mode != .automatic || deviceStatus?.automaticMode != nil else { return }
        sendCommand(mode.rawValue, using: commandCharacteristic, confirmation: displayCharacteristic)
    }

    func setPage(_ page: DisplayPage) {
        guard canSetPage, let pageCommandCharacteristic, let deviceStatusCharacteristic else { return }
        sendCommand(page.rawValue, using: pageCommandCharacteristic, confirmation: deviceStatusCharacteristic)
    }

    private func sendCommand(_ value: UInt8, using command: CBCharacteristic, confirmation: CBCharacteristic) {
        guard let peripheral else { return }
        requestID = requestID == UInt8.max ? 1 : requestID + 1
        let currentRequest = requestID
        pendingValue = value
        pendingRequest = currentRequest
        pendingWriteUUID = command.uuid
        pendingStatusUUID = confirmation.uuid
        commandMessage = "Kartın onayı bekleniyor…"
        peripheral.writeValue(Data([value, currentRequest]), for: command, type: .withResponse)
        let timeout = DispatchWorkItem { [weak self] in
            guard let self, self.pendingRequest == currentRequest else { return }
            self.finishCommand(message: "Kart onay vermedi. Eşleştirmeyi onaylayıp tekrar dene.")
            self.peripheral?.readValue(for: confirmation)
        }
        commandTimeout = timeout
        DispatchQueue.main.asyncAfter(deadline: .now() + 25, execute: timeout)
    }

    private func finishCommand(message: String? = nil) {
        commandTimeout?.cancel()
        commandTimeout = nil
        checkingMode = false
        pendingValue = nil
        pendingRequest = nil
        pendingWriteUUID = nil
        pendingStatusUUID = nil
        commandMessage = message
    }

    private func clearValues() {
        lightTarget = nil
        observesTarget = false
        updated = nil
        measurements = [:]
        missingMeasurements = []
        nightMode = nil
        nightAppearance = nil
        deviceStatus = nil
        supportsPageControl = false
        deviceStatusCharacteristic = nil
        pageCommandCharacteristic = nil
        displaySubscribed = false
        subscriptions = []
        displayCharacteristic = nil
        commandCharacteristic = nil
        finishCommand(message: pendingRequest == nil ? nil : "Bağlantı kesildi. Kart komutu onaylamadı.")
    }

    private func scheduleConnectionTimeout(after seconds: Double, message: String) {
        connectionTimeout?.cancel()
        let timeout = DispatchWorkItem { [weak self] in self?.endSession(message: message) }
        connectionTimeout = timeout
        DispatchQueue.main.asyncAfter(deadline: .now() + seconds, execute: timeout)
    }

    private func endSession(message: String) {
        central.stopScan()
        connectionTimeout?.cancel()
        connectionTimeout = nil
        status = message
        clearValues()
        if let peripheral {
            phase = .closing
            central.cancelPeripheralConnection(peripheral)
        } else {
            phase = .idle
            scheduleReconnect()
        }
    }

    private func showUnavailable(_ message: String) {
        connectionTimeout?.cancel()
        connectionTimeout = nil
        peripheral = nil
        clearValues()
        status = message
        phase = .unavailable
    }
}

extension SleepAwareConnection: CBCentralManagerDelegate {
    func centralManagerDidUpdateState(_ central: CBCentralManager) {
        switch central.state {
        case .poweredOn:
            if phase == .unavailable {
                status = "Bağlı değil"
                phase = .idle
                if !pausedReconnect, UserDefaults.standard.string(forKey: savedPeerKey) != nil { startSearch(automatic: true) }
            }
        case .poweredOff: showUnavailable("Bluetooth kapalı")
        case .unauthorized: showUnavailable("SleepAware için Bluetooth iznini Ayarlar’dan aç.")
        case .unsupported: showUnavailable("Bu cihaz Bluetooth LE’yi desteklemiyor.")
        default: showUnavailable("Bluetooth hazırlanıyor")
        }
    }

    func centralManager(_ central: CBCentralManager, didDiscover candidate: CBPeripheral,
                        advertisementData: [String: Any], rssi RSSI: NSNumber) {
        guard phase == .scanning else { return }
        if automaticSearch && candidate.identifier.uuidString != UserDefaults.standard.string(forKey: savedPeerKey) { return }
        // The service is in the primary advertisement. The name may arrive
        // later in the scan response, so a missing name is valid.
        if let name = advertisementData[CBAdvertisementDataLocalNameKey] as? String,
           name != "SleepAware-Samet" { return }
        central.stopScan()
        peripheral = candidate
        candidate.delegate = self
        phase = .connecting
        status = "Bağlanıyor…"
        central.connect(candidate)
        scheduleConnectionTimeout(after: 15, message: "Cihaza bağlanılamadı. Tekrar dene.")
    }

    func centralManager(_ central: CBCentralManager, didConnect device: CBPeripheral) {
        guard peripheral === device, phase == .connecting else { return }
        device.discoverServices([serviceUUID])
    }

    func centralManager(_ central: CBCentralManager, didFailToConnect device: CBPeripheral, error: Error?) {
        handleDisconnected(device, message: "Cihaza bağlanılamadı. Tekrar dene.")
    }

    func centralManager(_ central: CBCentralManager, didDisconnectPeripheral device: CBPeripheral, error: Error?) {
        handleDisconnected(device, message: "Bağlantı kesildi")
    }

    private func handleDisconnected(_ device: CBPeripheral, message: String) {
        guard peripheral === device else { return }
        if phase != .closing { status = message }
        peripheral = nil
        connectionTimeout?.cancel()
        connectionTimeout = nil
        clearValues()
        phase = .idle
        scheduleReconnect()
    }
}

extension SleepAwareConnection: CBPeripheralDelegate {
    func peripheral(_ device: CBPeripheral, didDiscoverServices error: Error?) {
        guard peripheral === device, phase == .connecting else { return }
        guard error == nil, let service = device.services?.first(where: { $0.uuid == serviceUUID }) else {
            endSession(message: "SleepAware hizmeti bulunamadı.")
            return
        }
        device.discoverCharacteristics(Measurement.allCases.map(\.uuid) +
                                       [displayUUID, commandUUID, deviceStatusUUID, pageCommandUUID, targetUUID], for: service)
    }

    func peripheral(_ device: CBPeripheral, didDiscoverCharacteristicsFor service: CBService, error: Error?) {
        guard peripheral === device, phase == .connecting else { return }
        let characteristics = service.characteristics ?? []
        var readable = Set(Measurement.allCases.map(\.uuid) + [displayUUID])
        guard error == nil, readable.isSubset(of: Set(characteristics.map(\.uuid))),
              let display = characteristics.first(where: { $0.uuid == displayUUID }),
              let command = characteristics.first(where: { $0.uuid == commandUUID && $0.properties.contains(.write) }) else {
            endSession(message: "Kartın BLE yazılımı bu uygulamayla uyumlu değil.")
            return
        }
        observesTarget = characteristics.contains { $0.uuid == targetUUID }
        if observesTarget { readable.insert(targetUUID) }
        displayCharacteristic = display
        commandCharacteristic = command
        if let deviceStatus = characteristics.first(where: { $0.uuid == deviceStatusUUID && $0.properties.contains(.indicate) }),
           let pageCommand = characteristics.first(where: { $0.uuid == pageCommandUUID && $0.properties.contains(.write) }) {
            deviceStatusCharacteristic = deviceStatus
            pageCommandCharacteristic = pageCommand
            supportsPageControl = true
            readable.insert(deviceStatusUUID)
        }
        for characteristic in characteristics where readable.contains(characteristic.uuid) {
            device.setNotifyValue(true, for: characteristic)
        }
    }

    func peripheral(_ device: CBPeripheral, didUpdateNotificationStateFor characteristic: CBCharacteristic, error: Error?) {
        guard peripheral === device, phase == .connecting || phase == .connected else { return }
        guard error == nil, characteristic.isNotifying else {
            endSession(message: "Canlı güncellemeler açılamadı. Tekrar bağlan.")
            return
        }
        subscriptions.insert(characteristic.uuid)
        if characteristic.uuid == displayUUID { displaySubscribed = true }
        device.readValue(for: characteristic)
        let expectedSubscriptions = Measurement.allCases.count + (supportsPageControl ? 2 : 1) + (observesTarget ? 1 : 0)
        if subscriptions.count == expectedSubscriptions {
            phase = .connected
            UserDefaults.standard.set(device.identifier.uuidString, forKey: savedPeerKey)
            status = "Bağlı"
            connectionTimeout?.cancel()
            connectionTimeout = nil
        }
    }

    func peripheral(_ device: CBPeripheral, didUpdateValueFor characteristic: CBCharacteristic, error: Error?) {
        guard peripheral === device, phase == .connecting || phase == .connected else { return }
        if let measurement = Measurement.allCases.first(where: { $0.uuid == characteristic.uuid }) {
            updated = Date()
            guard error == nil, let data = characteristic.value, let string = String(data: data, encoding: .utf8),
                  let value = Double(string), value.isFinite else {
                measurements.removeValue(forKey: measurement)
                missingMeasurements.insert(measurement)
                return
            }
            missingMeasurements.remove(measurement)
            measurements[measurement] = value
            if Date().timeIntervalSince(lastSnapshotSave) >= 15 && measurements.count == Measurement.allCases.count {
                let stamp = Date().formatted(date: .abbreviated, time: .shortened)
                let values = Measurement.allCases.map { displayValue(for: $0) + " " + $0.unit }
                lastSample = stamp + " · " + values.joined(separator: " / ")
                UserDefaults.standard.set(lastSample, forKey: snapshotKey)
                lastSnapshotSave = Date()
            }
        } else if characteristic.uuid == targetUUID {
            lightTarget = characteristic.value.flatMap { String(data: $0, encoding: .utf8) }.flatMap(Int.init)
        } else if characteristic.uuid == displayUUID, error == nil, let data = characteristic.value {
            let bytes = Array(data)
            guard bytes.count == 3, bytes[0] <= 1, bytes[1] <= 1 else { return }
            nightMode = bytes[0] == 1
            nightAppearance = bytes[1] == 1
            confirmCommand(characteristic.uuid, request: bytes[2])
        } else if characteristic.uuid == deviceStatusUUID, error == nil, let data = characteristic.value {
            let bytes = Array(data)
            guard let status = DeviceStatus(bytes: bytes) else { return }
            deviceStatus = status
            confirmCommand(characteristic.uuid, request: bytes[7])
        }
    }

    private func confirmCommand(_ uuid: CBUUID, request: UInt8) {
        guard let expected = pendingValue else { return }
        if checkingMode {
            guard uuid == deviceStatusUUID else { return }
        } else {
            guard pendingStatusUUID == uuid, pendingRequest == request else { return }
            // Automatic mode is carried by the device status characteristic.
            // Read it after the matching display acknowledgement, even if the
            // effective night state was unchanged.
            if uuid == displayUUID, let status = deviceStatusCharacteristic {
                checkingMode = true
                peripheral?.readValue(for: status)
                return
            }
        }
        let actual = pendingStatusUUID == displayUUID ? displayMode?.rawValue : deviceStatus?.page.rawValue
        finishCommand(message: actual == expected ? nil : "Kart farklı bir durum bildirdi. Komut onaylanmadı.")
    }

    func peripheral(_ device: CBPeripheral, didModifyServices invalidatedServices: [CBService]) {
        guard peripheral === device, phase == .connecting || phase == .connected,
              invalidatedServices.contains(where: { $0.uuid == serviceUUID }) else { return }
        clearValues()
        phase = .connecting
        status = "BLE hizmeti yenileniyor…"
        scheduleConnectionTimeout(after: 15, message: "Cihaz bilgileri alınamadı. Tekrar bağlan.")
        device.discoverServices([serviceUUID])
    }

    func peripheral(_ device: CBPeripheral, didWriteValueFor characteristic: CBCharacteristic, error: Error?) {
        guard peripheral === device, characteristic.uuid == pendingWriteUUID,
              pendingRequest != nil, error != nil else { return }
        finishCommand(message: "Komut gönderilemedi. Eşleştirmeyi onaylayıp tekrar dene.")
    }
}

#if DEBUG
// Explicit hardware acceptance run. Never select a different nearby board.
extension SleepAwareConnection {
    @MainActor func checkHardware(_ archive: RoomArchive, links: Bool) async {
        let destination = URL.documentsDirectory.appendingPathComponent("hardware-check.txt")
        func mark(_ stage: String) { try? stage.write(to: destination, atomically: true, encoding: .utf8) }
        func waitFor(_ stage: String, _ condition: () -> Bool) async -> Bool {
            mark(stage)
            for _ in 0..<180 {
                if Task.isCancelled { return false }
                if condition() { return true }
                try? await Task.sleep(for: .milliseconds(250))
            }
            mark("timeout-" + stage)
            return false
        }
        guard await waitFor("connecting", { self.isConnected && self.updated != nil && self.deviceStatus?.localAddress != nil }) else { return }
        archive.configure(address: deviceStatus?.localAddress)
        let old = archive.snapshot?.synced
        await archive.sync()
        guard let saved = archive.snapshot, saved.synced != old else { mark("sync-failed"); return }
        if !links {
            do { try saved.exportNightCheck(); mark("night-synced") }
            catch { mark("export-failed") }
            return
        }
        disconnect()
        guard await waitFor("disconnect", { self.canSearch && !self.isConnected }) else { return }
        guard archive.snapshot?.synced == saved.synced else { mark("cache-lost"); return }
        pausedReconnect = false
        startSearch(automatic: true)
        guard await waitFor("reconnect", { self.isConnected && self.updated != nil && self.deviceStatus?.wifiConnected == true }) else { return }
        guard await waitFor("drop-wifi-now", { self.deviceStatus?.wifiConnected == false }) else { return }
        let before = updated
        guard await waitFor("ble-during-outage", { self.updated != before && self.deviceStatus?.wifiConnected == false }) else { return }
        await archive.sync()
        guard archive.snapshot?.synced == saved.synced && !archive.message.isEmpty else { mark("cache-changed"); return }
        guard await waitFor("wifi-return", { self.deviceStatus?.localAddress != nil }) else { return }
        archive.configure(address: deviceStatus?.localAddress)
        await archive.sync()
        guard let new = archive.snapshot, new.synced > saved.synced,
              Set(new.rows.map { $0.epoch / 60 }).count == new.rows.count else { mark("resync-failed"); return }
        mark("passed")
    }
}
#endif
