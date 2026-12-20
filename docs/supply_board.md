# Supply board

Proposed 2026-12-20, approved by James the same day. **Draft: nothing here is built or bench-tested, and the ratings are proposals until the converter's datasheet is checked.** The circuit itself (diode-OR, hold relay, MCP23008, CD4060B timer, ignition sense) is already specified in [wifi_service.md](wifi_service.md) "Latched telemetry supply"; this page adds the protection, fusing and part ratings around it. If they disagree, wifi_service.md wins. Perfboard size: 12 x 8 cm ([hardware_layouts.md](hardware_layouts.md)).

## What it does

Turns the car's 12 V into 5 V for Nodes A, B and E, keeps that rail up after key-off long enough to close the log (and for a garage Wi-Fi session), and gives Node C its own always-on supply. Nothing on this board is read from CAN, and nothing received over CAN can switch it.

## Block diagram (text)

```
Battery +12 V (permanent) -- F2 5 A --+-- D2 ---- hold relay contact --+
                                      |                               |
                                      +-- D3 -- relay coil -- MOSFET  |
                                      |                               +-- TVS1 -- rail 12V-T --+-- buck 1 (10 A) -- 5 V-T --> Nodes A, B, E
Switched ignition +12 V -- F1 5 A -- D1 ------------------------------+                         |
                         |                                                                       +-- ignition sense (opto) -> Node A GPIO 47
                         +-- 2.2k + 1N4148 + PC817 LED                                           +-- CD4060B reset (key on = cleared)
Battery +12 V (permanent) -- F3 3 A -- TVS2 -- buck 2 -- 5 V-C --> Node C (own supply, always on)
5 V-T --> F4 2 A --> shift-light strip feed (Node B)
Ground: one star point, one wire back to the chassis/battery ground.
```

## Protection

- **Reverse polarity:** the three Schottky diodes D1 to D3 do it. D1 sits in the ignition path, D2 in the held (battery) path, D3 feeds the relay coil. A reversed battery or ignition lead is blocked and blows its fuse at worst. D1 also stops the held rail feeding back into the ignition line (coil and Ignitor stay unpowered with the key off). Node C's feed has no diode of its own, so TVS2 and F3 protect it; a reversed lead there blows F3 (to review when the board is drawn).
- **Surge (alternator load dump):** TVS1 on the common 12 V rail, TVS2 on Node C's feed. Unidirectional, 24 V standoff. Proposed part: SM8S24A (clamps near 39 V at full surge). **Check first:** the converter's maximum input voltage must be above the clamp. If it is a 32 V part, use a 22 V TVS (SM8S22A, clamps near 36 V) or add an input pre-filter.
- **Fuses:** F1 5 A (ignition path), F2 5 A (permanent path), F3 3 A (Node C), F4 2 A (strip, 5 V side). Blade or inline holders; keep each fuse as close to its source as the wiring allows.
- **Capacitors:** the 2200 uF 16 V parts James has are **5 V side only**; a load dump would destroy them on the 12 V rail. 220 uF 16 V on each buck's 5 V output, 100 nF beside every chip. An optional 100 uF 50 V sits on the 12 V rail.

## Part ratings (proposed)

| Ref | Part | Rating |
|---|---|---|
| D1, D2, D3 | Schottky power diode, e.g. SB560 | 5 A, 60 V (matches the 5 A fuses) |
| TVS1, TVS2 | SM8S24A, unidirectional | 24 V standoff; see check above |
| F1, F2, F3, F4 | fuse and holder | 5 A, 5 A, 3 A, 2 A |
| Flyback | 1N4007, across the hold relay coil | 1 A, 1000 V |
| Buck 1, buck 2 | 12/24 V to 5 V automotive converter | 10 A (have 1), second one to choose |
| Hold relay | small 12 V automotive relay | contact 10 A or more |

## Bring-up order (when parts arrive)

1. Board self-test passed on Node A first (hardware gate in CLAUDE.md).
2. Build the board with **no nodes plugged in**. Feed 12 V from a bench supply with a current limit.
3. Check with a meter: 5 V on both bucks; ignition lead on gives 5 V-T; ignition off drops it at once (hold off); reversed supply draws no current.
4. Plug in Node A, set up the hold via the MCP23008, and check the rail stays up after key-off and the CD4060B releases it near 75 minutes (trim on the bench, never under 65).
5. Only then connect Nodes B, E and C.

## Open

- Converter model (and its maximum input voltage), final TVS part.
- Whether the strip fuse F4 is needed once the strip's real current is measured.
- Node C reverse-polarity diode.
