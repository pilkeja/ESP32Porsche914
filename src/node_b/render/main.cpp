// node_b_render - draws every Node B dash screen to a PNG on a PC.
//
// Wokwi cannot simulate the Waveshare 2.8C dash board, so CI runs this to
// show what the screens look like on every pull request. It builds the real
// screens (lib/p914_dash_ui) on an LVGL display that lives in memory, feeds
// them made-up car data through the real CAN decode, alert and view code
// (the native test bench in test/node_b_dash_bench.h), and saves one PNG per
// screen and state, plus a contact sheet of them all.
//
// Build and run (CI job "Dash screens", or locally with a C compiler):
//   pio run -e node_b_render
//   .pio/build/node_b_render/program docs/screens
//
// With --touch it draws nothing and instead taps, holds, swipes and drags on
// the screens and checks what happens (touch_test.cpp).
//
// Not firmware: env:node_b_render is native only and never runs on a board.
#include <lvgl.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <p914_dash.h>
#include <p914_dash_ui.h>

#include "node_b_dash_bench.h"
#include "touch_test.h"

// LVGL ships lodepng (decoder and encoder); only its PNG decoder is public.
#define LODEPNG_NO_COMPILE_CPP
#include <src/libs/lodepng/lodepng.h>

namespace {

constexpr int kSize = dash_ui::kScreenSize;

alignas(64) uint8_t g_draw_buf[kSize * kSize * 2];
uint16_t g_frame[kSize * kSize];
uint32_t g_tick_ms = 0;

uint32_t tick() { return g_tick_ms; }

void flush(lv_display_t* disp, const lv_area_t* area, uint8_t* px_map) {
  const int32_t w = lv_area_get_width(area);
  for (int32_t y = area->y1; y <= area->y2; ++y) {
    std::memcpy(&g_frame[y * kSize + area->x1],
                px_map + static_cast<size_t>((y - area->y1) * w) * 2, static_cast<size_t>(w) * 2);
  }
  lv_display_flush_ready(disp);
}

// RGB565 frame to RGBA, with the round panel's edge: outside the circle is
// transparent, with a one-pixel soft edge.
std::vector<uint8_t> toRgba() {
  std::vector<uint8_t> out(static_cast<size_t>(kSize) * kSize * 4);
  const float c = kSize / 2.0f;
  for (int y = 0; y < kSize; ++y) {
    for (int x = 0; x < kSize; ++x) {
      const uint16_t p = g_frame[y * kSize + x];
      uint8_t* o = &out[(static_cast<size_t>(y) * kSize + x) * 4];
      const uint8_t r = static_cast<uint8_t>((p >> 11) & 0x1F);
      const uint8_t g = static_cast<uint8_t>((p >> 5) & 0x3F);
      const uint8_t b = static_cast<uint8_t>(p & 0x1F);
      o[0] = static_cast<uint8_t>((r << 3) | (r >> 2));
      o[1] = static_cast<uint8_t>((g << 2) | (g >> 4));
      o[2] = static_cast<uint8_t>((b << 3) | (b >> 2));
      const float d = std::hypot(x + 0.5f - c, y + 0.5f - c);
      const float a = c - d + 0.5f;
      o[3] = static_cast<uint8_t>(a >= 1.0f ? 255 : (a <= 0.0f ? 0 : a * 255.0f));
    }
  }
  return out;
}

bool savePng(const std::string& path, const std::vector<uint8_t>& rgba, unsigned w, unsigned h) {
  unsigned char* png = nullptr;
  size_t size = 0;
  if (lodepng_encode_memory(&png, &size, rgba.data(), w, h, LCT_RGBA, 8) != 0) return false;
  FILE* f = std::fopen(path.c_str(), "wb");
  const bool ok = f != nullptr && std::fwrite(png, 1, size, f) == size;
  if (f != nullptr) std::fclose(f);
  lv_free(png);
  return ok;
}

struct Shot {
  std::string name;
  std::string caption;
  std::vector<uint8_t> rgba;
};

std::vector<Shot> g_shots;
std::string g_out_dir = ".";
lv_display_t* g_disp = nullptr;
dash_ui::DashUi g_ui;

void capture(const char* name, const char* caption) {
  lv_obj_invalidate(lv_display_get_screen_active(g_disp));
  lv_obj_invalidate(lv_display_get_layer_top(g_disp));
  g_tick_ms += 40;
  lv_timer_handler();
  lv_refr_now(g_disp);
  Shot s{name, caption, toRgba()};
  const std::string path = g_out_dir + "/" + name + ".png";
  if (!savePng(path, s.rgba, kSize, kSize)) {
    std::fprintf(stderr, "cannot write %s\n", path.c_str());
    std::exit(1);
  }
  std::printf("  %-22s %s\n", (std::string(name) + ".png").c_str(), caption);
  g_shots.push_back(std::move(s));
}

// --- Made-up car data ------------------------------------------------------

constexpr uint8_t kAllNodes = bench::kEngineOnly | (1u << p914::kNodeSecurity) |
                              (1u << p914::kNodeGps) | (1u << p914::kNodeKnock);

// A healthy car cruising, every sensor fitted, security armed.
void cruise(bench::Car& c) {
  c.rpm = 3250;
  c.tps = 34.0f;
  c.map_kpa = 72.0f;
  c.oil_psi = 52.0f;
  c.fuel_psi = 2.7f;
  c.afr = 13.4f;
  c.cht1 = 188;
  c.cht2 = 196;
  c.egt = 705;
  c.egt2 = 668;
  c.trans_temp_c = 88.0f;
  c.batt_v = 14.2f;
  c.fuel_pct = 72.0f;
  c.oil_temp_c = 98.0f;
  c.feed_v = 14.0f;
  c.feed_a = 1.4f;
  c.feed_v_state = bench::kOk;
  c.feed_a_state = bench::kOk;
  c.gps_node_on = true;
  c.sec_node_on = true;
  c.cell_signal = 17;
  c.speed_kph_x10 = 998;  // 62 MPH
  c.sats = 11;
  c.fix_type = 3;
  c.knock_node_on = true;
  c.ratio1_x10 = 11;
  c.ratio2_x10 = 9;
}

struct Rig {
  explicit Rig(uint8_t fitted = kAllNodes) : b(fitted) {}

