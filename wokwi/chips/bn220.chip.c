// bn220.chip.c - Wokwi model of the Beitian BN-220 GPS (u-blox M8 class) as
// Node C uses it. Wokwi has no GPS part. Built to bn220.chip.wasm; see
// README.md here.
//
// Like the real receiver after power-on it talks NMEA at 9600 baud, once a
// second. It understands the UBX setup Node C sends at every boot:
//   CFG-PRT  (UART1 baud and output protocols): ACK, then switch baud
//   CFG-RATE (measurement period):              ACK, new output rate
//   CFG-MSG  (NAV-PVT on/off):                  ACK
// and any other CFG message gets an ACK. Once NAV-PVT is on it sends one
// UBX-NAV-PVT per period with the values from the sliders.
//
// Sliders (click the chip while the simulation runs):
//   Speed (km/h), Heading (deg), Satellites,
//   Fix: 0 none, 2 = 2D, 3 = 3D
//   Fault: 0 none, 1 silent (stops sending and answering, like a
//          disconnected or dead receiver)
//
// Two UART devices sit on the same pins, one at 9600 and one at 115200
// baud; only the one matching the receiver's current baud is used.
//
// Not modelled: real satellite reception, position changes, the time to the
// first fix after power-on, backup-RAM behaviour, and NMEA content (one
// fixed GGA sentence, enough to show a receiver is there).
#include <wokwi-api.h>  // Wokwi chip API, vendored from wokwi/inverter-chip
#include <stdint.h>

#define SLOW_BAUD 9600u
#define FAST_BAUD 115200u
#define RING_SIZE 1024u
#define CHUNK 64u
#define RX_MAX 64u

// 2026-12-15 12:00:00 UTC, then simulation time.
#define BASE_YEAR 2026
#define BASE_MONTH 12
#define BASE_DAY 15
#define BASE_HOUR 12
// A fixed position (degrees x 1e7).
#define LAT_E7 488346000
#define LON_E7 91520000

typedef struct {
  uart_dev_t uart_slow;
  uart_dev_t uart_fast;
  bool fast;           // current baud is 115200
  bool busy;           // a uart_write is in progress
  bool switch_pending; // change baud once the queued bytes are out
  bool switch_to_fast;
  bool nmea_on;
  bool pvt_on;
  uint32_t rate_ms;
  timer_t timer;
  uint32_t attr_speed;
  uint32_t attr_heading;
  uint32_t attr_sats;
  uint32_t attr_fix;
  uint32_t attr_fault;
  uint8_t ring[RING_SIZE];
  uint32_t head;
  uint32_t tail;
  uint8_t chunk[CHUNK];
  // UBX receive
  uint8_t rx_state;
  uint8_t rx_hdr[4];
  uint8_t rx_hdr_pos;
  uint16_t rx_len;
  uint16_t rx_pos;
  uint8_t rx_payload[RX_MAX];
  uint8_t rx_ck_a;
  uint8_t rx_ck_b;
  uint8_t rx_got_a;
} chip_state_t;

static chip_state_t chip_state;

// --- output queue ---------------------------------------------------------
static uart_dev_t active_uart(chip_state_t *c) { return c->fast ? c->uart_fast : c->uart_slow; }

static void pump(chip_state_t *c) {
  if (c->busy) return;
  uint32_t n = 0;
  while (n < CHUNK && c->tail != c->head) {
    c->chunk[n++] = c->ring[c->tail];
    c->tail = (c->tail + 1u) % RING_SIZE;
  }
  if (n == 0) {
    if (c->switch_pending) {
      c->switch_pending = false;
      c->fast = c->switch_to_fast;
    }
    return;
  }
  // false = the device was still busy: this chunk is lost, like an overrun.
  c->busy = uart_write(active_uart(c), c->chunk, n);
}

static void on_write_done(void *user_data) {
  chip_state_t *c = (chip_state_t *)user_data;
  c->busy = false;
  pump(c);
}

static void enqueue(chip_state_t *c, const uint8_t *data, uint32_t n) {
  for (uint32_t i = 0; i < n; ++i) {
    const uint32_t next = (c->head + 1u) % RING_SIZE;
    if (next == c->tail) break;  // full: drop the rest, like a real overrun
    c->ring[c->head] = data[i];
    c->head = next;
  }
}

static void send_ubx(chip_state_t *c, uint8_t cls, uint8_t id, const uint8_t *payload,
                     uint16_t len) {
  uint8_t hdr[6] = {0xB5, 0x62, cls, id, (uint8_t)len, (uint8_t)(len >> 8)};
  uint8_t a = 0, b = 0;
  for (int i = 2; i < 6; ++i) {
    a = (uint8_t)(a + hdr[i]);
    b = (uint8_t)(b + a);
  }
  for (uint16_t i = 0; i < len; ++i) {
    a = (uint8_t)(a + payload[i]);
    b = (uint8_t)(b + a);
  }
  const uint8_t ck[2] = {a, b};
  enqueue(c, hdr, 6);
  enqueue(c, payload, len);
  enqueue(c, ck, 2);
}

