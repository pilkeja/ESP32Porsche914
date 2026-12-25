// console.h - Node C USB console commands (step 3, docs/node_c.md).
//
//   help
//   immob status | arm | disarm | kill | release | clear
//   button set     (asks for the tap code on the next line, never echoed)
//   button clear
//   leds test      (one sweep on the shift light strip)
//   secret set | clear, phone add | list | clear, sms <number> <text>,
//   gps fix | last, modem status   (remote_task.h)
//
// The console is for the bench and development; anyone with USB access to
// Node C can also re-flash it. Secrets typed here are hashed at once and the
// line buffer is wiped; nothing secret is ever printed.
#pragma once

namespace console {

// Start the console task (reads Serial every 50 ms).
bool begin();

}  // namespace console
