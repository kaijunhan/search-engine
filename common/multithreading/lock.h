#include <pthread.h>



class Mutex {
    pthread_mutex_t m;
public:
    Mutex() {
        pthread_mutex_init(&m, NULL);
    }

    ~Mutex() {
        pthread_mutex_destroy(&m);
    }

    void lock() {
        pthread_mutex_lock(&m);
    }

    void unlock() {
        pthread_mutex_unlock(&m);
    }
};

//TODO: Finish later
// class ConditionVariable {
//     pthread_cond_t cv;
// public:
//     ConditionVariable() {
//         pthread_cond_init(&cv, NULL);
//     }

//     ~ConditionVariable() {
//         pthread_cond_destroy(&cv);
//     }


// };

class LockGuard
{
    Mutex m;

public:
    LockGuard(pthread_mutex_t &mut) : m()
    {
        m.lock();
    }
    ~LockGuard()
    {
        m.unlock();
    }
};


/*
IMPORTANT: THIS IS ONLY SAFE TO USE FOR SOMETHING THAT IS AN INTEGER 
OR INTEGER-LIKE
*/
template <typename T> class AtomicPrimitive {
private:
    Mutex m;
    T val;
public:
    AtomicPrimitive(T v) : m(), val(v){};

    T get() {
        m.lock();
        T ret_val = v;
        m.unlock();
        return ret_val;
    }

    void operator+=(T v) {
        m.lock();
        val += v;
        m.unlock();
    }
};