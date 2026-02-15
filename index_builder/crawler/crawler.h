#pragma once

#include <string>
#include <vector>

class Crawler {
  public:
    /*
    Requires: input is a valid URL to be crawled
    Modifies: does not modify anything
    Effects: crawl specified link via HTTPS and TCP
    Returns: a buffer containing all of the contents of the HTML page crawled
    */
    std::vector<char> crawl(const std::string &link);

  private:
    class LinkFilter {
      public:
        /**
         * @EFFECT: Check if a link is desired, i.e. valid, not .png, no porn words etc.
         */
        bool isDesired(const std::string &link);
    };
};