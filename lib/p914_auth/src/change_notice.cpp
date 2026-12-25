#include "change_notice.h"

#include <string.h>

namespace sms {

void ChangeNotice::add(const NumberList& before) {
  for (uint8_t n = 0; n < before.count && n < kMaxNumbers; ++n) {
    uint8_t i = 0;
    while (i < count_ && strncmp(to_[i].number, before.number[n], kNumberCap) != 0) ++i;
    if (i == kCap) continue;
    if (i == count_) {
      memcpy(to_[i].number, before.number[n], kNumberCap);
      to_[i].number[kNumberCap - 1] = '\0';
      ++count_;
    }
    to_[i].tries = 0;
  }
}

bool ChangeNotice::result(uint8_t i, bool sent) {
  if (i >= count_) return false;
  if (!sent && ++to_[i].tries < kMaxTries) return false;
  for (uint8_t k = i; k + 1 < count_; ++k) to_[k] = to_[k + 1];
  to_[--count_] = Recipient();
  return true;
}

}  // namespace sms
