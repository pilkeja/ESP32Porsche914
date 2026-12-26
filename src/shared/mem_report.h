// mem_report.h - One console line about free memory, for the periodic status
// output of any node.
#pragma once

namespace mem_report {

// "[MEM] internal free=..KiB lowest=..KiB ..." Call from one task only.
void print();

}  // namespace mem_report
