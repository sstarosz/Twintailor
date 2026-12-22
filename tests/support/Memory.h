#pragma once

// std::free, in a file of its own: GCC, seeing it inlined where a test's own operator delete is used, takes it for a
// mismatch with operator new and warns.
void giveBack(void* memory) noexcept;
