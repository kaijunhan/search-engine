#pragma once

#include "StringLib.h"

class Crawler {
  public:
    /**
     * @REQUIRES: input is a valid URL to be crawled
     * @MODIFIES: does not modify anything
     * @EFFECTS: crawl specified link via HTTPS and TCP
     * @RETURNS: a buffer containing all of the contents of the HTML page crawled
     */
    Self::string crawl(const Self::string &link);
};