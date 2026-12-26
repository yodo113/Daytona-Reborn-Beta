
#include "runtime/tgp.h"
#include <cstdlib>
namespace rt::tgpgen {
const uint32_t program_crc32 = 0, program_words = 0;
void run(Tgp &, uint64_t) { std::abort(); }
}
