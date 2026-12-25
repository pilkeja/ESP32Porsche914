#include "gps.h"

namespace gps {

namespace {

uint16_t getU16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
uint32_t getU32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}
int32_t getI32(const uint8_t* p) { return static_cast<int32_t>(getU32(p)); }
void putU16(uint8_t* p, uint16_t v) {
  p[0] = static_cast<uint8_t>(v);
  p[1] = static_cast<uint8_t>(v >> 8);
}
void putU32(uint8_t* p, uint32_t v) {
  for (int i = 0; i < 4; ++i) p[i] = static_cast<uint8_t>(v >> (8 * i));
}

int hexValue(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

constexpr uint16_t kNa16 = 0xFFFF;

}  // namespace

// ---------------------------------------------------------------------------
// Framing
// ---------------------------------------------------------------------------
void checksum(const uint8_t* data, size_t len, uint8_t& ck_a, uint8_t& ck_b) {
  uint8_t a = 0;
  uint8_t b = 0;
  for (size_t i = 0; i < len; ++i) {
    a = static_cast<uint8_t>(a + data[i]);
    b = static_cast<uint8_t>(b + a);
  }
  ck_a = a;
  ck_b = b;
}

size_t buildFrame(uint8_t cls, uint8_t id, const uint8_t* payload, uint16_t len, uint8_t* out,
                  size_t cap) {
  const size_t total = kFrameOverhead + len;
  if (out == nullptr || cap < total) return 0;
  out[0] = kSync1;
  out[1] = kSync2;
  out[2] = cls;
  out[3] = id;
  putU16(&out[4], len);
  for (uint16_t i = 0; i < len; ++i) out[6 + i] = payload[i];
  checksum(&out[2], 4u + len, out[6 + len], out[7 + len]);
  return total;
}

size_t buildCfgPrtUart(uint32_t baud, uint8_t* out, size_t cap) {
  uint8_t p[20] = {};
  p[0] = 1;                      // port: UART1 (the BN-220's only UART)
  putU32(&p[4], 0x000008D0u);    // 8 data bits, no parity, 1 stop bit
  putU32(&p[8], baud);
  putU16(&p[12], 0x0003);        // in: UBX + NMEA
  putU16(&p[14], 0x0001);        // out: UBX only
  return buildFrame(kClassCfg, kIdCfgPrt, p, sizeof(p), out, cap);
}

size_t buildCfgRate(uint16_t meas_ms, uint8_t* out, size_t cap) {
  uint8_t p[6] = {};
  putU16(&p[0], meas_ms);
  putU16(&p[2], 1);  // one navigation solution per measurement
  putU16(&p[4], 0);  // UTC time
  return buildFrame(kClassCfg, kIdCfgRate, p, sizeof(p), out, cap);
}

size_t buildCfgMsg(uint8_t cls, uint8_t id, uint8_t rate, uint8_t* out, size_t cap) {
  const uint8_t p[3] = {cls, id, rate};
  return buildFrame(kClassCfg, kIdCfgMsg, p, sizeof(p), out, cap);
}

// ---------------------------------------------------------------------------
// NAV-PVT
// ---------------------------------------------------------------------------
bool decodeNavPvt(const uint8_t* b, uint16_t len, NavPvt& out) {
  if (b == nullptr || len != kNavPvtLen) return false;
  out.itow_ms = getU32(&b[0]);
  out.year = getU16(&b[4]);
  out.month = b[6];
  out.day = b[7];
  out.hour = b[8];
  out.minute = b[9];
  out.second = b[10];
  out.valid = b[11];
  out.nano = getI32(&b[16]);
  out.fix_type = b[20];
  out.flags = b[21];
  out.num_sv = b[23];
  out.lon_e7 = getI32(&b[24]);
  out.lat_e7 = getI32(&b[28]);
  out.h_msl_mm = getI32(&b[36]);
  out.h_acc_mm = getU32(&b[40]);
  out.g_speed_mms = getI32(&b[60]);
  out.head_mot_e5 = getI32(&b[64]);
  out.s_acc_mms = getU32(&b[68]);
  return true;
}

// ---------------------------------------------------------------------------
// Parser
// ---------------------------------------------------------------------------
Event Parser::feed(uint8_t byte) {
  switch (state_) {
    case State::kIdle:
      if (byte == kSync1) {
        state_ = State::kSync2;
      } else if (byte == '$') {
        nmea_len_ = 0;
        nmea_[nmea_len_++] = '$';
        state_ = State::kNmea;
      }
      return Event::kNone;

    case State::kSync2:
      if (byte == kSync2) {
        header_pos_ = 0;
        state_ = State::kHeader;
      } else {
        state_ = (byte == kSync1) ? State::kSync2 : State::kIdle;
      }
      return Event::kNone;

    case State::kHeader:
      header_[header_pos_++] = byte;
      if (header_pos_ == 4) {
        len_ = getU16(&header_[2]);
        if (len_ > kMaxSkipLen) {
          state_ = State::kIdle;
          return Event::kNone;
        }
        pos_ = 0;
        checksum(header_, 4, ck_a_, ck_b_);
        state_ = (len_ == 0) ? State::kCkA : State::kPayload;
      }
      return Event::kNone;

    case State::kPayload:
      if (pos_ < kMaxPayload) payload_[pos_] = byte;
      ++pos_;
      ck_a_ = static_cast<uint8_t>(ck_a_ + byte);
      ck_b_ = static_cast<uint8_t>(ck_b_ + ck_a_);
      if (pos_ == len_) state_ = State::kCkA;
      return Event::kNone;

    case State::kCkA:
      rx_ck_a_ = byte;
      state_ = State::kCkB;
      return Event::kNone;

    case State::kCkB:
      state_ = State::kIdle;
      if (rx_ck_a_ != ck_a_ || byte != ck_b_) {
        ++checksum_errors_;
        return Event::kNone;
      }
      ++frames_ok_;
      return finishUbx();

    case State::kNmea:
      if (byte == '\n' || byte == '\r') {
        state_ = State::kIdle;
        return finishNmea();
      }
      if (byte == kSync1) {  // binary data: this was not a sentence
        state_ = State::kSync2;
        return Event::kNone;
      }
      if (byte < 0x20 || byte > 0x7E) {
        state_ = State::kIdle;
        return Event::kNone;
      }
      if (byte == '$' || nmea_len_ >= sizeof(nmea_) - 1) {
        // Restart on a new sentence; drop an over-long one.
        nmea_len_ = 0;
        if (byte == '$') {
          nmea_[nmea_len_++] = '$';
        } else {
          state_ = State::kIdle;
        }
        return Event::kNone;
      }
      nmea_[nmea_len_++] = static_cast<char>(byte);
      return Event::kNone;
  }
  state_ = State::kIdle;
  return Event::kNone;
}

Event Parser::finishUbx() {
  const uint8_t cls = header_[0];
  const uint8_t id = header_[1];
  if (cls == kClassNav && id == kIdNavPvt && len_ == kNavPvtLen) {
    decodeNavPvt(payload_, len_, pvt_);
    return Event::kNavPvt;
  }
  if (cls == kClassAck && len_ == 2 && (id == kIdAckAck || id == kIdAckNak)) {
    ack_cls_ = payload_[0];
    ack_id_ = payload_[1];
    return id == kIdAckAck ? Event::kAck : Event::kNak;
  }
  return Event::kOtherUbx;
}

Event Parser::finishNmea() {
  // "$GPRMC,...*hh": XOR of everything between '$' and '*'.
  nmea_[nmea_len_] = '\0';
  if (nmea_len_ < 9) return Event::kNone;
  uint8_t sum = 0;
  uint8_t i = 1;
  for (; i < nmea_len_ && nmea_[i] != '*'; ++i) sum = static_cast<uint8_t>(sum ^ nmea_[i]);
  if (i + 2u >= nmea_len_) return Event::kNone;  // need two hex digits after the star
  const int hi = hexValue(nmea_[i + 1]);
  const int lo = hexValue(nmea_[i + 2]);
  if (hi < 0 || lo < 0) return Event::kNone;
  if (static_cast<uint8_t>((hi << 4) | lo) != sum) {
    ++checksum_errors_;
    return Event::kNone;
  }
  return Event::kNmea;
}

// ---------------------------------------------------------------------------
// Conversions
// ---------------------------------------------------------------------------
uint8_t canFixType(const NavPvt& p) {
  if ((p.flags & kFlagGnssFixOk) == 0) return 0;
  switch (p.fix_type) {
    case 2: return 2;
    case 3:
    case 4: return 3;
    default: return 0;
  }
}

bool hasFix(const NavPvt& p) { return canFixType(p) >= 2; }

uint16_t speedKphX10(const NavPvt& p) {
  if (!hasFix(p)) return kNa16;
  const int64_t mms = p.g_speed_mms < 0 ? 0 : p.g_speed_mms;
  // mm/s x 3.6 / 1000 = km/h; x10 -> x 36 / 1000, rounded.
  const int64_t v = (mms * 36 + 500) / 1000;
  return v >= kNa16 ? static_cast<uint16_t>(kNa16 - 1) : static_cast<uint16_t>(v);
}

uint16_t headingX10(const NavPvt& p) {
  if (!hasFix(p)) return kNa16;
  int64_t h = static_cast<int64_t>(p.head_mot_e5) % 36000000;  // 1e-5 deg, 0..360
  if (h < 0) h += 36000000;
  return static_cast<uint16_t>(((h + 5000) / 10000) % 3600);  // 0.1 deg, rounded
}

bool timeValid(const NavPvt& p) {
  constexpr uint8_t kAll = valid::kDate | valid::kTime | valid::kFullyResolved;
  return (p.valid & kAll) == kAll && p.year >= 2020 && p.month >= 1 && p.month <= 12 &&
         p.day >= 1 && p.day <= 31 && p.hour < 24 && p.minute < 60 && p.second <= 60;
}

int64_t daysFromCivil(int32_t y, uint32_t m, uint32_t d) {
  // Howard Hinnant's algorithm.
  y -= m <= 2 ? 1 : 0;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const uint32_t yoe = static_cast<uint32_t>(y - era * 400);
  const uint32_t doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
  const uint32_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

namespace {
// Whole seconds and milliseconds, with a negative `nano` borrowed from the
// second (u-blox reports e.g. 12:00:00 and nano = -2 ms for 11:59:59.998).
void splitTime(const NavPvt& p, int64_t& secs, int32_t& ms) {
  secs = daysFromCivil(p.year, p.month, p.day) * 86400 + p.hour * 3600 + p.minute * 60 + p.second;
  int64_t ns = p.nano;
  while (ns < 0) {
    ns += 1000000000;
    --secs;
  }
  while (ns >= 1000000000) {
    ns -= 1000000000;
    ++secs;
  }
  ms = static_cast<int32_t>(ns / 1000000);
}
}  // namespace

uint32_t unixSeconds(const NavPvt& p) {
  int64_t secs = 0;
  int32_t ms = 0;
  splitTime(p, secs, ms);
  return secs < 0 ? 0u : static_cast<uint32_t>(secs);
}

uint16_t milliseconds(const NavPvt& p) {
  int64_t secs = 0;
  int32_t ms = 0;
  splitTime(p, secs, ms);
  return static_cast<uint16_t>(ms);
}

bool speedTrusted(const NavPvt& p, uint32_t age_ms, uint32_t max_age_ms, uint32_t max_s_acc_mms) {
  return hasFix(p) && age_ms <= max_age_ms && p.s_acc_mms < max_s_acc_mms;
}

// ---------------------------------------------------------------------------
// Link
// ---------------------------------------------------------------------------
const char* linkStateName(LinkState s) {
  switch (s) {
    case LinkState::kProbeFast: return "probe-115200";
    case LinkState::kProbeSlow: return "probe-9600";
    case LinkState::kSwitchBaud: return "switch-baud";
    case LinkState::kConfigure: return "configure";
    case LinkState::kRunning: return "running";
    case LinkState::kNoGps: return "no-gps";
    case LinkState::kSetupFailed: return "setup-failed";
  }
  return "?";
}

uint8_t Link::ackIdFor(SetupStep step) {
  switch (step) {
    case SetupStep::kCfgPrt: return kIdCfgPrt;
    case SetupStep::kCfgRate: return kIdCfgRate;
    case SetupStep::kCfgMsgPvt: return kIdCfgMsg;
    case SetupStep::kNone: break;
  }
  return 0xFF;
}

size_t Link::buildStep(SetupStep step, uint8_t* out, size_t cap) const {
  switch (step) {
    case SetupStep::kCfgPrt: return buildCfgPrtUart(cfg_.fast_baud, out, cap);
    case SetupStep::kCfgRate: return buildCfgRate(cfg_.rate_ms, out, cap);
    case SetupStep::kCfgMsgPvt: return buildCfgMsg(kClassNav, kIdNavPvt, 1, out, cap);
    case SetupStep::kNone: break;
  }
  return 0;
}

Action Link::enterProbeFast(uint32_t now_ms) {
  state_ = LinkState::kProbeFast;
  deadline_ms_ = now_ms + cfg_.probe_fast_ms;
  Action a;
  if (baud_ != cfg_.fast_baud) a.baud = cfg_.fast_baud;
  baud_ = cfg_.fast_baud;
  return a;
}

Action Link::sendStep(SetupStep step, uint32_t now_ms, uint32_t baud) {
  state_ = LinkState::kConfigure;
  if (step != step_) try_ = 0;
  step_ = step;
  ++try_;
  deadline_ms_ = now_ms + cfg_.ack_timeout_ms;
  Action a;
  a.baud = baud;
  a.send = step;
  return a;
}

Action Link::start(uint32_t now_ms) {
  round_ = 0;
  baud_ = 0;
  return enterProbeFast(now_ms);
}

Action Link::onEvent(Event e, uint8_t ack_cls, uint8_t ack_id, uint32_t now_ms) {
  // Any valid UBX frame or NMEA sentence means a receiver is there.
  if (e == Event::kNone) return Action();
  switch (state_) {
    case LinkState::kProbeFast:
      step_ = SetupStep::kNone;
      return sendStep(SetupStep::kCfgPrt, now_ms, 0);
    case LinkState::kProbeSlow: {
        // Tell the receiver to move to 115200, give the message time to go
        // out at 9600, then follow it (its ACK is lost in the switch).
        state_ = LinkState::kSwitchBaud;
        deadline_ms_ = now_ms + cfg_.baud_switch_ms;
        step_ = SetupStep::kNone;
        Action a;
        a.send = SetupStep::kCfgPrt;
        return a;
      }
    case LinkState::kConfigure:
      if ((e == Event::kAck || e == Event::kNak) && ack_cls == kClassCfg &&
          ack_id == ackIdFor(step_)) {
        if (e == Event::kNak) {
          if (try_ >= cfg_.tries) {
            state_ = LinkState::kSetupFailed;
            deadline_ms_ = now_ms + cfg_.retry_after_ms;
            return Action();
          }
          return sendStep(step_, now_ms, 0);
        }
        if (step_ == SetupStep::kCfgPrt) return sendStep(SetupStep::kCfgRate, now_ms, 0);
        if (step_ == SetupStep::kCfgRate) return sendStep(SetupStep::kCfgMsgPvt, now_ms, 0);
        state_ = LinkState::kRunning;
        step_ = SetupStep::kNone;
        round_ = 0;
        ++setups_;
        last_pvt_ms_ = now_ms;
      }
      break;
    case LinkState::kRunning:
      if (e == Event::kNavPvt) last_pvt_ms_ = now_ms;
      break;
    case LinkState::kSwitchBaud:
    case LinkState::kNoGps:
    case LinkState::kSetupFailed:
      break;
  }
  return Action();
}

Action Link::tick(uint32_t now_ms) {
  switch (state_) {
    case LinkState::kProbeFast:
      if (due(now_ms, deadline_ms_)) {
        state_ = LinkState::kProbeSlow;
        deadline_ms_ = now_ms + cfg_.probe_slow_ms;
        baud_ = cfg_.slow_baud;
        Action a;
        a.baud = cfg_.slow_baud;
        return a;
      }
      break;
    case LinkState::kProbeSlow:
      if (due(now_ms, deadline_ms_)) {
        if (++round_ >= cfg_.probe_rounds) {
          state_ = LinkState::kNoGps;
          deadline_ms_ = now_ms + cfg_.retry_after_ms;
          return Action();
        }
        return enterProbeFast(now_ms);
      }
      break;
    case LinkState::kSwitchBaud:
      if (due(now_ms, deadline_ms_)) {
        baud_ = cfg_.fast_baud;
        // Send CFG-PRT again at the new rate: its ACK confirms the switch.
        return sendStep(SetupStep::kCfgPrt, now_ms, cfg_.fast_baud);
      }
      break;
    case LinkState::kConfigure:
      if (due(now_ms, deadline_ms_)) {
        if (try_ >= cfg_.tries) {
          state_ = LinkState::kSetupFailed;
          deadline_ms_ = now_ms + cfg_.retry_after_ms;
          return Action();
        }
        return sendStep(step_, now_ms, 0);
      }
      break;
    case LinkState::kRunning:
      if (static_cast<uint32_t>(now_ms - last_pvt_ms_) > cfg_.lost_after_ms) {
        ++losses_;
        round_ = 0;
        return enterProbeFast(now_ms);
      }
      break;
    case LinkState::kNoGps:
    case LinkState::kSetupFailed:
      if (due(now_ms, deadline_ms_)) {
        round_ = 0;
        return enterProbeFast(now_ms);
      }
      break;
  }
  return Action();
}

}  // namespace gps
