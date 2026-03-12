#pragma once
#include <VectorLib.h>
#include <StringLib.h>
#include <page_object.h>
#include <pthread.h>
#include <unistd.h>
#include <lock.h>

extern uint64_t timelimit = 0;

class Ranker {
  private:
    uint64_t timelimit;
    uint32_t calculate_score(PageObject &page);

  public:
    /*
    Set timelimit to how many seconds we want to run the ranker for.
    A timelimit of 0 means that the timelimit does NOT matter
    */
    Ranker();
    Ranker(uint64_t time_limit);

    ~Ranker();


    void sort(Self::vector<PageObject> &pages);


};