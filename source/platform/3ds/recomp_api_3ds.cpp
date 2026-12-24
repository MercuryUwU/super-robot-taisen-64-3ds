// Host functions the 3DS build of Super Robot Taisen 64 provides beyond the
// runtime's (the generator's traps cover the Controller Pak internals the
// game never reaches with no pak present).
#include <cstdint>
#include "recomp.h"

extern "C" void recomp_syscall_handler(uint8_t*, recomp_context*, int32_t) {}
