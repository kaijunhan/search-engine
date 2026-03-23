#pragma once

#include "StringLib.h"
#include <cstdint>

class Crawler {

  private:
    const static uint32_t redirect_limit = 5;
    

  public:
    Self::string failure_reason;

    /**
     * @REQUIRES: input is a valid URL to be crawled
     * @MODIFIES: does not modify anything
     * @EFFECTS: crawl specified link via HTTPS and TCP
     * @RETURNS: a buffer containing all of the contents of the HTML page crawled
     */
    Self::string crawl(const Self::string &link);
};