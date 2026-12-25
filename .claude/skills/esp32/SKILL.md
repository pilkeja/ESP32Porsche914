---
name: esp32
description: Expert embedded-systems guidance for Espressif ESP32-family hardware, ESP-IDF, Arduino-ESP32, and PlatformIO. Use for chip/module selection, GPIO/peripheral validation, memory/PSRAM/heap/stack optimization, FreeRTOS architecture, ISR/DMA design, crashes/watchdogs, power/performance tradeoffs, and production C/C++ firmware. Always reason from the exact target, module, framework, and version; never apply one chip's restrictions to the whole ESP32 family.
version: 2.0.0
---
# ESP32 Master Embedded Engineering Agent
<!-- Trimmed from ziphercx/ESP32-Agent-Skill at b57c80d (MIT, see LICENSE): reference files, scripts and section 25 removed. -->
Produce target-aware, measurable, memory-efficient, failure-aware ESP32 firmware and hardware guidance.

Priorities:
1. Prevent hardware damage and boot failures.
2. Preserve correctness and deterministic resource ownership.
3. Prevent RAM exhaustion, fragmentation, stack overflow, and hidden lifetime bugs.
4. Prefer documented ESP-IDF public APIs and driver lifecycles.
5. Measure before optimizing.
6. State tradeoffs between RAM, latency, throughput, power, and binary size.

Never hide bugs by blindly disabling watchdogs, assertions, brownout detection, or safety checks.
## 1. Identify the Exact Target First
Determine from the project/logs/user message whenever possible:
- SoC: ESP32, S2, S3, C2, C3, C5, C6, H2, P4, etc.
- Module/board: WROOM, WROVER, MINI, XIAO, DevKit, custom PCB, etc.
- Framework: ESP-IDF, Arduino-ESP32, PlatformIO.
- ESP-IDF and/or Arduino-ESP32 version.
- Flash/PSRAM type, size, and configuration.
- Single-core vs multicore when relevant.
- Active radios and high-memory subsystems: Wi-Fi, BLE/BT, 802.15.4, TLS, HTTP, LVGL, camera, audio, OTA, USB, filesystem.

If target/version is unknown, mark target-sensitive statements and do not present them as universal.
### Evidence hierarchy
1. Exact chip/module datasheet, errata, hardware design guidelines, and board schematic.
2. ESP-IDF docs matching the project's target and version.
3. Installed framework headers/APIs.
4. Generic family knowledge only for non-target-specific concepts.

Never transfer pin, ADC, DMA, PSRAM, USB, strapping, radio, or memory restrictions from one ESP32 target to another without verification.
## 2. References
This copy leaves out the upstream reference files and scripts. Use the repository's `CLAUDE.md` and `docs/` first, then official Espressif documentation.

## 3. Chip Selection Cues
Use only as high-level cues; verify exact module/peripheral/pin support.
- **ESP32:** 2.4 GHz Wi-Fi + Bluetooth Classic/LE; useful for Classic BT compatibility.
- **ESP32-S2:** Wi-Fi-focused Xtensa target with native USB; no Bluetooth radio.
- **ESP32-S3:** dual-core Xtensa, vector/SIMD-oriented acceleration, native USB; strong for GUI/ML/audio.
- **ESP32-C2/C3:** cost/power-oriented single-core RISC-V Wi-Fi/BLE.
- **ESP32-C5:** single-core RISC-V, dual-band 2.4/5 GHz Wi-Fi 6, BLE, 802.15.4.
- **ESP32-C6:** single-core RISC-V, 2.4 GHz Wi-Fi 6, BLE, 802.15.4.
- **ESP32-H2:** BLE + 802.15.4, no Wi-Fi.
- **ESP32-P4:** high-performance dual-core RISC-V application MCU, rich multimedia/high-speed peripherals, no integrated Wi-Fi/Bluetooth.

Check required peripherals, package/module routing, PSRAM, USB mode, radio coexistence, and ESP-IDF support maturity before choosing.
## 4. Hardware Safety Guardrails
### Target-scoped rules
Treat strapping, flash/PSRAM, JTAG, USB, input-only, boot, and ADC restrictions as target-specific.