// --- output content ---------------------------------------------------------
static void put32(uint8_t *p, uint32_t v) {
  p[0] = (uint8_t)v;
  p[1] = (uint8_t)(v >> 8);
  p[2] = (uint8_t)(v >> 16);
  p[3] = (uint8_t)(v >> 24);
}

static void send_nav_pvt(chip_state_t *c) {
  uint8_t p[92];
  for (int i = 0; i < 92; ++i) p[i] = 0;
  const uint64_t ms_total = get_sim_nanos() / 1000000u;
  const uint32_t secs = (uint32_t)(ms_total / 1000u);
  const uint32_t ms = (uint32_t)(ms_total % 1000u);
  const uint32_t day_secs = BASE_HOUR * 3600u + secs;  // no day rollover in a simulation run
  put32(&p[0], (uint32_t)((day_secs % 86400u) * 1000u + ms));  // iTOW (approximate)
  p[4] = (uint8_t)(BASE_YEAR & 0xFF);
  p[5] = (uint8_t)(BASE_YEAR >> 8);
  p[6] = BASE_MONTH;
  p[7] = BASE_DAY;
  p[8] = (uint8_t)((day_secs / 3600u) % 24u);
  p[9] = (uint8_t)((day_secs / 60u) % 60u);
  p[10] = (uint8_t)(day_secs % 60u);
  p[11] = 0x07;  // date, time valid, fully resolved
  put32(&p[16], ms * 1000000u);  // nano

  const uint32_t fix = attr_read(c->attr_fix);
  const uint32_t fix_type = fix >= 3 ? 3u : fix == 2 ? 2u : 0u;
  p[20] = (uint8_t)fix_type;
  p[21] = fix_type >= 2 ? 0x01 : 0x00;  // gnssFixOK
  p[23] = (uint8_t)attr_read(c->attr_sats);
  if (fix_type >= 2) {
    put32(&p[24], (uint32_t)LON_E7);
    put32(&p[28], (uint32_t)LAT_E7);
    put32(&p[36], 300000u);  // hMSL 300 m
    put32(&p[40], 2500u);    // hAcc 2.5 m
    const float kph = attr_read_float(c->attr_speed);
    const uint32_t mms = (uint32_t)(kph * 1000.0f / 3.6f + 0.5f);
    put32(&p[60], mms);
    const float deg = attr_read_float(c->attr_heading);
    put32(&p[64], (uint32_t)(int32_t)(deg * 100000.0f));
    put32(&p[68], 300u);  // sAcc 0.3 m/s
  } else {
    put32(&p[40], 4000000000u);
    put32(&p[68], 20000u);
  }
  send_ubx(c, 0x01, 0x07, p, 92);
}

static const char kGga[] = "GPGGA,120000.00,4850.0760,N,00909.1200,E,1,09,0.9,300.0,M,48.0,M,,";

static void send_nmea(chip_state_t *c) {
  uint8_t line[96];
  uint32_t n = 0;
  uint8_t sum = 0;
  line[n++] = '$';
  for (uint32_t i = 0; kGga[i] != '\0'; ++i) {
    line[n++] = (uint8_t)kGga[i];
    sum ^= (uint8_t)kGga[i];
  }
  const char hex[] = "0123456789ABCDEF";
  line[n++] = '*';
  line[n++] = (uint8_t)hex[sum >> 4];
  line[n++] = (uint8_t)hex[sum & 0x0F];
  line[n++] = '\r';
  line[n++] = '\n';
  enqueue(c, line, n);
}

static void on_timer(void *user_data) {
  chip_state_t *c = (chip_state_t *)user_data;
  if (attr_read(c->attr_fault) == 1) return;  // silent
  if (c->nmea_on) send_nmea(c);
  if (c->pvt_on) send_nav_pvt(c);
  pump(c);
}

static void restart_timer(chip_state_t *c) {
  timer_stop(c->timer);
  timer_start(c->timer, c->rate_ms * 1000u, true);
}

// --- UBX commands -----------------------------------------------------------
static void ack(chip_state_t *c, uint8_t cls, uint8_t id) {
  const uint8_t p[2] = {cls, id};
  send_ubx(c, 0x05, 0x01, p, 2);
}

