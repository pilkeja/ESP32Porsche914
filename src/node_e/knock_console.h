// knock_console.h - Node E serial commands: knock status and settings.
//
//   help                      list the commands
//   knock                     status of both banks and the current settings
//   install <1|2> <on|off>    knock sensor fitted on bank 1 (cyl 1-2) / bank 2 (cyl 3-4)
//   window <start> <end>      listening window, crank degrees after the spark
//   filter <kHz>              band-pass centre (nearest chip setting)
//   bore <mm>                 set the filter from the cylinder bore
//   gain <g>                  0.111 to 2.0
//   threshold <ratio>         knock when the reading is this many x the background
//   rpm <min> <max>           monitor only in this speed range
//   defaults                  back to the defaults in config.h
//   wifi ..., ota ...         updates through Node A (src/node_update)
// Every change is checked, saved to NVS and used at once.
#pragma once

class KnockSensor;

namespace knock_console {

void begin(const KnockSensor* sensor);
void task(void*);

}  // namespace knock_console