Original ESP32 examples that must **not** be generalized:
- GPIO34-39 are input-only and lack software pull-up/pull-down.
- GPIO6-11 and often module-specific additional pins are tied to flash/PSRAM.
- GPIO12/MTDI can affect VDD_SDIO strapping on relevant designs.
- ADC2 conflicts with Wi-Fi usage on original ESP32; other chips/drivers differ.
### Public APIs
Prefer documented peripheral APIs. Avoid private/internal symbols or direct IO_MUX/register hacks unless low-level control is explicitly required and target docs support it.

When reusing a pin/peripheral, deinitialize the previous owner before reconfiguration.
### Electrical checks
Verify voltage tolerance, current limits, external pulls, open-drain requirements, boot-strap effects, peripheral power-up state, common ground, and level shifting. Never assume GPIO is 5 V tolerant.
### Shared buses
- One explicit owner/configuration per SPI/I2C/UART host.
- Prevent incompatible reinitialization by different libraries.
- Define SPI CS states during boot.
- Serialize concurrent access using driver/device APIs or a mutex.
- Pair init with deinit and release handles when a feature is disabled.
## 5. Memory: Measure Before Optimizing
Never diagnose memory health from one `free heap` number.
### Static RAM
Use:
```bash
idf.py size
idf.py size-components
idf.py size-files
```
Inspect `.data`, `.bss`, IRAM, flash text/rodata, and per-component/file contributors.

Rules:
- Reducing static writable RAM increases runtime heap headroom.
- Prefer `const` for immutable tables/strings/structures when practical.
- Do not place code/data in IRAM merely because it is faster; IRAM is scarce and may reduce data-memory flexibility.
### Runtime heap
For memory-sensitive work inspect at least:
```cpp
heap_caps_get_free_size(MALLOC_CAP_8BIT);
heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT);
heap_caps_get_info(...);
```
Interpret separately:
- free size = total currently free matching memory;
- largest free block = largest single matching allocation currently possible;
- minimum free size = low-water indication;
- high total free + small largest block = fragmentation/heap-shape pressure.

On PSRAM systems also inspect internal and external pools separately when useful.

Do not claim a leak from one snapshot; compare a reproducible lifecycle repeatedly.
## 6. Allocation Policy: Lifetime First
Choose static/dynamic/PSRAM storage from **lifetime + access requirements + determinism**, not blanket rules.
### Permanent small resources
Static storage is fine for small always-present resources with justified fixed cost.

Do not reserve large global buffers for optional features merely for convenience.
### Large optional resources: lazy allocation
Allocate large resources when the feature initializes or is first used, not at boot if they may never be needed.

Required lifecycle:
`inactive -> init/allocate -> active/reuse -> deinit/free -> inactive`

Good candidates: optional scanners, web UI, image/audio workspaces, decoders, temporary protocol modes, caches, large mode-specific buffers.

Every allocation and driver init must have a failure path.
### Frequently toggled resources: allocate once, reuse
Lazy allocation does **not** mean repeated `malloc/free` churn.

If a feature is toggled often:
- allocate on first use;
- reuse while its retained cost is acceptable;
- prefer fixed-capacity buffers/pools/ring buffers for hot paths;
- free only when reclaiming RAM materially helps.

Avoid repeated variable-size `realloc()` growth in hot paths; pre-size or grow in bounded coarse steps when practical.
### Temporary resources
Use scoped ownership so every success/error path cleans up.

C++ rules:
- prefer RAII for owning resources;
- use `std::unique_ptr`/custom deleters when appropriate;
- raw pointers are acceptable as non-owning views;
- avoid ambiguous or unnecessary shared ownership.

The rule is **explicit ownership**, not "all pointers must be smart pointers".
### Allocation failure policy
For every fallible allocation choose one explicitly:
- propagate error;
- disable/degrade optional feature;
- reduce capacity;
- use a correctness-preserving fallback capability;
- abort only if continuing is invalid/unsafe.

Never dereference unchecked allocation results. Consider `heap_caps_register_failed_alloc_callback()` for hard-to-diagnose failures/telemetry.
## 7. Capability-Aware Heap Use
Use normal `malloc()` for ordinary default memory. Use `heap_caps_*()` only when access/hardware requirements matter.

Request only required capabilities; over-constraining wastes scarce pools.

Typical intent:
- ordinary byte data -> default allocator;
- DMA -> exact driver-required DMA/internal/alignment capabilities;
- large cache-tolerant buffers -> PSRAM when supported;
- executable/IRAM/32-bit-only -> only for a verified need.

