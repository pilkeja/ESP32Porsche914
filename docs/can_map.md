# P914 CAN message map

Protocol version 8 (2: board check record in 0x1F0, index 0xFE; 3: sensor setup record in 0x1F0, index 0xFD; 4: thermocouple records in 0x1F0, index 6-8, and a four-slot rotation; 5: Node E knock monitor, 0x110, 0x111 and heartbeat 0x705; 6: immobilizer mode 4 "block pending" in 0x301; 7: command and reply layouts, command 1 "set installed" from the dash to Node A; 8: air 0x106 and fuel blend 0x107 from Node A, command 2 "set fuel" from the dash to Node A). This file, [`p914.dbc`](p914.dbc) and `lib/p914_can` change together in one commit.

**Planned (protocol 8, not built yet):** 0x050, 0x300 and 0x301 move to a new GPS node, Node F (node 6, heartbeat 0x706), with the same layouts; byte 6 of 0x301 becomes reserved, and Node C sends its immobilizer state in a new 0x310. **Interim (2026-12-18, step 6):** Node C no longer sends 0x050 and 0x300 (it has no GPS), and its 0x301 carries only `immobilizer_state` with every GPS field "not available"; nobody sends 0x050 and 0x300 until Node F is built. The tables below stay as they are until the protocol 8 change, which updates this file, `p914.dbc` and `lib/p914_can` together. See [node_f_gps.md](node_f_gps.md#can-protocol-8-with-the-gps-moves-to-node-f-change).

## Rules

- 500 kbit/s, 11-bit standard IDs, DLC 8, little-endian.
- Lower ID = higher priority: 0x0xx system, 0x1xx engine, 0x2xx chassis, 0x3xx GPS, 0x6xx commands, 0x7xx heartbeats.
- One sender per ID. Commands use 0x600 + sender node; replies use 0x680 + sender node.
- Status byte: 2 bits per signal, in signal order from bit 0: 0 = OK, 1 = stale or not ready, 2 = fault, 3 = not fitted. Detailed fault codes go in the sender's diagnostics frame.
- Not-available values: 0xFFFF (u16), 0x7FFF (i16), 0x7FFFFFFF (i32). Never 0.
- Every periodic frame carries a u8 sequence that wraps, unless noted.
- Receivers mark a signal stale after 3 missed periods.
- Every heartbeat carries the protocol version. Bump it whenever a layout changes.
- Nothing received over CAN may cut ignition or fuel. Safety actions are local decisions on the node that owns the relay.

## Nodes

| Node | ID | Sends |
|---|---|---|
| A: Engine bay | 1 | 0x100-0x10F, 0x120-0x1FF, 0x681, heartbeat 0x701 |
| B: Dash | 2 | 0x602, 0x682, heartbeat 0x702 |
| C: Cellular / GPS | 3 | 0x050, 0x300-0x3FF, 0x603, 0x683, heartbeat 0x703 |
| D: Chassis (future) | 4 | 0x200-0x2FF, 0x604, 0x684, heartbeat 0x704 |
| E: Knock monitor | 5 | 0x110-0x11F, 0x605 (reserved), 0x685, heartbeat 0x705 |

## Frames

| ID | Sender | Rate | Payload (bytes 0-7) |
|---|---|---|---|
| 0x050 | C | 1 Hz | [u32 unix_s][u16 ms][u8 time_source: 0 none, 1 GPS, 2 RTC][u8 seq] |
| 0x100 | A | 50 Hz | [u16 rpm][u16 tps_x10 %][u16 map_kpa_x10][u8 status: rpm, tps, map][u8 seq] |
| 0x101 | A | 10 Hz | [u16 rpm_raw unfiltered][u16 period_us/10][u8 rpm_bits: bit0 engine stopped, bit1 glitch seen][u8 glitches in window][u8 rsv][u8 seq] |
| 0x102 | A | 20 Hz | [u16 oil_psi_x10][u16 fuel_psi_x10][u16 afr_x100][u8 status: oil, fuel, afr][u8 seq] |
| 0x103 | A | 5 Hz | [i16 cht1_c][i16 cht2_c][i16 egt1_c][u8 status: cht1, cht2, egt1][u8 seq] |
| 0x104 | A | 2 Hz | [u16 batt_mv][u16 fuel_lvl_x10 %][i16 oil_temp_c_x10][u8 status: batt, fuel, oil temp][u8 seq] |
| 0x106 | A | every 10 s | [u16 baro_hpa_x10][i16 air_temp_c_x10][u16 humidity_pct_x10][u8 status: baro, temp, humidity][u8 seq] |
| 0x107 | A | on change, and every 30 s | [u8 fuel1_pct][u8 fuel1_octane][u8 fuel2_octane][u16 est_octane_x10][u8 rsv 0][u8 status: fuel][u8 seq] |
| 0x110 | E | 20 Hz | [u8 ratio1_x10][u8 ratio2_x10][u8 events1][u8 events2][u8 level][u8 threshold_x10][u8 status: bank1, bank2][u8 seq] |
| 0x111 | E | 2 Hz | [u16 background1][u16 background2][u16 rpm][u8 diag_bits][u8 seq] |
| 0x1F0 | A | 1 Hz, rotating | [u8 index][u8 fault_flags][u16 raw][u32 detail]: one record per frame; index 0xFF = node health (free heap, free PSRAM, logger state), 0xFE = board check, 0xFD = sensor setup, 6-8 = thermocouple CHT1 / CHT2 / EGT1 |
| 0x200 | D | 100 Hz | [4 x u12 travel_mm_x10 packed in 6 bytes][u8 status: fl, fr, rl, rr][u8 seq] |
| 0x300 | C | 10 Hz | [i32 lat_e7][i32 lon_e7] (no room for status; it lives in 0x301) |
| 0x301 | C | 5 Hz | [u16 speed_kph_x10][u16 heading_x10][u8 sats][u8 fix_type][u8 immobilizer_state][u8 seq] |
| 0x600 + node | B, C, D, E | on demand | [u8 target_node][u8 cmd_id][u8 param0..5]; commands in the table below |
| 0x680 + node | A, B, C, D, E | reply | [u8 to_node][u8 cmd_id][u8 result][u8 data0..4] |
| 0x700 + node | all | 1 Hz | [u32 uptime_s][u8 node_state][u8 reset_reason][u8 protocol_version][u8 node specific] |

### Commands

A node acts only on a command whose `target_node` is itself and reads only a reply whose `to_node` is itself. Each command is answered once on the target's reply ID (0x680 + target). No command can affect ignition or fuel.

| cmd_id | From, to | Params (bytes 2-7) | Reply data (bytes 3-7) |
|---|---|---|---|
| 0 | (reply only) | | Self-test echo at boot, `to_node` = the sender itself |
| 1 set installed | B (0x602) to A, reply 0x681 | [u16 change_mask][u16 installed_bits][u8 token][u8 rsv 0] | [u16 installed_mask][u8 token][u8 rsv 0][u8 rsv 0] |

| 2 set fuel | B (0x602) to A, reply 0x681 | [u8 fuel1_pct][u8 fuel1_octane][u8 fuel2_octane][u8 token][u8 rsv 0][u8 rsv 0] | [u8 fuel1_pct][u8 fuel1_octane][u8 fuel2_octane] as saved now (0xFF each while never set)[u8 token] |

Reply `result`: 0 ok, 1 unknown command, 2 bad parameter, 3 not allowed (this sender may not send it), 4 engine running, 5 busy (send it again shortly), 6 save failed.

Estimated load: about 233 frames/s, roughly 30 kbit/s or about 6% of the bus (about 130 bits per frame with bit stuffing).

## Field details

- **0x106 air (BME280 on Node A, logged for tuning, not shown on the dash):** `baro_hpa_x10` is the sensor's own (station) pressure, not corrected to sea level; `air_temp_c_x10` is signed; `humidity_pct_x10` is 0xFFFF with state 3 on a BMP280 (no humidity). There is no "installed" flag: Node A finds the chip on I2C (0x76, then 0x77) at boot and every 10 s after, and a chip that was never found is state 3 (not fitted), never a fault. Once found, 3 failed reads in a row are state 2 (fault, last values kept, comm error in the node's fault flags); readings outside 300-1100 hPa or -40..85 C are state 2 with out-of-range. Status slots: 0 baro, 1 temp, 2 humidity (the fourth slot is not fitted, as in every status byte).
- **0x107 fuel blend:** `fuel1_pct` percent of fuel 1 (0-100), the rest is fuel 2; both octane numbers 80-120; `est_octane_x10` is the straight-line mix, an estimate (real blends are not exactly linear). Status slot 0: 0 = set from the dash (or the console), 3 = never set, in which case every field is not available (0xFF, 0xFF, 0xFF, 0xFFFF) and the log says "not set" instead of guessing. Node A sends it at once when the blend changes, then every 30 s, so every log file carries it (also each new file after a size rotation). The blend is kept in NVS under its own key (`fuel`), not in the settings blob.
- **Set fuel (command 2):** sent by the dash Settings > Fuel screen. Absolute values, so the dash resends it after 0.5 s without an answer, or after busy, up to 4 times. Node A refuses it with: not allowed when the sender is not Node B; bad parameter when `fuel1_pct` is above 100 or an octane number is outside 80-120; engine running while the engine turns (fuel changes at a fill-up, not on the move); busy when it comes less than 250 ms after the previous accepted change (an NVS wear guard, shared with set installed); save failed when NVS could not be written (nothing changed). The reply carries the blend Node A holds after the command, so a refused command still tells the dash what is saved. Console bench test (self-test loopback only): `dash fuel <pct1> <oct1> <oct2>`.
- **Heartbeat `node_state`:** 0 booting, 1 running, 2 degraded (running, but a sensor or service failed), 3 fault.
- **Heartbeat `reset_reason`:** the sender's own reset cause. ESP32 nodes send `esp_reset_reason_t` (0 unknown, 1 power-on, 3 software, 4 panic, 6 task watchdog, 9 brownout, ...). 0xFF = unknown.
- **Heartbeat `node specific`:** Node A and Node E send the low byte of their boot counter (kept in NVS).
- **0x1F0 `fault_flags`:** bit 0 stale, bit 1 out of range, bit 2 open circuit, bit 3 short circuit, bit 4 not initialized, bit 5 comm error. 0 = OK.
- **0x1F0 index 0xFF (node health):** `fault_flags` = OR of every sensor's faults; `raw` = free internal heap in KiB; `detail` = [u16 free_psram_kib][u8 logger_state][u8 rsv]. `logger_state` is the SD card logger: 0 off (not started yet), 1 logging, 2 error (card full, write failed, log file could not be created, or the card answers but its format cannot be read; Node A reports `node_state` 2 degraded), 0xFF not fitted (no card answered). The logger retries the card by itself; the reason is on Node A's console (`log`).
- **0x1F0 index 0xFE (board check):** the result of Node A's boot-time board check (hardware gate). Byte 1 = verdict: 0 pass, 1 pass with warnings, 2 fail (live operation blocked), 0xFF not run. `raw` = u16 fail mask; `detail` = [u16 warn mask][u8 reset_streak: crash or brownout resets in a row, 0xFF = not available][u8 bringup_version: bring-up firmware version that passed on this board, 0 = never]. Mask bits: 0 chip, 1 flash size, 2 flash read/write, 3 PSRAM size, 4 PSRAM pattern, 5 internal RAM, 6 eFuse, 7 NVS, 8 GPIO, 9 ADC, 10 CAN loopback, 11 CAN bus, 12 5 V supply, 13 battery, 14 reset history, 15 bring-up record.
- **0x1F0 index 0xFD (sensor setup):** which sensor channels are installed on Node A and how they are doing. Byte 1 reserved (0); `raw` = u16 installed mask; `detail` = [u16 fault mask: installed channels whose state is fault][u16 stale mask: installed channels with no fresh reading, e.g. a silent sensor or the wideband still warming up]. One bit per channel: 0 RPM, 1 TPS, 2 MAP, 3 oil pressure, 4 fuel pressure, 5 AFR, 6 CHT1, 7 CHT2, 8 EGT1, 9 battery, 10 fuel level, 11 oil temperature, 12 5 V sensor supply (Node A only, not sent as a value). The installed flags live in Node A's NVS settings; a channel that is not installed is sent as not fitted (status 3, not-available value) and never counts as a fault. An installed channel with no fresh reading yet (for example in the first 150 ms after it is switched on) shows in the stale mask.
- **0x1F0 index 6, 7, 8 (thermocouple CHT1, CHT2, EGT1):** the index is the channel's sensor channel number. `fault_flags` = that channel's fault bits (0 = OK; open circuit, short circuit, comm error or out of range; stale while an installed channel has no fresh reading). `raw` = i16 cold-junction (MAX31855 chip) temperature in 0.1 C, 0x7FFF = not available. `detail` = [u8 chip_faults][u8 rsv 0][u16 bad_reads]. `chip_faults`: bit 0 probe open, bit 1 probe shorted to GND, bit 2 probe shorted to VCC, bit 3 no answer on SPI (chip missing, wiring, bus busy), bit 4 chip temperature outside -40 to 125 C. `bad_reads` counts every bad read since boot, including single glitches that were never reported (saturates at 0xFFFF): a count that keeps rising with no fault points at ignition noise on the probe leads. A channel that is not installed sends 0 faults and 0x7FFF.
- **0x1F0 rotation:** 0x1F0 rotates four slots, one record per frame: node health (0xFF), board check (0xFE), sensor setup (0xFD), then one thermocouple record (6, 7, 8 in turn). Each of the first three repeats every 4 s, each thermocouple record every 12 s.
- **Blocked node:** when Node A's board check fails it sends only its heartbeat (`node_state` 3 = fault) and 0x1F0. If its CAN loopback check failed it sends nothing at all.
- **Set installed (command 1, 0x602 to Node A, reply 0x681):** sent by the dash Sensors screen. Every sensor channel whose bit is set in `change_mask` becomes installed (its bit in `installed_bits` is 1) or not installed (0); the other channels keep their setting. Bits are the 0x1F0 sensor setup bits (0 RPM ... 12 5 V sensor supply). Node A saves the result in NVS and answers with its `installed_mask` after the command and the command's `token`, so the dash can match the answer and shows Node A's real list even when the command is refused. Node A refuses it with: not allowed when the sender is not Node B; bad parameter when `change_mask` is 0, names a channel above 12, or `installed_bits` has a bit outside `change_mask`; engine running while RPM is installed and the engine turns (settings change only when stopped, as on the dash); busy when it comes less than 250 ms after the previous accepted one (an NVS wear guard); save failed when NVS could not be written (nothing changed). The command sets absolute values, so the dash simply sends it again after 0.5 s without an answer, or after busy, up to 4 times. The new list also shows in the next 0x1F0 sensor setup record. While Node A runs its self-test loopback (bench and Wokwi), its console command `dash install <name> on|off` sends this command itself so the whole path can be tested without Node B.
- **0x681 / 0x683 / 0x685 self-test echo:** at boot Node A (and Node C, Node E) sends a few frames on its own reply ID (0x681, 0x683, 0x685) with `to_node` = itself and `cmd_id` 0, in self-test mode, to check its CAN path. Receivers ignore replies not addressed to them.
- **0x301 `fix_type`:** 0 no fix, 2 = 2D, 3 = 3D, 0xFF not available.
- **0x300 / 0x301 without a fix:** latitude and longitude 0x7FFFFFFF, speed and heading 0xFFFF; `sats` and `fix_type` are 0xFF when no GPS data arrives at all.
- **0x050:** `time_source` 0 (none) and `unix_s` 0xFFFFFFFF until the GPS has valid UTC date and time; `ms` is then 0xFFFF.
- **0x301 `immobilizer_state`:** bits 0-2 = mode: 0 disarmed (security off), 1 armed (will block a restart when triggered), 2 immobilized (restart blocked now), 3 fault (immobilizer self-check failed), 4 block pending (a KILL was accepted while the car was running or moving; the block starts at the next safe key-on, protocol 6); bit 7 = cellular link up (remote commands can reach Node C); bits 3-6 reserved 0. 0xFF = not available. The immobilizer decision is made on Node C; this field is status only, and Node B shows it as the security icon ([node_b_ui.md](node_b_ui.md#security-indicator)).
- **0x101 `glitches`:** edges rejected as glitches (closer than the minimum edge gap) over the last 100 ms, one 0x101 period; saturates at 254, 0xFF = not available. `glitch seen` is set while it is above 0. `rpm_bits` reads 0 when no RPM sensor is fitted; the 0x100 status byte says so.
- **RPM stopped:** no ignition edge for 250 ms means the engine is stopped: 0x100 `rpm` = 0 with state OK (engine off is not a fault), `engine stopped` set, and `rpm_raw` = 0 and `period_us/10` = 0xFFFF in 0x101. Above 8500 rpm the value is still sent, with state fault and the out-of-range fault bit.
- **Analog senders (0x100 TPS and MAP, 0x102, 0x104 battery):** an installed sender reads fault with the open-circuit bit when its output is below its floor (wire off, sender dead), the short-circuit bit when it sits at the 5 V rail, and the out-of-range bit when the calibrated value is outside its plausible range. The wideband AFR reads stale (not ready, no fault) for the first 60 s after boot while its controller heats the probe and holds 0 V. Battery voltage is in mV.
- **Thermocouples (0x103):** whole degrees C, from MAX31855K converters on Type-K probes. A bad read (probe open, shorted to GND or VCC, no answer from the chip, chip temperature out of range, or a value outside the plausible range: CHT -40 to 350 C, EGT -40 to 1100 C) is only reported after 3 in a row (0.6 s), so a single ignition spike never reaches the dash; until then the last good value stays. A probe fault is sent as 0x7FFF with state fault, never as a temperature; an out-of-range value is sent with state fault. The detail is in the 0x1F0 thermocouple record.
- **Oil temperature and fuel level (0x104):** from resistive senders on Node A's ADS1115 (an NTC oil temperature sender and a float fuel sender; the sender type is a Node A setting, default a Bosch-style 2-wire NTC and a 240-33 ohm float). Oil temperature in 0.1 C, fuel level in 0.1 % (0 empty, 100 full; the fuel value is heavily smoothed because the float sloshes). Fault with the open-circuit bit for a broken sender wire, short-circuit for a sender shorted to ground (both sent as the not-available value), comm error when the ADS1115 does not answer, out of range when the value is outside its plausible range (oil -30 to 160 C, fuel -10 to 110 %, value still sent) or when the sender's pull-up rail is out of range. A bad read is only reported after 3 in a row (0.45 s); until then the last good value stays.
- **Knock (0x110, Node E):** monitor only; nothing that receives it may change timing or cut anything. Bank 1 = cylinders 1-2, bank 2 = cylinders 3-4, one piezo sensor each. `ratioN_x10` = the loudest reading of that bank in the last 50 ms divided by the bank's learned background noise, x10 (20 = 2.0x); saturates at 254; 0xFF when the bank has no reading in that period or its state is not OK. `eventsN` = knock events on that bank since boot, a wrapping u8: receivers take the difference between frames. `level`: 0 none, 1 knock (an event in the last second), 2 heavy (3 or more events a second for 2 s; clears 1 s after the rate drops), 0xFF not available (no bank fitted, or the chip is not answering). `threshold_x10` = the ratio that counts as knock, so a receiver can draw a bar without knowing Node E's settings. Status per bank: OK = listening; stale = not ready (engine stopped, outside the monitoring rpm range, or the background for this rpm still learning); fault = the TPIC8101 does not answer or that sensor is silent; not fitted = switched off in Node E's settings.
- **Knock detail (0x111, Node E):** `backgroundN` = the bank's learned background in raw TPIC8101 counts (0-1023) for the current rpm, 0xFFFF while learning or not fitted. `rpm` = the speed Node E measures from its own ignition input, 0xFFFF when stopped. `diag_bits`: bit 0 chip not answering, bit 1 bank 1 silent, bit 2 bank 2 silent, bit 3 a window was skipped since the last 0x111, bit 4 not monitoring (stopped or outside the rpm range), bit 5 a fitted bank is still learning, bit 6 the chip clock or the window output did not start.
- Values whose state is fault are still sent (for diagnostics), except thermocouple probe faults (no temperature to send); stale and not-fitted values are sent as the not-available sentinel.
