#include "Spread.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <exception>
#include <mutex>
#include <vector>

#include <immintrin.h>

#include <ctime>
#include <fstream>
#include <iterator>
#include <string>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif

namespace twintailor::sim {
Trial trial;
Trial::~Trial() {
    const char* file = std::getenv("TRIAL_STATS");
    if (file == nullptr || steps + fields == 0) {
        return;
    }
#ifdef _WIN32
    FILETIME a, b, k, u;
    GetProcessTimes(GetCurrentProcess(), &a, &b, &k, &u);
    const auto s = [](FILETIME t) { return static_cast<double>((static_cast<unsigned long long>(t.dwHighDateTime) << 32) | t.dwLowDateTime) * 1e-7; };
    const double cpu = s(k) + s(u);
    std::string line = GetCommandLineA();
#else
    const double cpu = static_cast<double>(std::clock()) / CLOCKS_PER_SEC;
    std::ifstream cmd("/proc/self/cmdline");
    std::string line((std::istreambuf_iterator<char>(cmd)), {});
#endif
    std::string clean;
    for (char c : line) { clean += c == '\0' || c == '\n' || c == '\r' || c == '\t' ? ' ' : c; }
    const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count();
    std::string out = std::to_string(wall) + "\t" + std::to_string(cpu) + "\t" + std::to_string(stepNs * 1e-9) + "\t" + std::to_string(steps.load()) + "\t" +
                      std::to_string(particleSteps.load()) + "\t" + std::to_string(fieldNs * 1e-9) + "\t" + std::to_string(fields.load()) + "\t" + std::to_string(started.load()) + "\t" + clean;
    out += "\t" + std::to_string(substeps) + "\t" + std::to_string(particleSubsteps);
    for (double part : parts) { out += "\t" + std::to_string(part * 1e-3); }
    out += "\n";
    std::ofstream(file, std::ios::app | std::ios::binary).write(out.data(), static_cast<std::streamsize>(out.size()));
}

namespace {

// One call of spread(): its pieces are taken one after another by whoever works on it.
struct Job {
    std::size_t count;
    void (*call)(const void*,
                 std::size_t);
    const void* work;
    std::atomic<std::size_t> next{0};
    std::once_flag once{};
    std::exception_ptr failed{};

    void take() {
        try {
            for (std::size_t i = next++; i < count; i = next++) {
                call(work, i);
            }
        } catch (...) {
            std::call_once(once, [&] { failed = std::current_exception(); });
            next = count;
        }
    }
};

// How many CoresAwake there are.
std::atomic<int> keptAwake{0};

// Waking a thread takes as long as a small piece of work: for this long one that has nothing to do looks again and
// again before it sleeps. While there is a CoresAwake it does not sleep after that, but lets any other thread that
// wants its core go first: without that, programs beside a running cloth wait for cores that do nothing.
constexpr std::chrono::microseconds awake{60};

// Waits without sleeping until `come`, or until it is time to sleep.
template <class Come>
void lookFor(const Come& come) {
    const auto until = std::chrono::steady_clock::now() + awake;
    while (!come()) {
        if (std::chrono::steady_clock::now() >= until) {
            if (keptAwake.load(std::memory_order_relaxed) == 0) {
                return;
            }
            std::this_thread::yield();
        }
        for (int k = 0; k < 16 && !come(); ++k) {
            _mm_pause();
        }
    }
}

// The program's workers: threads that wait for a job, work on it beside the caller, and wait again. They
// are the library's one piece of state that outlives a call; it is kept for speed (see Spread.h).
// No lock is taken to begin or end a job: with one, the workers would queue for it at every small piece of work.
class Workers {
public:
    // Out of memory while the threads are started, those started are told to go before they are waited for:
    // else waiting for them would never end.
    Workers() {
        try {
            for (std::size_t k = 1; k < threadsToUse(); ++k) {
                m_threads.emplace_back([this] { serve(); });
            }
        } catch (...) {
            sendAway();
            throw;
        }
    }
    ~Workers() { sendAway(); }  // the threads are waited for as they go
    Workers(const Workers&) = delete;
    Workers& operator=(const Workers&) = delete;

    // False, with nothing done, while the workers are busy with another job.
    bool work(Job& job) {
        const std::unique_lock oneAtATime(m_busy, std::try_to_lock);
        if (!oneAtATime) {
            return false;
        }
        m_job = &job;
        ++m_round;
        m_round.notify_all();
        job.take();
        // A worker says it is at work before it looks for the job, and the job is taken away before who is at work is
        // looked at: one that is late finds no job, and one that found it is waited for.
        m_job = nullptr;
        lookFor([&] { return m_atWork == 0; });
        for (std::size_t some = m_atWork; some != 0; some = m_atWork) {
            m_atWork.wait(some);
        }
        return true;
    }

private:
    void serve() {
        for (std::size_t seen = 0; !m_quit;) {
            lookFor([&] { return m_round != seen; });
            m_round.wait(seen);
            seen = m_round;
            ++m_atWork;
            if (Job* const job = m_job) {
                job->take();
            }
            if (--m_atWork == 0) {
                m_atWork.notify_all();
            }
        }
    }
    void sendAway() {
        m_quit = true;
        ++m_round;
        m_round.notify_all();
    }

    std::atomic<std::size_t> m_round{0};  // counts the jobs
    std::atomic<Job*> m_job{nullptr};
    std::atomic<bool> m_quit{false};
    // Between m_round, which the workers look at, and m_atWork, which they write: on one cache line each write would
    // disturb those that look.
    std::mutex m_busy;  // held by the call the workers are on
    std::vector<std::jthread> m_threads;
    std::atomic<std::size_t> m_atWork{0};
};

}  // namespace

namespace { const bool trialSleeps = std::getenv("TRIAL_SLEEP") != nullptr; }
CoresAwake::CoresAwake() { keptAwake += trialSleeps ? 0 : 1; }
CoresAwake::~CoresAwake() { keptAwake -= trialSleeps ? 0 : 1; }

void spreadOverWorkers(std::size_t count,
                       void (*call)(const void*, std::size_t),
                       const void* work,
                       WhenBusy whenBusy) {
    Job job{count, call, work};
    if (count <= 1 || threadsToUse() <= 1) {
        job.take();
    } else {
        static Workers workers;
        if (workers.work(job)) {
            // done
        } else if (whenBusy == WhenBusy::WorkAlone) {
            job.take();
        } else {
            std::vector<std::jthread> others;
            for (std::size_t k = 1; k < std::min(threadsToUse(), count); ++k) {
                ++trial.started;
                others.emplace_back([&] { job.take(); });
            }
            job.take();
        }  // the others are waited for as they go
    }
    if (job.failed) {
        std::rethrow_exception(job.failed);
    }
}

}  // namespace twintailor::sim
