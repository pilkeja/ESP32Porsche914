// change_notice.h - Who still has to be told that the passphrase or the
// allowed numbers were changed over USB (docs/node_c.md "Modem and texting").
//
// It keeps its own copy of the numbers that were allowed before the change,
// so the notice goes to them whatever the list says now. Changes made before
// the notice could be sent add their numbers; the earliest ones are kept.
//
// No Arduino or ESP-IDF headers: built and unit tested on the native platform.
#pragma once

#include <stdint.h>

#include "sms_gate.h"

namespace sms {

class ChangeNotice {
 public:
  static constexpr uint8_t kCap = 2 * kMaxNumbers;
  static constexpr uint8_t kMaxTries = 5;  // per number, so a dead one gives up

  // A change was made; `before` is the list as it was before it.
  void add(const NumberList& before);

  uint8_t count() const { return count_; }
  const char* number(uint8_t i) const { return i < count_ ? to_[i].number : ""; }
  // The result of texting number(i). Returns true when that number is done
  // with (sent, or out of tries) and the ones after it moved down by one.
  bool result(uint8_t i, bool sent);

 private:
  struct Recipient {
    char number[kNumberCap] = {};
    uint8_t tries = 0;
  };
  Recipient to_[kCap];
  uint8_t count_ = 0;
};

}  // namespace sms
