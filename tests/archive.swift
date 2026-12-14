// The runner compiles this with RoomArchive, using a temporary cache directory.
final class MockDevice: URLProtocol {
    static var disconnected = false
    static var temperature = 18
    override class func canInit(with request: URLRequest) -> Bool { request.url?.host == "sleepaware.invalid" }
    override class func canonicalRequest(for request: URLRequest) -> URLRequest { request }
    override func stopLoading() {}
    override func startLoading() {
        let url = request.url!
        if Self.disconnected {
            client?.urlProtocol(self, didFailWithError: URLError(.notConnectedToInternet))
            return
        }
        let body: [String:Any]
        if url.path == "/api/olcumler" {
            body = ["epoch":1728014400,"bed":1380,"wake":420,"kayitBellek":true]
        } else {
            let csv = url.query?.hasPrefix("day=20000&") == true ? "1728000000,\(Self.temperature),45,2\n" : ""
            body = ["next":csv.utf8.count,"csv":csv,"more":false]
        }
        let response = HTTPURLResponse(url: url, statusCode: 200, httpVersion: nil, headerFields: nil)!
        client?.urlProtocol(self, didReceive: response, cacheStoragePolicy: .notAllowed)
        client?.urlProtocol(self, didLoad: try! JSONSerialization.data(withJSONObject: body))
        client?.urlProtocolDidFinishLoading(self)
    }
}

let defaults = UserDefaults(suiteName: UUID().uuidString)!
let peerID = UUID().uuidString
defaults.set(peerID,forKey:"roomPeripheral")
URLProtocol.registerClass(MockDevice.self)
let original = RoomArchive()
original.configure(address:"sleepaware.invalid")
await original.sync()
precondition(original.snapshot?.rows.first?.temperature == 18)
let synced = original.snapshot!.synced
MockDevice.disconnected = true
let cached = RoomArchive()
cached.configure(address:nil)
precondition(cached.snapshot?.synced == synced)
cached.configure(address:"sleepaware.invalid")
await cached.sync()
precondition(cached.snapshot?.synced == synced && !cached.message.isEmpty)
MockDevice.disconnected = false
MockDevice.temperature = 19
await cached.sync()
precondition(cached.message.isEmpty && cached.snapshot?.rows.count == 1)
precondition(cached.snapshot?.rows.first?.temperature == 19)
defaults.set(UUID().uuidString,forKey:"roomPeripheral")
cached.configure(address:nil)
precondition(cached.snapshot == nil)
print("Cache, Wi-Fi loss, reconnect, peer isolation OK")
