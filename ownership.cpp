#include "ownership.h"
#include <esp_random.h>
#include <psa/crypto.h>

namespace {
String hexString(const uint8_t *bytes, size_t size) {
  const char *digits = "0123456789abcdef";
  String result;
  result.reserve(size * 2);
  for (size_t i = 0; i < size; ++i) {
    result += digits[bytes[i] >> 4];
    result += digits[bytes[i] & 15];
  }
  return result;
}

String randomId() {
  uint8_t bytes[16];
  esp_fill_random(bytes, sizeof(bytes));
  return hexString(bytes, sizeof(bytes));
}

bool validHex(const String &value, size_t size) {
  return value.length() == size && strspn(value.c_str(), "0123456789abcdef") == size;
}
}

void Ownership::begin() {
  if (!store.begin("ownership", false) || psa_crypto_init() != PSA_SUCCESS) return;
  bound = store.isKey("owner");
  if (!store.isKey("id") && !bound) {
    if (store.putString("id", randomId()) != 32) return;
  }
  id = store.getString("id");
  ready = validHex(id, 32);
}

String Ownership::challenge() {
  if (!ready) return "";
  nonce = randomId();
  issued = millis();
  return "{\"device\":\"" + id + "\",\"nonce\":\"" + nonce +
         "\",\"bound\":" + (bound ? "true}" : "false}");
}

String Ownership::fingerprint() const {
  uint8_t digest[32];
  size_t length = 0;
  if (!waiting() || psa_hash_compute(PSA_ALG_SHA_256, (const uint8_t *)pending.c_str(),
      pending.length(), digest, sizeof(digest), &length) != PSA_SUCCESS || length != 32) return "";
  return hexString(digest, 5);
}

bool Ownership::request(const String &key) {
  if (!ready || bound || waiting() || !validHex(key, 64)) return false;
  pending = key;
  started = millis();
  if (fingerprint().isEmpty()) { finish(false); return false; }
  return true;
}

// Authenticate the exact new credential before presenting it on the TFT.
// A transfer replaces the NVS value in one operation, with no unowned interval.
bool Ownership::change(const String &action, const String &tag) {
  if (waiting() || !verify(action, tag)) return false;
  if (action == "RELEASE") pending = action;
  else {
    if (action.length() != 69 || action.substring(0, 5) != "MOVE ") return false;
    String key = action.substring(5, 69);
    if (!validHex(key, 64) || key == store.getString("owner")) return false;
    pending = key;
  }
  started = millis();
  if (fingerprint().isEmpty()) { finish(false); return false; }
  return true;
}

void Ownership::finish(bool accept) {
  if (accept && waiting() && !expired()) {
    if (removing()) {
      if (bound && store.remove("owner")) bound = false;
    } else if (bound || !store.isKey("owner")) {
      if (store.putString("owner", pending) == pending.length()) bound = true;
    }
  }
  pending = "";
  nonce = "";
}

bool Ownership::verify(const String &action, const String &tag) {
  if (!ready || !bound || nonce.isEmpty() || millis() - issued >= 10000) return false;
  const String message = "sa1:" + id + ":" + nonce + ":" + action;
  nonce = ""; // Even a failed attempt consumes the challenge.
  const String secret = store.getString("owner");
  if (!validHex(secret, 64) || !validHex(tag, 64)) return false;
  uint8_t mac[32];
  for (size_t i = 0; i < sizeof(mac); ++i)
    mac[i] = strtoul(tag.substring(2*i, 2*i+2).c_str(), nullptr, 16);
  psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
  psa_set_key_type(&attributes, PSA_KEY_TYPE_HMAC);
  psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_VERIFY_MESSAGE);
  psa_set_key_algorithm(&attributes, PSA_ALG_HMAC(PSA_ALG_SHA_256));
  psa_key_id_t key;
  if (psa_import_key(&attributes, (const uint8_t *)secret.c_str(), secret.length(), &key) != PSA_SUCCESS) return false;
  const auto status = psa_mac_verify(key, PSA_ALG_HMAC(PSA_ALG_SHA_256),
      (const uint8_t *)message.c_str(), message.length(), mac, sizeof(mac));
  psa_destroy_key(key);
  return status == PSA_SUCCESS;
}
