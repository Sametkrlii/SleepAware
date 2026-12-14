// Local provisioning client. Run with swift tools/Account.swift <account> <action>.
import Foundation
import CryptoKit
import Security
import CommonCrypto

func stop(_ text: String) -> Never {
    FileHandle.standardError.write(Data((text + "\n").utf8))
    exit(1)
}

func accountKey(_ account: String, create: Bool, restoring: SymmetricKey? = nil) -> SymmetricKey {
    var query: [String: Any] = [
        kSecClass as String: kSecClassGenericPassword,
        kSecAttrService as String: "SleepAware.local.account.v1",
        kSecAttrAccount as String: account,
        kSecReturnData as String: true
    ]
    var item: CFTypeRef?
    let status = SecItemCopyMatching(query as CFDictionary, &item)
    if status == errSecSuccess, let data = item as? Data, data.count == 32 {
        guard restoring == nil else { stop("Hesap zaten var. Yeni bir ad seç.") }
        return SymmetricKey(data: data)
    }
    guard status == errSecItemNotFound && create else { stop("Hesap anahtarı bulunamadı veya kilitli.") }
    let key = restoring ?? SymmetricKey(size: .bits256)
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

// Version 1: magic + 16 byte salt + AES-GCM (nonce, 32 byte account key, tag).
enum Backup {
    enum Failure: Error { case invalid }
    static let magic = Data("SAK1".utf8)

    static func derive(_ password: String, salt: Data) throws -> SymmetricKey {
        var result = [UInt8](repeating: 0, count: 32)
        let status = salt.withUnsafeBytes { raw in
            CCKeyDerivationPBKDF(CCPBKDFAlgorithm(kCCPBKDF2), password, password.utf8.count,
                raw.bindMemory(to: UInt8.self).baseAddress, salt.count,
                CCPseudoRandomAlgorithm(kCCPRFHmacAlgSHA256), 600_000, &result, 32)
        }
        guard status == kCCSuccess else { throw Failure.invalid }
        return SymmetricKey(data: result)
    }

    static func seal(_ key: SymmetricKey, password: String) throws -> Data {
        let salt = SymmetricKey(size: .bits128).withUnsafeBytes { Data($0) }
        let box = try AES.GCM.seal(key.withUnsafeBytes { Data($0) },
                                   using: derive(password, salt: salt), authenticating: magic)
        guard let bytes = box.combined else { throw Failure.invalid }
        return magic + salt + bytes
    }

    static func open(_ data: Data, password: String) throws -> SymmetricKey {
        guard data.count == 80, data.prefix(4) == magic else { throw Failure.invalid }
        let key = try derive(password, salt: data[4..<20])
        let clear = try AES.GCM.open(AES.GCM.SealedBox(combined: data.dropFirst(20)), using: key, authenticating: magic)
        return SymmetricKey(data: clear)
    }

    static func prompt(_ text: String) -> String {
        var buffer = [CChar](repeating: 0, count: 1024)
        guard readpassphrase(text, &buffer, 1024, RPP_REQUIRE_TTY) != nil else { stop("Terminal gerekli.") }
        return String(cString: buffer)
    }
}

let args = CommandLine.arguments
guard args.count >= 3, !args[1].isEmpty else { stop("swift tools/Account.swift HESAP İŞLEM [DOSYA veya HEDEF]") }
let name = args[1], operation = args[2]
if ["backup", "restore"].contains(operation) {
    guard args.count == 4, args[3].hasSuffix(".sak") else { stop("Bir .sak dosyası belirt.") }
    let url = URL(fileURLWithPath: args[3])
    do {
        if operation == "backup" {
            let master = accountKey(name, create: false)
            let password = Backup.prompt("Yedek parolası (en az 16 karakter): ")
            guard password.count >= 16, password == Backup.prompt("Parolayı tekrarla: ") else {
                stop("Parolalar farklı veya çok kısa.")
            }
            let bytes = try Backup.seal(master, password: password)
            umask(0o077)
            try bytes.write(to: url, options: .withoutOverwriting)
            guard try Backup.open(Data(contentsOf: url), password: password) == master else { stop("Yedek doğrulanamadı.") }
            print("Şifreli yedek doğrulandı. Parolayı dosyadan ayrı sakla.")
        } else {
            let key = try Backup.open(Data(contentsOf: url), password: Backup.prompt("Yedek parolası: "))
            _ = accountKey(name, create: true, restoring: key)
            print("Hesap Anahtar Zinciri’ne eklendi. Kartı read ile doğrula.")
        }
        exit(0)
    } catch { stop("Yedek işlemi başarısız. Dosya yolunu ve parolayı kontrol et. Var olan dosyanın üzerine yazılmaz.") }
}

guard ["claim","read","day","night","auto","clock","sensors","weather","device","release","transfer"].contains(operation),
      args.count == (operation == "transfer" ? 4 : 3) else { stop("Geçersiz işlem veya eksik hedef.") }

func challenge() async throws -> (String, String, Bool) {
    let result = try await request("challenge")
    guard let id = result["device"] as? String, let nonce = result["nonce"] as? String,
          let bound = result["bound"] as? Bool,
          [id, nonce].allSatisfy({ $0.count == 32 && $0.allSatisfy(\.isHexDigit) }) else {
        stop("Kart kimliği doğrulanamadı.")
    }
    return (id, nonce, bound)
}

func authenticated(_ action: String, _ id: String, _ secret: String) async throws -> [String: Any] {
    let (device, nonce, bound) = try await challenge()
    guard id == device, bound else { stop("Bağlı kart değişti veya eşleşme yok.") }
    let proof = sign(SymmetricKey(data: Data(secret.utf8)), "sa1:\(id):\(nonce):\(action)")
    return try await request(action, proof)
}

do {
    let (id, _, bound) = try await challenge()
    let pairing = operation == "claim"
    guard pairing != bound else { stop(bound ? "Kart zaten eşleşmiş." : "Önce eşleştirme gerekiyor.") }
    let secret = sign(accountKey(name, create: pairing), "device:" + id)
    var expected = secret
    switch operation {
    case "claim":
        _ = try await request("claim", secret)
    case "release":
        _ = try await authenticated("RELEASE", id, secret)
    case "transfer":
        guard !args[3].isEmpty && args[3] != name else { stop("Farklı bir hesap seç.") }
        _ = try await authenticated("READ", id, secret)
        expected = sign(accountKey(args[3], create: true), "device:" + id)
        guard expected != secret else { stop("İki hesap aynı anahtarı kullanıyor.") }
        _ = try await authenticated("MOVE " + expected, id, secret)
    default:
        let result = try await authenticated(operation.uppercased(), id, secret)
        for field in ["temperature","humidity","lux","page","night","sayfa","mod"] {
            if let value = result[field] { print(field, value) }
        }
        exit(0)
    }
    let code = hex(SHA256.hash(data: Data((operation == "release" ? "RELEASE" : expected).utf8))).prefix(10)
    print("TFT işlemi ve kodu \(code) ile eşleşiyorsa 60 saniye içinde 1'e bas. İptal için 2'ye bas.")
    fflush(stdout)
} catch { stop("USB hizmetine erişilemedi.") }
