// worker_pool.h - realtime-safe job pool that spreads voice rendering across spare CPU cores.
// Copied from SynthSike (DumaDos) and extended with the process-wide SharedPool.
//
// SPDX-License-Identifier: MIT
//
// How it works
//   * start() (called from prepare(), NOT from the audio thread) creates N worker threads.
//     Each sleeps on its own semaphore.
//   * run(fn, ctx, numJobs) is called from the audio thread. It publishes the job count in one
//     64-bit atomic word (generation | numJobs | next index), posts the semaphores of sleeping
//     workers (a non-blocking futex wake on Linux), then the audio thread claims and runs jobs
//     itself too. It returns when every job has completed, spinning (with a CPU "yield" hint) only
//     for jobs a worker is still finishing. No allocation, no locks, no system call that blocks.
//   * Jobs are claimed with fetch_add, so whichever thread is free takes the next one: if a worker
//     wakes late the audio thread simply does more of the work itself.
//   * On Linux the first run() records the audio thread's scheduling policy; each worker then
//     raises itself to SCHED_FIFO one priority step below it (if the OS allows), so the MPC's
//     UI and disk threads cannot pre-empt a half-finished voice.
//
// NoctoSynth: ONE pool for the whole MPC process (SharedPool at the end of this file). Every
// NoctoSynth instance uses the same worker threads, so several instances do not each start six
// threads that fight over the cores. If two instances ever render at the same moment (a host with
// more than one audio thread), the second one simply runs its own jobs itself: run() never waits
// for another instance.

#ifndef NOCTO_WORKER_POOL_H
#define NOCTO_WORKER_POOL_H

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <mutex>

#if defined(_WIN32)
  #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
  #endif
  #include <windows.h>
#elif defined(__APPLE__)
  #include <dispatch/dispatch.h>
  #include <pthread.h>
  #include <time.h>
  #include <unistd.h>
#else
  #include <cerrno>
  #include <pthread.h>
  #include <sched.h>
  #include <semaphore.h>
  #include <time.h>
  #include <unistd.h>
#endif

