#include "Memory.h"

#include <cstdlib>

void giveBack(void* memory) noexcept { std::free(memory); }
