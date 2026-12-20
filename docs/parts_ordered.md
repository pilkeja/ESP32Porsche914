# Parts ordered

Electronics bought on AliExpress for the P914 boards, taken from order emails and the AliExpress order list (checked 2026-12-20). Quantities are what was ordered, not what has arrived or been tested. Nothing here has passed the hardware gate in CLAUDE.md yet.

## Ordered

| Part | Qty | Ordered | Likely use |
|---|---|---|---|
| ESP32-S3 GPIO board | 1 | Dec 18 | Node A / Node E (a first board was already owned) |
| BN-880 / BN-220 GPS module | 1 | Dec 9 (shipped) | Node F GPS |
| SN65HVD230 CAN transceiver boards | 7 (4 + 2 + 1, three orders) | Dec 16, 17, 20 | CAN on each node |
| MAX31855 K-type thermocouple breakout | 2 | Dec 5 (est. delivery Dec 14-20) | Cylinder head temp 1 and 2, exhaust gas temp |
| ADS1115 16-bit I2C ADC | 4 (2 + 2, two orders) | Dec 5, Dec 18 | Fuel level, oil temperature |
| INA226 current / voltage monitor | 1 | Dec 18 | Not yet assigned in the design |
| SN74AHCT125N level shifter | 5 | Dec 9 (shipped) | 3.3 V to 5 V signals |
| Micro SD card module | 5 | Dec 18 | SD card logging |
| 2-channel 3.3 V relay module | 1 | Dec 9 (shipped) | Hold relay and kill relay drive |
| WS2812B LED strip, 1 m, 60 LEDs | 1 | Dec 9 | Not yet assigned in the design |
| 100 nF ceramic capacitors | 50 | Dec 9 (shipped) | Decoupling |
| 16 V 2200 uF electrolytic capacitors | 10 | Dec 18 | Supply smoothing |
| Dupont jumper wires, 10 cm female-male | 40-120 | Dec 18 | Bench wiring |
| 18650 battery insulation gaskets | 1 pack | Dec 9 (shipped) | Only if a battery pack is built |

Three orders had no readable item names: a multi-item order (Dec 9, $14.36), a multi-item order (May 20, $11.08) and "Industrial Grade 2500V Electr..." x2 (Dec 19, $23.85).

## Still to buy

- 1 more MAX31855 thermocouple module (three are planned: two cylinder heads and exhaust).
- 12 V to 5 V power converters (2). Parts and ratings are not fixed in the design yet.
- Perfboards for the planned board layouts.
- Surge clamps, power diodes, fuses and the hold-relay timer chip, once their ratings are decided.
- Engine sensors and connectors from the board plan's shopping list.
- TPIC8101 knock chip for Node E, if not already on hand. It does not appear in the orders above.
