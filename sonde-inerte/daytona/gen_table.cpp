
#include "runtime/gen_support.h"
#include <cstdlib>
namespace gen {
bool has_code(uint32_t) { return false; }
void run(Env &) { std::abort(); }
uint64_t native_instructions() { return 0; }
}
