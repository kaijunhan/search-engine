#pragma once

#include <string>
#include <vector>
#include <optional>

class Crawler {
  public:
    /**
    * @REQUIRES: input is a valid URL to be crawled
    * @MODIFIES: does not modify anything
    * @EFFECTS: crawl specified link via HTTPS and TCP
    * @RETURNS: a buffer containing all of the contents of the HTML page crawled
    */
    std::optional<std::vector<char>> crawl(const std::string &link);

  private:
    class LinkFilter {
      public:
        /**
         * @EFFECT: Check if a link is desired, i.e. valid, not .png, no porn words etc.
         */
        bool isDesired(const std::string &link);
    };
};