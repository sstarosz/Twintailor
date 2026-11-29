#pragma once
// Work spread over the cores, for the library's own use.
//
//   spread(pieces.size(), [&](std::size_t i) { read(pieces[i]); });

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <exception>
#include <mutex>
#include <thread>
#include <vector>

namespace twintailor::sim {

// All the cores but one, which is left for the window.
inline std::size_t threadsToUse() {
    const unsigned cores = std::thread::hardware_concurrency();
    return cores > 2 ? cores - 1 : 1;
}

// Calls work(0) ... work(count - 1), each once, on threads that take the next
// as they finish one, and returns when all are done. If one throws (out of
// memory), no more are begun, and the first error comes out here, on the
// caller's thread: one that left another thread would end the program.
template <class Work>
void spread(std::size_t count, const Work& work) {
    std::atomic<std::size_t> next{0};
    std::once_flag once;
    std::exception_ptr failed;
    const auto take = [&] {
        try {
            for (std::size_t i = next++; i < count; i = next++) work(i);
        } catch (...) {
            std::call_once(once, [&] { failed = std::current_exception(); });
            next = count;
        }
    };
    {
        std::vector<std::jthread> others;
        for (std::size_t k = 1; k < std::min(threadsToUse(), count); ++k) others.emplace_back(take);
        take();
    }  // the others are waited for as they go
    if (failed) std::rethrow_exception(failed);
}

} // namespace twintailor::sim
