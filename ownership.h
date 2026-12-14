#pragma once
#include <Arduino.h>
#include <Preferences.h>

// Only the USB adapter may initiate enrollment. The device stores a per-board
// credential, never the account's master key.
class Ownership {
  Preferences store;
  String id, pending, nonce;
  uint32_t started = 0, issued = 0;
  bool ready = false, bound = false;
public:
  void begin();
  String challenge();
  bool request(const String &key);
  bool change(const String &action, const String &tag);
  bool removing() const { return pending == "RELEASE"; }
  bool replacing() const { return bound && waiting() && !removing(); }
  bool verify(const String &action, const String &tag);
  void finish(bool accept);
  bool waiting() const { return pending.length() != 0; }
  bool expired() const { return millis() - started >= 60000; }
  String fingerprint() const;
};
