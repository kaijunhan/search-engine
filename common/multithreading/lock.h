#pragma once
#include <pthread.h>

namespace Self {
    class CV;

    class Mutex {
      public:
        Mutex() { pthread_mutex_init(&m, NULL); }
        ~Mutex() { pthread_mutex_destroy(&m); }
        inline void lock() { pthread_mutex_lock(&m); }
        inline void unlock() { pthread_mutex_unlock(&m); }
        inline bool tryLock() { return pthread_mutex_trylock(&m) == 0; }

        Mutex(const Mutex &) = delete;
        Mutex &operator=(const Mutex &) = delete;

      private:
        pthread_mutex_t m;
        friend CV; // to allow access to underlying <m>
    };

    class CV {
      public:
        CV() { pthread_cond_init(&cv, NULL); }
        ~CV() { pthread_cond_destroy(&cv); }
        inline void wait(Mutex &mut) {
            pthread_mutex_t &nativeMutex = mut.m;
            pthread_cond_wait(&cv, &nativeMutex);
        }
        inline void signal() { pthread_cond_signal(&cv); }
        inline void broadcast() { pthread_cond_broadcast(&cv); }

        CV(const CV &) = delete;
        CV &operator=(const CV &) = delete;

      private:
        pthread_cond_t cv;
    };

    class LockGuard {
      public:
        enum AdoptTag : bool { Adopt };
        LockGuard(Mutex &mut) : m(mut) { lock(); }
        LockGuard(Mutex &mut, AdoptTag) : m(mut) {}
        ~LockGuard() { unlock(); }

        LockGuard(const LockGuard &) = delete;
        LockGuard &operator=(const LockGuard &) = delete;

        inline void lock() { m.lock(); }
        inline void unlock() { m.unlock(); }

      private:
        Mutex &m;
    };

} // namespace Self