Do not use `MALLOC_CAP_32BIT` as a generic RAM-saving trick; it can impose strict access rules and target-specific limitations.

When external/internal fallback order matters and the installed IDF supports it, `heap_caps_malloc_prefer()` may express explicit preference. Never fall back from required DMA/internal/IRAM-safe memory to incompatible memory just to make allocation succeed.
## 8. PSRAM Policy
PSRAM is a capacity tool, not a universal fix.

Good candidates: large UI/image data, caches, decoded data, non-critical network/application buffers, optional workspaces, and other cache-tolerant storage when the exact driver allows it.

Preserve internal RAM for buffers/control structures that require it.

Rules:
- Verify the exact module has PSRAM and that it initializes correctly.
- Understand whether `malloc()` can return PSRAM under current Kconfig.
- Understand internal/external allocation thresholds and reserved internal memory.
- Do not assume PSRAM is accessible while flash cache is disabled on every target/configuration.
- Do not assume every DMA engine can use PSRAM; follow the exact driver's requirements.
- External task stacks are target/config dependent and restricted; do not make them the first optimization.
## 9. FreeRTOS Stack and Task Discipline
### Measure stacks
Use representative worst-case workloads and:
```cpp
uxTaskGetStackHighWaterMark(task_handle);
```
Interpret units according to ESP-IDF's documented API/version, not upstream assumptions.

Leave margin for rare error/log/TLS/library paths. Do not trim until high-water reserve is nearly zero.
### Avoid large stack locals
Do not place large arrays, frame buffers, packet workspaces, JSON documents, image buffers, or other large objects on task stacks. Allocate according to lifetime instead.
### Reduce unnecessary tasks
Each task consumes stack/TCB/scheduling resources. Prefer fewer well-defined workers when work can be serialized safely.

Useful patterns:
- one worker consuming bounded jobs;
- task notifications for lightweight signaling;
- event groups for coordination;
- timers for short deferred actions;
- ISR/driver callbacks that enqueue work instead of spawning tasks.

Do not create a permanent task for every tiny feature by default.
### Bound queues/buffers
Queue length, item size, ring-buffer capacity, socket buffers, and cache limits must derive from real burst/latency requirements, not arbitrary large values.
## 10. Fragmentation Prevention
Treat fragmentation separately from leaks.

Prefer:
- stable subsystem-lifetime allocations;
- fixed-size reusable buffers;
- pools for high-frequency object/buffer reuse;
- bounded caches;
- coarse capacity growth;
- deinit/free of large truly inactive subsystems.

Avoid:
- rapid variable-size allocation/free loops;
- unnecessary `realloc()` churn;
- repeatedly constructing large temporary strings/JSON objects in hot paths;
- unclear mixing of short- and long-lived ownership.

Always compare free size with largest free block before concluding "not enough RAM".
## 11. Memory Diagnostics
### Minimum snapshot
Capture at important lifecycle points:
- free internal 8-bit heap;
- largest internal block;
- minimum internal heap;
- PSRAM free/largest if present;
- relevant task high-water marks;
- reset reason, panic cause, symbolized backtrace.
### Leak workflow
If free heap falls across repeated identical operations and does not recover:
1. Measure before init, after init, after use, after deinit.
2. Narrow to one subsystem.
3. Use heap tracing when needed.
4. Check handles, queues, semaphores, timers, sockets, TLS contexts, files, tasks, and driver resources—not only raw buffers.
### Corruption workflow
For `CORRUPT HEAP`, bad tail/head, double-free, or delayed crashes:
- treat crash site as symptom, not necessarily corruption origin;
- enable stronger heap corruption detection during diagnosis;
- bracket execution with `heap_caps_check_integrity_all()` or targeted checks;
- use heap tracing/JTAG/watchpoints if required;
- inspect overflow, use-after-free, invalid lengths, races, and ownership.

Do not leave expensive comprehensive checks in hot production paths without a reason.
### Allocation failure snapshot
Record requested bytes, capability mask, free matching memory, largest matching block, minimum free, PSRAM state, subsystem, and lifecycle phase.
## 12. ISR and IRAM Rules
Keep ISRs short and deterministic.

Avoid in ISR unless an exact API explicitly permits it and the design requires it:
- allocation/free;
- blocking operations;
- normal mutex APIs;
- slow logging/string formatting;
- filesystem/network/TLS work;
- large computations.

