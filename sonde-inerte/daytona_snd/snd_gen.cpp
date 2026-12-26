
#include "runtime/snd_gen_support.h"
#include <cstdlib>
namespace sndgen {
bool has_code(uint32_t) { return false; }
void run(Env &) { std::abort(); }
uint64_t native_instructions() { return 0; }
}
