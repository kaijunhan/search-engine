#pragma once

#include "Common.h"
#include "HashTable.h"
#include "StringLib.h"
#include <cstdint>

struct CrawlResult {
    enum class Type { Error, Content, Redirect } type;
    Self::string data;

    CrawlResult() : type(Type::Error), data() {};
    CrawlResult(Type t, Self::string &&d) : type(t), data(std::move(d)) {};
};

class Crawler {

  private:
    static constexpr uint32_t redirect_limit = 5;
    static constexpr auto num_file_extensions = 64;
    Self::HashTable<Self::string_view, bool> ban_list;

  public:
    Self::string failure_reason;

    Crawler()
        : ban_list([](const Self::string_view &a, const Self::string_view &b) { return a == b; },
                   [](const Self::string_view &key) { return strHash(key); }, num_file_extensions) {

        for (const auto &ext :
             {".3g2",  ".3gp",   ".7z",    ".aac",  ".abw",  ".arc",  ".avi",  ".azw",
              ".bin",  ".bz",    ".bz2",   ".csh",  ".css",  ".csv",  ".doc",  ".docx",
              ".eot",  ".epub",  ".gif",   ".ico",  ".ics",  ".jar",  ".jpeg", ".jpg",
              ".js",   ".json",  ".mid",   ".midi", ".mpeg", ".mpkg", ".odp",  ".ods",
              ".odt",  ".oga",   ".ogv",   ".ogx",  ".otf",  ".pdf",  ".png",  ".ppt",
              ".pptx", ".rar",   ".rtf",   ".sh",   ".svg",  ".swf",  ".tar",  ".tif",
              ".tiff", ".ts",    ".ttf",   ".vsd",  ".wav",  ".weba", ".webm", ".webp",
              ".woff", ".woff2", ".xhtml", ".xls",  ".xlsx", ".xml",  ".xul",  ".zip"}) {
            ban_list[ext] = true;
        }
    }

    /**
     * @REQUIRES: input is a valid URL to be crawled
     * @MODIFIES: does not modify anything
     * @EFFECTS: crawl specified link via HTTPS and TCP
     * @RETURNS: a buffer containing all of the contents of the HTML page crawled
     */
    Self::string crawl(const Self::string &link);
};