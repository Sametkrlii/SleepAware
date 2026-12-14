// Local provisioning client. Run with swift tools/Account.swift <account> <action>.
import Foundation
import CryptoKit
import Security

func stop(_ text: String) -> Never {
    FileHandle.standardError.write(Data((text + "\n").utf8))
    exit(1)
}

func accountKey(_ account: String, create: Bool) -> SymmetricKey {
    var query: [String: Any] = [
        kSecClass as String: kSecClassGenericPassword,
        kSecAttrService as String: "SleepAware.local.account.v1",
        kSecAttrAccount as String: account,
        kSecReturnData as String: true
    ]
    var item: CFTypeRef?
    let status = SecItemCopyMatching(query as CFDictionary, &item)
    if status == errSecSuccess, let data = item as? Data, data.count == 32 {
        return SymmetricKey(data: data)
    }
    guard status == errSecItemNotFound && create else { stop("Hesap anahtarı bulunamadı veya kilitli.") }
    let key = SymmetricKey(size: .bits256)
    query.removeValue(forKey: kSecReturnData as String)
    query[kSecValueData as String] = key.withUnsafeBytes { Data($0) }
    query[kSecAttrAccessible as String] = kSecAttrAccessibleWhenUnlockedThisDeviceOnly
    guard SecItemAdd(query as CFDictionary, nil) == errSecSuccess else { stop("Hesap kaydedilemedi.") }
    return key
}

func hex<S: Sequence>(_ bytes: S) -> String where S.Element == UInt8 {
    bytes.map { String(format: "%02x", $0) }.joined()
}

func sign(_ key: SymmetricKey, _ text: String) -> String {
    hex(HMAC<SHA256>.authenticationCode(for: Data(text.utf8), using: key))
}

func request(_ action: String, _ proof: String = "") async throws -> [String: Any] {
    var req = URLRequest(url: URL(string: "http://127.0.0.1:8080/api/owner")!, timeoutInterval: 5)
    req.httpMethod = "POST"
    req.setValue("1", forHTTPHeaderField: "X-SleepAware")
    req.setValue("application/x-www-form-urlencoded", forHTTPHeaderField: "Content-Type")
    req.httpBody = Data("action=\(action)&proof=\(proof)".utf8)
    let (data, response) = try await URLSession.shared.data(for: req)
    guard let http = response as? HTTPURLResponse, (200...299).contains(http.statusCode),
          let json = try JSONSerialization.jsonObject(with: data) as? [String: Any] else {
        stop("İstek reddedildi. USB bağlantısını, kart sürümünü ve hesabı kontrol et.")
    }
    return json
}

let args = CommandLine.arguments
guard args.count == 3, !args[1].isEmpty,
      ["claim","read","day","night","auto","clock","sensors","weather","device"].contains(args[2]) else {
    stop("swift tools/Account.swift HESAP claim|read|day|night|auto|clock|sensors|weather|device")
}
do {
    let challenge = try await request("challenge")
    guard let id = challenge["device"] as? String, let nonce = challenge["nonce"] as? String,
          let bound = challenge["bound"] as? Bool,
          [id, nonce].allSatisfy({ $0.count == 32 && $0.allSatisfy(\.isHexDigit) }) else {
        stop("Kart kimliği doğrulanamadı.")
    }
    let pairing = args[2] == "claim"
    guard pairing != bound else { stop(bound ? "Kart zaten eşleşmiş." : "Önce eşleştirme gerekiyor.") }
    let key = accountKey(args[1], create: pairing)
    let secret = sign(key, "device:" + id)
    if pairing {
        let code = hex(SHA256.hash(data: Data(secret.utf8))).prefix(10)
        _ = try await request("claim", secret)
        print("TFT kodu \(code) ile aynıysa 60 saniye içinde 1'e bas. İptal için 2'ye bas.")
        print("Eşleşmeyi aynı hesapla read komutunu çalıştırarak doğrula.")
    } else {
        let action = args[2].uppercased()
        let proof = sign(SymmetricKey(data: Data(secret.utf8)), "sa1:\(id):\(nonce):\(action)")
        let result = try await request(action, proof)
        for field in ["temperature","humidity","lux","page","night","sayfa","mod"] {
            if let value = result[field] { print(field, value) }
        }
    }
} catch { stop("USB hizmetine erişilemedi.") }
