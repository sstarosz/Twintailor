#include "Spread.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <exception>
#include <mutex>
#include <vector>

#include <immintrin.h>

namespace twintailor::sim {
namespace {

// One call of spread(). Its pieces are cut into shares, one for each thread, which does its own share first and then what
// is left of the others'. So a thread gets the same pieces again from one call to the next, and finds what they are about in
// its core's own memory: taken by whoever came first, the parts of a cloth went from core to core all through a step, and
// three cores were no faster than one.
struct Job {
    std::size_t count;
    void (*call)(const void*, std::size_t);
    const void* work;
    std::size_t shares = std::clamp<std::size_t>(threadsToUse(), 1, mostShares);
    std::once_flag once{};
    std::exception_ptr failed{};

    static constexpr std::size_t mostShares = 16;
    struct Next {
        std::atomic<std::size_t> begun{0};                     // how many pieces of the share are
        std::array<char, 64 - sizeof(std::size_t)> between{};  // so that no two shares count on one cache line
    };
    static_assert(sizeof(Next) == 64);
    std::array<Next, mostShares> next{};

    // `thread` says whose share is done first: 0 is the caller's.
    void take(std::size_t thread) {
        try {
            for (std::size_t k = 0; k < shares; ++k) {
                const std::size_t share = (thread + k) % shares, from = count * share / shares, end = count * (share + 1) / shares;
                for (std::size_t i = from + next[share].begun++; i < end; i = from + next[share].begun++) call(work, i);
            }
        } catch (...) {
            std::call_once(once, [&] { failed = std::current_exception(); });
            for (Next& one : next) one.begun = count;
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
            if (keptAwake.load(std::memory_order_relaxed) == 0) return;
            std::this_thread::yield();
        }
        for (int k = 0; k < 16 && !come(); ++k) _mm_pause();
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
            for (std::size_t k = 1; k < threadsToUse(); ++k) threads_.emplace_back([this, k] { serve(k); });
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
        const std::unique_lock oneAtATime(busy_, std::try_to_lock);
        if (!oneAtATime) return false;
        job_ = &job;
        ++round_;
        round_.notify_all();
        job.take(0);
        // A worker says it is at work before it looks for the job, and the job is taken away before who is at work is
        // looked at: one that is late finds no job, and one that found it is waited for.
        job_ = nullptr;
        lookFor([&] { return atWork_ == 0; });
        for (std::size_t some = atWork_; some != 0; some = atWork_) atWork_.wait(some);
        return true;
    }

private:
    void serve(std::size_t thread) {
        for (std::size_t seen = 0; !quit_;) {
            lookFor([&] { return round_ != seen; });
            round_.wait(seen);
            seen = round_;
            ++atWork_;
            if (Job* const job = job_) job->take(thread);
            if (--atWork_ == 0) atWork_.notify_all();
        }
    }
    void sendAway() {
        quit_ = true;
        ++round_;
        round_.notify_all();
    }

    std::atomic<std::size_t> round_{0};  // counts the jobs
    std::atomic<Job*> job_{nullptr};
    std::atomic<bool> quit_{false};
    // Between round_, which the workers look at, and atWork_, which they write: on one cache line each write would
    // disturb those that look.
    std::mutex busy_;  // held by the call the workers are on
    std::vector<std::jthread> threads_;
    std::atomic<std::size_t> atWork_{0};
};

} // namespace

CoresAwake::CoresAwake() { ++keptAwake; }
CoresAwake::~CoresAwake() { --keptAwake; }

void spreadOverWorkers(std::size_t count, void (*call)(const void*, std::size_t), const void* work, WhenBusy whenBusy) {
    Job job{count, call, work};
    if (count <= 1 || threadsToUse() <= 1) {
        job.take(0);
    } else {
        static Workers workers;
        if (workers.work(job)) {
            // done
        } else if (whenBusy == WhenBusy::WorkAlone) {
            job.take(0);
        } else {
            std::vector<std::jthread> others;
            for (std::size_t k = 1; k < std::min(threadsToUse(), count); ++k) others.emplace_back([&job, k] { job.take(k); });
            job.take(0);
        }  // the others are waited for as they go
    }
    if (job.failed) std::rethrow_exception(job.failed);
}

} // namespace twintailor::sim