  // Run the car for `ms`, updating knock bars and peaks like the UI task.
  void run(uint32_t ms) {
    const int64_t end = b.now_us + static_cast<int64_t>(ms) * 1000;
    while (b.now_us < end) {
      b.run(50);
      knock.update(b.store, b.now_us);
      knock_peaks.update(b.store, b.now_us);
      peaks.update(b.store, b.now_us);
      can.rx_frames += 9;
    }
    can.tx_frames = static_cast<uint32_t>(b.now_us / 1000000);
  }

  dash::DashView view(dash::HomeBig big = dash::HomeBig::kRpm) {
    dash::ViewSources src;
    src.store = &b.store;
    src.alerts = &b.alerts;
    src.knock = &knock;
    src.knock_peaks = &knock_peaks;
    src.peaks = &peaks;
    src.settings.home_big = big;
    src.can = can;
    dash::DashView v;
    dash::buildView(src, b.now_us, v);
    // Show the flashing ring in its lit phase.
    if (v.alert.ring != dash::Ring::kNone) v.alert.ring_lit = true;
    return v;
  }

  bench::Bench b;
  dash::KnockBars knock;
  dash::KnockPeaks knock_peaks;
  dash::Peaks peaks;
  dash::CanCounters can;
};

void show(dash_ui::Screen s, const dash::DashView& v) {
  g_ui.show(s);
  g_ui.update(v);
}

// --- The shots -------------------------------------------------------------

void renderAll() {
  using dash_ui::Screen;

  g_ui.showSplash("FIRMWARE 0.1.0");
  capture("00_splash", "Startup picture, 3 s (placeholder here; the local Porsche picture on James's build)");
  g_ui.hideSplash();

  {  // Startup check: a few sensors not fitted yet, knock banks waiting, one node missing.
    Rig r;
    cruise(r.b.car);
    r.run(3000);
    dash::DashView v = r.view();
    v.node[p914::kNodeChassis].fitted = false;
    v.sig_state[static_cast<size_t>(dash::Sig::kEgt1)] = p914::SignalState::kNotFitted;
    v.sig_state[static_cast<size_t>(dash::Sig::kCht2)] = p914::SignalState::kNotFitted;
    v.sig_state[static_cast<size_t>(dash::Sig::kFuelPress)] = p914::SignalState::kFault;
    v.sig_state[static_cast<size_t>(dash::Sig::kKnock1)] = p914::SignalState::kStale;
    v.sig_state[static_cast<size_t>(dash::Sig::kKnock2)] = p914::SignalState::kStale;
    show(Screen::kStartup, v);
    g_ui.startupPress();  // stop the automatic run so each page stays put
    for (int pg = 0; pg < g_ui.startupPages(); ++pg) {
      g_ui.showStartupPage(pg);
      char name[32];
      std::snprintf(name, sizeof(name), "00_startup_check_%d", pg + 1);
      capture(name, "Startup check (list pages)");
    }
  }

  {  // Just switched on: nothing from the engine node yet.
    Rig r;
    r.b.car.engine_node_on = false;
    r.run(1000);
    show(Screen::kHome, r.view());
    capture("01_home_waiting", "Home at key-on: waiting for the engine node");
  }

  Rig cruising;
  cruise(cruising.b.car);
  // A short drive so the peaks have something in them.
  cruising.b.car.rpm = 5850;
  cruising.b.car.cht2 = 214;
  cruising.b.car.egt = 790;
  cruising.b.car.oil_temp_c = 104.0f;
  cruising.b.car.ratio1_x10 = 17;
  cruising.b.car.events1 = 2;
  cruising.run(2000);
  cruise(cruising.b.car);
  cruising.run(3000);

  show(Screen::kHome, cruising.view());
  capture("02_home_rpm", "Home: RPM fan, MPH in the red ring, fuel, oil, CHT, battery");
  show(Screen::kCritical, cruising.view());
  capture("04_critical", "Critical: all normal");

  {  // Oil temperature high (warning): amber tile and banner.
    Rig r;
    cruise(r.b.car);
    r.b.car.oil_temp_c = 113.0f;  // 235 F
    r.run(6000);
    show(Screen::kCritical, r.view());
    capture("05_critical_warning", "Critical: oil temp warning (amber tile and banner)");
  }

  {  // Fuel pressure sensor fault and both EGTs not fitted.
    Rig r;
    cruise(r.b.car);
    r.b.car.fuel_state = bench::kFault;
    r.b.car.egt_state = bench::kNf;
    r.b.car.egt2_state = bench::kNf;
    r.run(3000);
    show(Screen::kCritical, r.view());
    capture("06_critical_fault", "Critical: fuel pressure in fault, EGT not fitted (tiles reflow)");
  }

  {  // Engine tuning under load, a little knock on cylinders 1-2.
    Rig r;
    cruise(r.b.car);
    r.b.car.rpm = 4200;
    r.b.car.tps = 82.0f;
    r.b.car.map_kpa = 92.0f;
    r.b.car.afr = 13.2f;
    r.b.car.ratio1_x10 = 16;
    r.b.car.ratio2_x10 = 10;
    r.run(3000);
    show(Screen::kTuning, r.view());
    capture("07_tuning", "Engine tuning: air/fuel, manifold pressure, throttle");
  }

  show(Screen::kPeaks, cruising.view());
  capture("08_peaks", "Peaks: knock by cylinder pair and engine peaks (hold 2 s to reset)");
  show(Screen::kDiagnostics, cruising.view());
  capture("09_diagnostics", "Diagnostics: nodes, security, faults, GPS, node supply, CAN");

  {
    Rig r;
    cruise(r.b.car);
    r.b.car.rpm = 0;
    r.b.car.stopped_bit = true;
    r.b.car.speed_kph_x10 = 0;
    r.b.car.egt_state = bench::kNf;
    r.run(2000);
    dash_ui::SensorSetup s;
    s.installed = (0x0FFFu | (1u << p914::sensor_channel::kTransTemp) |
                   (1u << p914::sensor_channel::kEgt2)) &
                  ~(1u << p914::sensor_channel::kEgt1);
    s.fitted_nodes = kAllNodes;
    g_ui.setSensorsKnown(true);
    g_ui.setSensorSetup(s);
    show(Screen::kSensors, r.view());
    capture("10_settings_sensors", "Settings > Sensors: installed switches and fitted nodes");
    g_ui.setSensorStatus(dash_ui::SaveStatus::kNoAnswer);  // the longest message
    capture("20_sensors_no_answer", "Settings > Sensors: the engine node did not answer a save");
  }

  {  // Settings: screen and shift light brightness.
    Rig r;
    cruise(r.b.car);
    r.b.car.rpm = 0;
    r.b.car.stopped_bit = true;
    r.b.car.speed_kph_x10 = 0;
    r.run(2000);
    dash::LightSettings lights;
    lights.brightness_pct = 70;
    lights.screen_pct = 60;
    g_ui.setLights(lights);
    show(Screen::kSettings, r.view());
    capture("15_settings", "Settings: screen and shift light brightness (opened from Diagnostics, stopped only)");
  }

  {  // Settings > Fuel: the blend written into the logs (75 % of 93 + 25 % of 110).
    Rig r;
    cruise(r.b.car);
    r.b.car.rpm = 0;
    r.b.car.stopped_bit = true;
    r.b.car.speed_kph_x10 = 0;
    r.run(2000);
    fuel::Blend blend;
    blend.fuel1_pct = 25;  // fuel 1 = 110 octane
    g_ui.setFuelKnown(true);
    g_ui.setFuelBlend(blend);
    show(Screen::kFuel, r.view());
    capture("16_settings_fuel", "Settings > Fuel: blend of two fuels, written into every log");
  }

  {  // Settings > Wi-Fi: waiting for the ignition, then open with a network to join.
    Rig r;
    cruise(r.b.car);
    r.b.car.rpm = 0;
    r.b.car.stopped_bit = true;
    r.b.car.speed_kph_x10 = 0;
    r.run(2000);
    const auto answer = [](p914::WifiState state, p914::WifiReason reason) {
      p914::GarageWifiReply reply;
      reply.wifi = p914::wifiByte(state, reason);
      reply.ssid_suffix = 0xA1B2;
      p914::CanFrame f;
      p914::packReply(p914::makeGarageWifiReply(p914::kNodeDash, reply), f);
      dash::WifiLink link;
      link.onFrame(f, 0);
      g_ui.setWifi(dash::wifiView(link, 0));
    };
    answer(p914::WifiState::kWaiting, p914::WifiReason::kKeyOn);
    dash::DashView v = r.view();
    v.wifi = dash::WifiIcon::kWaiting;
    show(Screen::kWifi, v);
    capture("21_wifi_waiting", "Settings > Wi-Fi: asked for, waiting for the ignition to go off");
    answer(p914::WifiState::kOn, p914::WifiReason::kNone);
    v.wifi = dash::WifiIcon::kOn;
    show(Screen::kWifi, v);
    capture("22_wifi_on", "Settings > Wi-Fi: on, with the network to join");
  }

  {  // Garage Wi-Fi symbol beside the shield: a phone connected, and waiting.
    Rig r;
    cruise(r.b.car);
    r.b.car.rpm = 0;
    r.b.car.stopped_bit = true;
    r.b.car.speed_kph_x10 = 0;
    r.run(2000);
    dash::DashView v = r.view();
    v.wifi = dash::WifiIcon::kConnected;
    show(Screen::kHome, v);
    capture("24_wifi_icon_home", "Home with garage Wi-Fi: a phone is connected (green symbol)");
    v.wifi = dash::WifiIcon::kWaiting;
    show(Screen::kDiagnostics, v);
    capture("25_wifi_icon_tab", "Any other screen: Wi-Fi asked for, waiting (amber symbol)");
  }

  {  // Pulling hard, just past the shift point: the dial's whole gradient is
     // lit. The README and wiki open with these three.
    Rig r;
    cruise(r.b.car);
    r.b.car.rpm = 6700;
    r.b.car.speed_kph_x10 = 1609;  // 100 MPH
    r.b.car.tps = 100.0f;
    r.b.car.map_kpa = 97.0f;
    r.b.car.afr = 12.8f;
    r.b.car.oil_psi = 64.0f;
    r.b.car.egt = 760;
    r.b.car.egt2 = 742;
    r.run(4000);
    show(Screen::kHome, r.view());
    capture("26_pull_home", "Home at 6700 RPM: the whole green to red gradient");
    show(Screen::kCritical, r.view());
    capture("27_pull_critical", "Critical in the same pull");
    show(Screen::kTuning, r.view());
    capture("28_pull_tuning", "Engine tuning in the same pull: full throttle, rich mixture");
  }

  {  // Low oil pressure: critical takeover, then acknowledged.
    Rig r;
    cruise(r.b.car);
    r.run(4000);
    r.b.car.oil_psi = 4.0f;
    r.run(1500);
    show(Screen::kHome, r.view());
    capture("11_alert_critical", "Critical alert: flashing red ring and takeover");
    r.b.alerts.acknowledge();
    r.run(200);
    show(Screen::kHome, r.view());
    capture("12_alert_acknowledged", "After a tap: ring stays steady until the oil pressure is back");
  }

  {  // Transmission too hot: the longest of the temperature alert names.
    Rig r;
    cruise(r.b.car);
    r.b.car.trans_temp_c = 137.0f;  // 279 F
    r.run(6000);
    show(Screen::kCritical, r.view());
    capture("23_trans_temp_critical", "Critical alert: transmission over 275 F");
  }

  {  // Security node lost: amber banner, security amber.
    Rig r;
    cruise(r.b.car);
    r.run(2000);
    r.b.car.sec_node_on = false;
    r.run(3500);
    show(Screen::kHome, r.view());
    capture("13_node_lost", "Warning banner: security node lost (security shield amber)");
  }

  {  // Nothing from the engine node: these screens stay in the swipe loop.
    Rig r;
    r.b.car.engine_node_on = false;
    r.run(6000);
    show(Screen::kCritical, r.view());
    capture("17_critical_empty", "Critical with no sensors fitted");
    show(Screen::kTuning, r.view());
    capture("18_tuning_empty", "Engine tuning with no sensors fitted");
  }

  g_ui.showBootFailure("PSRAM TEST FAILED");
  capture("14_boot_failure", "Boot check failed: dash stays out of normal operation");
  // About as long as the board's 96-character reason list can get.
  g_ui.showBootFailure(
      "I2C_CHIPS DISPLAY BACKLIGHT TOUCH FLASH_SIZE PSRAM_SIZE INTERNAL_RAM CAN_LOOPBACK GPIO ADC");
  capture("19_boot_failure_long", "Boot check failed with many checks: the list stays under the title");
}

// All shots on one sheet, at half size, 5 per row.
void contactSheet() {
  constexpr int kTile = kSize / 2;
  constexpr int kCols = 5;
  const int rows = static_cast<int>((g_shots.size() + kCols - 1) / kCols);
  const unsigned w = kCols * kTile;
  const unsigned h = static_cast<unsigned>(rows * kTile);
  std::vector<uint8_t> sheet(static_cast<size_t>(w) * h * 4, 0);
  for (size_t i = 0; i < g_shots.size(); ++i) {
    const int ox = static_cast<int>(i % kCols) * kTile;
    const int oy = static_cast<int>(i / kCols) * kTile;
    const std::vector<uint8_t>& src = g_shots[i].rgba;
    for (int y = 0; y < kTile; ++y) {
      for (int x = 0; x < kTile; ++x) {
        int acc[4] = {0, 0, 0, 0};
        for (int dy = 0; dy < 2; ++dy) {
          for (int dx = 0; dx < 2; ++dx) {
            const uint8_t* p = &src[((static_cast<size_t>(y) * 2 + dy) * kSize + x * 2 + dx) * 4];
            for (int k = 0; k < 4; ++k) acc[k] += p[k];
          }
        }
        uint8_t* o = &sheet[((static_cast<size_t>(oy) + y) * w + ox + x) * 4];
        for (int k = 0; k < 4; ++k) o[k] = static_cast<uint8_t>(acc[k] / 4);
      }
    }
  }
  savePng(g_out_dir + "/contact_sheet.png", sheet, w, h);
  std::printf("  contact_sheet.png      all of the above\n");
}

// Views for the touch tests: a healthy cruise, and the low oil pressure alert.
int touchTests() {
  Rig normal;
  cruise(normal.b.car);
  normal.run(4000);
  const dash::DashView normal_view = normal.view();
  Rig low;
  cruise(low.b.car);
  low.run(4000);
  low.b.car.oil_psi = 4.0f;
  low.run(1500);
  return runTouchTests(g_ui, g_disp, g_tick_ms, normal_view, low.view()) == 0 ? 0 : 1;
}

}  // namespace

