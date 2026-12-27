#pragma once
// Work spread over the cores, for the library's own use.
//
//   spread(pieces.size(), [&](std::size_t i) { read(pieces[i]); });

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <thread>

namespace twintailor::sim {

// All the cores but one, which is left for the window. The system is asked once: on Linux an answer takes microseconds, and a
// step of the cloth asks thousands of times.
inline std::size_t threadsToUse() {
    static const unsigned cores = std::getenv("TRIAL_ONE") != nullptr ? 1 : std::thread::hardware_concurrency();
    return cores > 2 ? cores - 1 : 1;
}

// What a call does while the workers are busy with another.
enum class WhenBusy : std::uint8_t {
    StartThreads,  // for work far longer than starting a thread takes, half a millisecond
    WorkAlone,     // on the caller's thread
};

// Trial only: what a program spent its time on, written at its end to the file TRIAL_STATS names.
struct Trial {
    std::atomic<long long> stepNs{0}, steps{0}, particleSteps{0}, fieldNs{0}, fields{0}, started{0};
    std::array<double, 24> parts{};
    long long substeps = 0, particleSubsteps = 0;
    std::chrono::steady_clock::time_point from = std::chrono::steady_clock::now();
    ~Trial();
};
extern Trial trial;
struct TrialWatch {
    std::atomic<long long>& into;
    std::chrono::steady_clock::time_point from = std::chrono::steady_clock::now();
    ~TrialWatch() { into += std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - from).count(); }
};

// Calls call(work, 0) ... call(work, count - 1): what spread() hands its work to.
void spreadOverWorkers(std::size_t count,
                       void (*call)(const void*, std::size_t),
                       const void* work,
                       WhenBusy whenBusy);

// Calls work(0) ... work(count - 1), each once, on threads that take the next
// as they finish one, and returns when all are done. If one throws (out of
// memory), no more are begun, and the first error comes out here, on the
// caller's thread: one that left another thread would end the program.
//
// The threads are the program's workers, started once and kept: starting
// threads for each call costs half a millisecond, as much as a small piece of
// work takes. While they are busy with another call (one from another thread,
// or one from inside a piece of work), a call starts threads of its own.
template <class Work>
void spread(std::size_t count,
            const Work& work,
            WhenBusy whenBusy = WhenBusy::StartThreads) {
    spreadOverWorkers(count, [](const void* given, std::size_t i) { (*static_cast<const Work*>(given))(i); }, &work, whenBusy);
}

// While there is one, the workers do not sleep between two calls: for a run of many short ones, such as a step of the
// cloth. They use their cores all that time.
class CoresAwake {
public:
    CoresAwake();
    ~CoresAwake();
    CoresAwake(const CoresAwake&) = delete;
    CoresAwake& operator=(const CoresAwake&) = delete;
};

}  // namespace twintailor::sim
