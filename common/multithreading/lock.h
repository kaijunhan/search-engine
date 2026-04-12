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

        // this is not very safe, but ideally mutexs shouldn't be moved around
        // needed for vector resizing to move construct
        Mutex(Mutex &&) { pthread_mutex_init(&m, NULL); }
        Mutex &operator=(Mutex &&) = delete; // unsafe: would destroy a potentially-waited-on mutex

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

        // this is not very safe, but ideally shouldn't be moved around
        // needed for vector resizing to move construct
        CV(CV &&) { pthread_cond_init(&cv, NULL); }
        CV &operator=(CV &&) = delete;

        inline bool wait_for(Mutex &mut, int timeout_ms) {
          timespec ts;
          clock_gettime(CLOCK_REALTIME, &ts);

          // Converts time in ms to (seconds, extra nanoseconds)
          ts.tv_sec += timeout_ms / 1000;
          ts.tv_nsec += (timeout_ms % 1000) * 1000000LL;
          if (ts.tv_nsec >= 1000000000LL) {
              // Necessary because tv_nsec already has a value and tv_nsec must be < 1 billion
              ts.tv_sec += 1;
              ts.tv_nsec -= 1000000000LL;
          }

          int rc = pthread_cond_timedwait(&cv, &mut.m, &ts);

          if (rc == 0) {
            // Woke by signal/broadcast
            return true;
          }
          return false;
        }

      private:
        pthread_cond_t cv;
    };

    class LockGuard {
      public:
        enum AdoptTag : bool { Adopt };
        LockGuard(Mutex &mut) : m(mut) { lock(); }
        LockGuard(Mutex &mut, AdoptTag) : m(mut), locked(true) {}
        ~LockGuard() {
            if (locked) {
                unlock();
            }
        }

        LockGuard(const LockGuard &) = delete;
        LockGuard &operator=(const LockGuard &) = delete;

        inline void lock() {
            m.lock();
            locked = true;
        }
        inline void unlock() {
            m.unlock();
            locked = false;
        }

      private:
        Mutex &m;
        bool locked = true;
    };

} // namespace Self