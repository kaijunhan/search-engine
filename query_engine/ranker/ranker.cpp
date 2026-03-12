#include <ranker.h>

extern uint64_t timelimit;

struct SleepFlag {
    bool sleep_flag;
    Mutex *sleep_flag_mutex;
};

uint32_t calculate_score(PageObject &page) {

    return 0;
}

void* start_timer(void *arg) {
    if(timelimit > 0) {
        sleep(timelimit);
        auto flag = reinterpret_cast<SleepFlag*>(arg);

        flag->sleep_flag_mutex->lock();
        flag->sleep_flag = true;
        flag->sleep_flag_mutex->unlock();
    }
    
}


Ranker::Ranker() : timelimit(0){};

Ranker::Ranker(uint64_t time_limit) : timelimit(time_limit){};



void Ranker::sort(Self::vector<PageObject> &pages) {

    SleepFlag flag;
    flag.sleep_flag = false;
    Mutex m;
    flag.sleep_flag_mutex = &m;

    pthread_t timer_thread;

    pthread_create(&timer_thread, NULL, start_timer, &flag);

    //TODO: Figure out whether or not we can get rid of using mutexes because we're only writing 1 byte
    m.lock();
    while(true) {
        m.unlock();



        m.lock();
    }


}