namespace ncs {

// ---------------------------------------------------------------------------------------------
// Tiny platform layer: semaphore, thread, sleep, CPU count, spin hint.
// ---------------------------------------------------------------------------------------------
class Semaphore
{
public:
#if defined(_WIN32)
    Semaphore() { h_ = CreateSemaphoreW(nullptr, 0, 0x7fffffff, nullptr); }
    ~Semaphore() { if (h_) CloseHandle(h_); }
    void post() { ReleaseSemaphore(h_, 1, nullptr); }
    void wait() { WaitForSingleObject(h_, INFINITE); }
private:
    HANDLE h_ = nullptr;
#elif defined(__APPLE__)
    Semaphore() { s_ = dispatch_semaphore_create(0); }
    ~Semaphore() { if (s_) dispatch_release(s_); }
    void post() { dispatch_semaphore_signal(s_); }
    void wait() { dispatch_semaphore_wait(s_, DISPATCH_TIME_FOREVER); }
private:
    dispatch_semaphore_t s_ = nullptr;
#else
    Semaphore() { sem_init(&s_, 0, 0); }
    ~Semaphore() { sem_destroy(&s_); }
    void post() { sem_post(&s_); }
    void wait() { while (sem_wait(&s_) != 0 && errno == EINTR) {} }
private:
    sem_t s_;
#endif
    Semaphore(const Semaphore&) = delete;
    Semaphore& operator=(const Semaphore&) = delete;
};

class Thread
{
public:
    typedef void (*Entry)(void*);
    bool start(Entry fn, void* arg)
    {
        fn_ = fn; arg_ = arg;
#if defined(_WIN32)
        h_ = CreateThread(nullptr, 256 * 1024, &Thread::trampoline, this, 0, nullptr);
        return h_ != nullptr;
#else
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setstacksize(&attr, 256 * 1024);
        started_ = pthread_create(&t_, &attr, &Thread::trampoline, this) == 0;
        pthread_attr_destroy(&attr);
        return started_;
#endif
    }
    void join()
    {
#if defined(_WIN32)
        if (h_) { WaitForSingleObject(h_, INFINITE); CloseHandle(h_); h_ = nullptr; }
#else
        if (started_) { pthread_join(t_, nullptr); started_ = false; }
#endif
    }
private:
#if defined(_WIN32)
    static DWORD WINAPI trampoline(LPVOID p) { Thread* t = static_cast<Thread*>(p); t->fn_(t->arg_); return 0; }
    HANDLE h_ = nullptr;
#else
    static void* trampoline(void* p) { Thread* t = static_cast<Thread*>(p); t->fn_(t->arg_); return nullptr; }
    pthread_t t_;
    bool started_ = false;
#endif
    Entry fn_ = nullptr;
    void* arg_ = nullptr;
};

inline void sleepMs(int ms)
{
#if defined(_WIN32)
    Sleep((DWORD)ms);
#else
    timespec ts; ts.tv_sec = ms / 1000; ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    while (nanosleep(&ts, &ts) != 0) {}
#endif
}

inline int numCpus()
{
#if defined(_WIN32)
    SYSTEM_INFO si; GetSystemInfo(&si); return (int)si.dwNumberOfProcessors;
#else
    long n = sysconf(_SC_NPROCESSORS_ONLN); return n > 0 ? (int)n : 1;
#endif
}

inline void cpuRelax()
{
#if defined(__aarch64__) || defined(__arm__)
    __asm__ __volatile__("yield");
#elif defined(__x86_64__) || defined(__i386__) || defined(_M_X64)
    __builtin_ia32_pause();
#endif
}

inline uint64_t nowNs()
{
    return (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

// ---------------------------------------------------------------------------------------------
// The pool
// ---------------------------------------------------------------------------------------------
class WorkerPool
{
public:
    typedef void (*JobFn)(void* ctx, int job);
    static constexpr int kMaxWorkers = 6;

    // Priority status, for the on-screen CPU readout.
    enum class Rt { Unknown, Ok, Failed, HostNotRealtime };

    ~WorkerPool() { stop(); }

    // Not realtime: creates the threads. Safe to call more than once (later calls do nothing).
    void start(int wantWorkers)
    {
        if (started_) return;
        started_ = true;
        if (wantWorkers > kMaxWorkers) wantWorkers = kMaxWorkers;
        quit_.store(false, std::memory_order_relaxed);
        for (int i = 0; i < wantWorkers; ++i)
        {
            Worker& w = workers_[numWorkers_];
            w.pool = this;
            w.sleeping.store(false, std::memory_order_relaxed);
            w.rtState.store(0, std::memory_order_relaxed);
            w.priorityGenSeen = ~0u;                     // a new thread: apply the priority again
            if (w.thread.start(&WorkerPool::workerMain, &w)) ++numWorkers_;
            else break;
        }
    }

    // Not realtime: wakes and joins every worker.
    void stop()
    {
        if (!started_) return;
        quit_.store(true, std::memory_order_release);
        for (int i = 0; i < numWorkers_; ++i) workers_[i].sem.post();
        for (int i = 0; i < numWorkers_; ++i) workers_[i].thread.join();
        numWorkers_ = 0;
        started_ = false;
    }

    int numWorkers() const { return numWorkers_; }

    // Call once from the audio thread (it records that thread's scheduling class for the workers).
    void captureCallerPriority()
    {
#if defined(__linux__)
        int policy = 0; sched_param sp; std::memset(&sp, 0, sizeof(sp));
        if (pthread_getschedparam(pthread_self(), &policy, &sp) == 0)
        {
            hostPolicy_.store(policy, std::memory_order_relaxed);
            hostPriority_.store(sp.sched_priority, std::memory_order_relaxed);
            priorityGen_.fetch_add(1, std::memory_order_release);
        }
#endif
    }

    Rt realtimeStatus() const
    {
        if (numWorkers_ == 0) return Rt::Unknown;
        int ok = 0, failed = 0, notRt = 0;
        for (int i = 0; i < numWorkers_; ++i)
        {
            int s = workers_[i].rtState.load(std::memory_order_relaxed);
            ok += s == 1; failed += s == 2; notRt += s == 3;
        }
        if (failed) return Rt::Failed;
        if (notRt) return Rt::HostNotRealtime;
        if (ok == numWorkers_) return Rt::Ok;
        return Rt::Unknown;
    }

    // Total nanoseconds the workers have spent running jobs (for the CPU readout).
    uint64_t workerBusyNs() const
    {
        uint64_t t = 0;
        for (int i = 0; i < numWorkers_; ++i) t += workers_[i].busyNs.load(std::memory_order_relaxed);
        return t;
    }

    // REALTIME: runs fn(ctx, 0..numJobs-1) across the caller and the workers; returns when all are done.
    void run(JobFn fn, void* ctx, int numJobs)
    {
        if (numJobs <= 0) return;
        // Inline when there is nothing to share the work with, or when another instance is using the
        // pool right now (busy_ is a try-lock: taken with one atomic exchange, never waited for).
        if (numWorkers_ == 0 || numJobs == 1 || busy_.exchange(true, std::memory_order_acq_rel))
        {
            for (int j = 0; j < numJobs; ++j) fn(ctx, j);
            return;
        }
        fn_ = fn;
        ctx_ = ctx;
        completed_.store(0, std::memory_order_relaxed);
        gen_ = (gen_ + 1) & 0xFFFFu;
        claim_.store(((uint64_t)gen_ << 48) | ((uint64_t)(unsigned)numJobs << 32), std::memory_order_release);

        int wake = numJobs - 1 < numWorkers_ ? numJobs - 1 : numWorkers_;
        for (int i = 0; i < numWorkers_ && wake > 0; ++i)
            if (workers_[i].sleeping.exchange(false, std::memory_order_acq_rel)) { workers_[i].sem.post(); --wake; }

        work();
        while (completed_.load(std::memory_order_acquire) < numJobs) cpuRelax();
        busy_.store(false, std::memory_order_release);
    }

private:
    struct Worker
    {
        WorkerPool* pool = nullptr;
        Thread thread;
        Semaphore sem;
        std::atomic<bool> sleeping{false};
        std::atomic<uint64_t> busyNs{0};
        std::atomic<int> rtState{0};     // 0 unknown, 1 SCHED_FIFO ok, 2 failed, 3 host thread not realtime
        unsigned priorityGenSeen = 0;
    };

    // Claims jobs until none are left. Returns how many this thread ran.
    int work()
    {
        int done = 0;
        for (;;)
        {
            const uint64_t w = claim_.fetch_add(1, std::memory_order_acq_rel);
            const uint32_t idx = (uint32_t)w;
            const uint32_t n = (uint32_t)(w >> 32) & 0xFFFFu;
            if (idx >= n) break;
            fn_(ctx_, (int)idx);
            ++done;
        }
        if (done) completed_.fetch_add(done, std::memory_order_release);
        return done;
    }

    static void workerMain(void* arg)
    {
        Worker& w = *static_cast<Worker*>(arg);
        WorkerPool& p = *w.pool;
        for (;;)
        {
            w.sleeping.store(true, std::memory_order_release);
            w.sem.wait();
            if (p.quit_.load(std::memory_order_acquire)) break;
            p.applyPriority(w);
            const uint64_t t0 = nowNs();
            if (p.work() > 0) w.busyNs.fetch_add(nowNs() - t0, std::memory_order_relaxed);
        }
    }

    void applyPriority(Worker& w)
    {
#if defined(__linux__)
        const unsigned gen = priorityGen_.load(std::memory_order_acquire);
        if (gen == w.priorityGenSeen) return;
        w.priorityGenSeen = gen;
        const int policy = hostPolicy_.load(std::memory_order_relaxed);
        const int prio = hostPriority_.load(std::memory_order_relaxed);
        if (policy != SCHED_FIFO && policy != SCHED_RR) { w.rtState.store(3, std::memory_order_relaxed); return; }
        sched_param sp; std::memset(&sp, 0, sizeof(sp));
        sp.sched_priority = prio > 1 ? prio - 1 : 1;
        w.rtState.store(pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp) == 0 ? 1 : 2, std::memory_order_relaxed);
#else
        (void)w;
#endif
    }

    Worker workers_[kMaxWorkers];
    int numWorkers_ = 0;
    bool started_ = false;
    std::atomic<bool> quit_{false};
    std::atomic<bool> busy_{false};      // an instance is dispatching jobs (see run)

    std::atomic<uint64_t> claim_{0};     // generation(16) | numJobs(16) | next index(32)
    std::atomic<int> completed_{0};
    uint32_t gen_ = 0;
    JobFn fn_ = nullptr;
    void* ctx_ = nullptr;

    std::atomic<int> hostPolicy_{0};
    std::atomic<int> hostPriority_{0};
    std::atomic<unsigned> priorityGen_{0};
};

// ---------------------------------------------------------------------------------------------
// The process-wide pool. acquire() and release() are NOT realtime (they lock, and start or stop
// threads): call them from prepare() and the destructor. The threads start with the first
// acquire() and stop when the last instance releases the pool.
// ---------------------------------------------------------------------------------------------
class SharedPool
{
public:
    static WorkerPool* acquire()
    {
        std::lock_guard<std::mutex> lock(mutex());
        if (refs()++ == 0)
        {
            int want = numCpus() - 2;                    // leave room for the MPC's own audio and UI threads
            want = want < 0 ? 0 : (want > WorkerPool::kMaxWorkers ? WorkerPool::kMaxWorkers : want);
            pool().start(want);
        }
        return &pool();
    }
    static void release()
    {
        std::lock_guard<std::mutex> lock(mutex());
        if (--refs() == 0) pool().stop();
    }

private:
    static WorkerPool& pool() { static WorkerPool p; return p; }
    static std::mutex& mutex() { static std::mutex m; return m; }
    static int& refs() { static int n = 0; return n; }
};

} // namespace ncs

#endif // NOCTO_WORKER_POOL_H