// The board redraws only the slice of the dial the needle moved over. Move the
// needle in small and large steps with the board's 40-line partial buffer and
// compare each result with a full redraw: a difference would be a needle trail.
bool partialDialMatches() {
  constexpr uint32_t kBoardLines = 40;
  lv_display_set_buffers(g_disp, g_draw_buf, nullptr, kSize * kBoardLines * 2,
                         LV_DISPLAY_RENDER_MODE_PARTIAL);
  Rig r;
  cruise(r.b.car);
  r.run(1000);
  dash::DashView v = r.view();
  g_ui.show(dash_ui::Screen::kHome);
  static uint16_t partial[kSize * kSize];
  bool ok = true;
  int checked = 0;
  auto moveTo = [&](float fraction) {
    v.rpm.fraction = fraction;
    g_ui.update(v);
    g_tick_ms += 40;
    lv_refr_now(g_disp);
    if (checked > 0 && std::memcmp(partial, g_frame, sizeof(partial)) == 0) {
      ok = false;  // something covers the dial, so the check would prove nothing
      std::fprintf(stderr, "needle move to %.3f changed nothing on screen\n",
                   static_cast<double>(fraction));
    }
    std::memcpy(partial, g_frame, sizeof(partial));
    // Losing and regaining the reading rebuilds the whole dial picture. A plain
    // redraw would only copy the same picture again, trails included.
    v.rpm.has_value = false;
    g_ui.update(v);
    v.rpm.has_value = true;
    g_ui.update(v);
    lv_obj_invalidate(lv_display_get_screen_active(g_disp));
    lv_refr_now(g_disp);
    int wrong = 0;
    for (int i = 0; i < kSize * kSize; ++i) wrong += partial[i] != g_frame[i] ? 1 : 0;
    if (wrong > 0) {
      ok = false;
      std::fprintf(stderr, "partial dial redraw to %.3f: %d wrong pixels\n",
                   static_cast<double>(fraction), wrong);
    }
    ++checked;
  };
  moveTo(0.0f);
  for (int i = 1; i <= 200; ++i) moveTo(static_cast<float>(i) / 200.0f);
  for (const float f : {0.2f, 0.9f, 0.05f, 1.0f, 0.0f, 0.5f, 0.51f, 0.35f}) moveTo(f);
  lv_display_set_buffers(g_disp, g_draw_buf, nullptr, sizeof(g_draw_buf),
                         LV_DISPLAY_RENDER_MODE_FULL);
  std::printf("Partial dial redraw: %d needle moves %s\n", checked, ok ? "match" : "DO NOT match");
  return ok;
}

int main(int argc, char** argv) {
  if (argc > 1) g_out_dir = argv[1];

  lv_init();
  lv_tick_set_cb(tick);
  g_disp = lv_display_create(kSize, kSize);
  lv_display_set_color_format(g_disp, LV_COLOR_FORMAT_RGB565);
  lv_display_set_buffers(g_disp, g_draw_buf, nullptr, sizeof(g_draw_buf),
                         LV_DISPLAY_RENDER_MODE_FULL);
  lv_display_set_flush_cb(g_disp, flush);

  g_ui.create(g_disp);
  if (argc > 1 && std::strcmp(argv[1], "--touch") == 0) return touchTests();
  // Before the shots: the last one, the boot failure screen, covers the dial.
  const bool dial_ok = partialDialMatches();
  std::printf("Rendering Node B dash screens to %s/\n", g_out_dir.c_str());
  renderAll();
  contactSheet();
  return dial_ok ? 0 : 1;
}