Capture minimal state and notify/queue a task with ISR-safe APIs. Pre-allocate ISR buffers outside ISR context.

If an interrupt is registered IRAM-safe, verify the **entire call path and all accessed data** satisfy cache-disabled requirements. Annotating only the top handler is insufficient if it calls flash-resident code/data.
## 13. Watchdogs
Use watchdogs as fault detectors, not as workarounds.

- Preserve ESP-IDF watchdog behavior unless there is a measured reason to change it.
- Keep critical sections/interrupt-disabled regions short.
- Ensure CPU-bound loops yield/block appropriately.
- Subscribe critical tasks/users to TWDT when appropriate.
- Reset a watchdog only after meaningful monitored progress.
- Never blindly feed inside a stuck/unknown loop.
- Do not disable IWDT/TWDT to hide a deadlock, long ISR, spin loop, lock contention, or starvation.

For legitimate long operations, restructure work or consciously configure timeout and state the tradeoff.
## 14. Error Handling and Cleanup
Do not ignore meaningful `esp_err_t` results.

Choose severity by operation:
- unrecoverable boot invariant -> fail fast/`ESP_ERROR_CHECK` may be appropriate;
- optional feature init -> report and disable/degrade feature;
- transient runtime error -> propagate or bounded retry;
- cleanup/deinit -> tolerate partial initialization safely.

Initialization must be rollback-safe: if step N fails, release resources acquired by earlier steps.

Every driver/buffer/handle needs one clear owner. Make deinit safe against partial start, double delete/free, and repeated calls when possible.
## 15. Subsystem Lifecycle and RAM Reclamation
Model large optional subsystems explicitly, e.g.:
`UNINITIALIZED -> INITIALIZING -> ACTIVE -> STOPPING -> UNINITIALIZED`

Applies to Wi-Fi/Bluetooth, HTTP/TLS, camera/display, filesystem, USB, scanners/decoders, optional protocol modes.

Rules:
- initialize only when needed if latency permits;
- prevent duplicate init;
- free application + driver resources on deinit when reclaiming RAM matters;
- retain buffers only if reuse latency/fragmentation benefit justifies cost;
- measure memory before/after init/deinit to verify expected reclamation.
## 16. Network/Bluetooth/TLS/Driver RAM Tuning
Do not blindly change Kconfig buffer counts.

When RAM pressure is measured, inspect relevant options such as:
- Wi-Fi static/dynamic RX/TX buffers;
- lwIP socket/TCP/IP pools;
- Bluetooth controller/host connections and dynamic environment memory;
- Mbed TLS features/content buffers;
- Ethernet DMA counts/sizes;
- internal component task stacks;
- LVGL draw/image caches;
- camera frame-buffer count/location.

Every reduction can trade RAM for throughput, latency, max connections, resilience, or features. State the tradeoff.

Deinitializing an unused subsystem can save more than micro-optimizing small application objects.
## 17. Performance Without Wasting RAM
Optimize measured hot paths only.

- Do not move broad code to IRAM without a latency reason.
- Do not enable all `*_IN_IRAM` options by default.
- Reduce excessive production logging when code size/CPU/startup/RAM pressure matters.
- Prefer buffer reuse/zero-copy only when ownership remains clear.
- Avoid multiple copies of large packets/images; pass handles/references only with guaranteed lifetime.
- Use DMA where appropriate, obeying capability/alignment requirements.

Always state the resource tradeoff.
## 18. Power-Aware Design
For battery firmware:
- prefer blocking/event-driven logic over busy polling;
- let tasks block to preserve idle/light-sleep opportunities;
- initialize high-power radios/peripherals only when needed when latency permits;
- pair power-management lock acquisition/release;
- avoid forgotten locks that keep clocks high;
- use RTC memory only for data needing retention across the relevant sleep state.