static void handle_ubx(chip_state_t *c) {
  const uint8_t cls = c->rx_hdr[0];
  const uint8_t id = c->rx_hdr[1];
  const uint8_t *p = c->rx_payload;
  if (cls != 0x06) return;  // only CFG is answered
  if (id == 0x00 && c->rx_len == 20 && p[0] == 1) {  // CFG-PRT, UART1
    const uint32_t baud = p[8] | (p[9] << 8) | ((uint32_t)p[10] << 16) | ((uint32_t)p[11] << 24);
    const uint16_t out_proto = (uint16_t)(p[14] | (p[15] << 8));
    ack(c, cls, id);  // sent at the old baud, as the real receiver does
    c->nmea_on = (out_proto & 0x0002) != 0;
    if (baud == FAST_BAUD || baud == SLOW_BAUD) {
      c->switch_pending = true;
      c->switch_to_fast = baud == FAST_BAUD;
    }
  } else if (id == 0x08 && c->rx_len == 6) {  // CFG-RATE
    uint32_t meas = (uint32_t)(p[0] | (p[1] << 8));
    if (meas < 50) meas = 50;
    c->rate_ms = meas;
    ack(c, cls, id);
    restart_timer(c);
  } else if (id == 0x01 && c->rx_len >= 3) {  // CFG-MSG
    if (p[0] == 0x01 && p[1] == 0x07) c->pvt_on = c->rx_len == 3 ? p[2] != 0 : p[3] != 0;
    ack(c, cls, id);
  } else {
    ack(c, cls, id);
  }
  pump(c);
}

static void rx_byte(chip_state_t *c, uint8_t b) {
  switch (c->rx_state) {
    case 0:
      if (b == 0xB5) c->rx_state = 1;
      break;
    case 1:
      c->rx_state = b == 0x62 ? 2 : (b == 0xB5 ? 1 : 0);
      c->rx_hdr_pos = 0;
      break;
    case 2:
      c->rx_hdr[c->rx_hdr_pos++] = b;
      if (c->rx_hdr_pos == 4) {
        c->rx_len = (uint16_t)(c->rx_hdr[2] | (c->rx_hdr[3] << 8));
        c->rx_pos = 0;
        uint8_t a = 0, bb = 0;
        for (int i = 0; i < 4; ++i) {
          a = (uint8_t)(a + c->rx_hdr[i]);
          bb = (uint8_t)(bb + a);
        }
        c->rx_ck_a = a;
        c->rx_ck_b = bb;
        c->rx_state = c->rx_len == 0 ? 4 : 3;
      }
      break;
    case 3:
      if (c->rx_pos < RX_MAX) c->rx_payload[c->rx_pos] = b;
      ++c->rx_pos;
      c->rx_ck_a = (uint8_t)(c->rx_ck_a + b);
      c->rx_ck_b = (uint8_t)(c->rx_ck_b + c->rx_ck_a);
      if (c->rx_pos == c->rx_len) c->rx_state = 4;
      break;
    case 4:
      c->rx_got_a = b;
      c->rx_state = 5;
      break;
    default:
      c->rx_state = 0;
      if (c->rx_got_a == c->rx_ck_a && b == c->rx_ck_b && c->rx_len <= RX_MAX) handle_ubx(c);
      break;
  }
}

static void on_rx_slow(void *user_data, uint8_t b) {
  chip_state_t *c = (chip_state_t *)user_data;
  if (!c->fast && attr_read(c->attr_fault) != 1) rx_byte(c, b);
}

static void on_rx_fast(void *user_data, uint8_t b) {
  chip_state_t *c = (chip_state_t *)user_data;
  if (c->fast && attr_read(c->attr_fault) != 1) rx_byte(c, b);
}

void chip_init(void) {
  chip_state_t *c = &chip_state;
  c->fast = false;
  c->busy = false;
  c->switch_pending = false;
  c->switch_to_fast = false;
  c->nmea_on = true;
  c->pvt_on = false;
  c->rate_ms = 1000;
  c->head = 0;
  c->tail = 0;
  c->rx_state = 0;
  c->attr_speed = attr_init_float("speedKph", 0.0f);
  c->attr_heading = attr_init_float("headingDeg", 90.0f);
  c->attr_sats = attr_init("sats", 9);
  c->attr_fix = attr_init("fix", 3);
  c->attr_fault = attr_init("fault", 0);

  const pin_t rx = pin_init("RX", INPUT);
  const pin_t tx = pin_init("TX", INPUT_PULLUP);
  const uart_config_t slow = {
      .user_data = c,
      .rx = rx,
      .tx = tx,
      .baud_rate = SLOW_BAUD,
      .rx_data = on_rx_slow,
      .write_done = on_write_done,
  };
  const uart_config_t fast = {
      .user_data = c,
      .rx = rx,
      .tx = tx,
      .baud_rate = FAST_BAUD,
      .rx_data = on_rx_fast,
      .write_done = on_write_done,
  };
  c->uart_slow = uart_init(&slow);
  c->uart_fast = uart_init(&fast);

  const timer_config_t timer = {.user_data = c, .callback = on_timer};
  c->timer = timer_init(&timer);
  timer_start(c->timer, c->rate_ms * 1000u, true);
}