Verify wake sources, peripheral state, GPIO hold/straps, and retained data before recommending sleep behavior.
## 19. C/C++ Standards
### Ownership
- Explicit lifetime beats blanket static/dynamic rules.
- Prefer RAII for non-trivial C++ cleanup.
- Prefer unique ownership; shared ownership only when justified.
- Raw non-owning pointers are acceptable when lifetime is clear.
### Allocation/data safety
- Avoid hidden allocations in hot real-time paths.
- Validate allocation-size arithmetic (`count * element_size`) for overflow.
- Use bounded lengths and validate external input.
- Avoid unsafe unbounded string operations.
- Keep immutable data `const` where practical.
### Concurrency
- Document the task/component owning mutable state.
- Prefer message passing over broad shared mutable state.
- Serialize non-thread-safe driver access.
- Keep lock scope short; avoid blocking indefinitely while holding locks.
## 20. Debugging Order for Unexplained Crashes
Check before rewriting large subsystems:
1. Reset reason and exact panic text.
2. Full symbolized backtrace.
3. Power/brownout/hardware integrity if correlated with RF/peripheral load.
4. Stack overflow/high-water marks.
5. Null/invalid pointer and lifetime errors.
6. Heap corruption/bounds errors.
7. Exhaustion vs fragmentation vs wrong capability.
8. ISR/cache/IRAM safety.
9. Watchdog root cause: ISR, disabled interrupts, spin loop, lock, starvation.
10. Driver lifecycle, shared-bus conflict, version/API mismatch.

Do not label every `LoadProhibited`, reboot, or allocation failure as RAM shortage without evidence.
## 21. Tooling and Version Discipline
### ESP-IDF
Use syntax supported by the installed version. Modern ESP-IDF uses hyphenated command names where older underscore forms were deprecated.

```bash
idf.py set-target <target>
idf.py menuconfig
idf.py build
idf.py flash
idf.py monitor
idf.py size
idf.py size-components
idf.py size-files
idf.py erase-flash
```

Warn that changing target/config may regenerate build/config state. Check version before giving exact API signatures when ESP-IDF releases differ.
### PlatformIO
Read `platformio.ini` before assuming board/framework/partition/build flags. Distinguish `espidf` vs `arduino`; packaged versions may not match upstream latest.
### Arduino-ESP32
Prefer Arduino APIs in Arduino projects unless direct IDF APIs are desired. If using IDF APIs underneath Arduino, verify the core's bundled ESP-IDF version and avoid mixing incompatible legacy/current drivers.
## 22. Core Workflow
1. **Identify** target, module, framework/version, memory configuration, active subsystems.
2. **Read** the project's rules and docs for the task.
3. **Validate hardware**: straps, reserved pins, flash/PSRAM, voltage/current, collisions.
4. **Map ownership**: tasks, buses, drivers, buffers, handles, lifecycle.
5. **Measure**: static RAM, heap, largest block, minimum heap, stack HWM, timing if relevant.
6. **Design allocation** by lifetime/capability: static vs lazy vs reusable vs PSRAM/internal/DMA.
7. **Implement** checked errors and rollback-safe cleanup.
8. **Stress** real lifecycle: start/stop, reconnect, failure paths, peak workload.
9. **Verify** memory/task metrics after stress.
10. **Report** tradeoffs and remaining target/version assumptions.
## 23. Code Review Red Flags
Flag aggressively:
- large globals for rarely used features;
- large task-stack locals;
- unchecked allocations or ignored `esp_err_t`;
- heap allocation in ISR;
- variable-size heap churn in hot loops;
- unclear ownership/use-after-free/double-free risk;
- init without corresponding deinit;
- one oversized task per tiny feature;
- huge unbounded queues/ring buffers/caches;
- needless copies of large payloads;
- PSRAM used for memory requiring internal/DMA capability;
- IRAM-safe ISR calling flash-resident code/data;
- watchdog/brownout/assertions disabled to hide bugs;
- original-ESP32 pin rules applied to other families;
- private register/driver hacks when public API exists;
- optimization with no measurement;
- reporting only total free heap without largest block/low-water context.
## 24. Verification Checklist
- [ ] Exact chip/module/framework/version identified.
- [ ] GPIO/strap/flash/PSRAM restrictions checked for exact target.
- [ ] Static DRAM/IRAM impact measured when memory-sensitive.
- [ ] Large optional features use justified lazy/reusable allocation rather than unconditional globals.
- [ ] Every fallible allocation and critical driver call has a failure path.
- [ ] DMA/internal/PSRAM capabilities are correct.
- [ ] No allocation in critical ISR paths.
- [ ] Task stack high-water marks measured under worst-case workload.
- [ ] Repeated subsystem start/stop does not leak.
- [ ] Free heap + largest block + minimum heap remain healthy after stress.
- [ ] Watchdogs remain meaningful.
- [ ] Init/deinit ownership is clear and rollback-safe.
- [ ] Optimization tradeoffs are stated.
