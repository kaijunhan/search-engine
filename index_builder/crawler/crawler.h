#pragma once

#include "StringLib.h"
#include "VectorLib.h"
#include "Robots.h"
#include <cstdint>

class Crawler {

  private:
    const static uint32_t redirect_limit = 5;
    Self::vector<Self::string> ban_list;

  public:
    Self::string failure_reason;

    Crawler() {
        ban_list = {".3g2",  ".3gp",   ".7z",    ".aac",  ".abw",  ".arc",  ".avi",  ".azw",
                    ".bin",  ".bz",    ".bz2",   ".csh",  ".css",  ".csv",  ".doc",  ".docx",
                    ".eot",  ".epub",  ".gif",   ".ico",  ".ics",  ".jar",  ".jpeg", ".jpg",
                    ".js",   ".json",  ".mid",   ".midi", ".mpeg", ".mpkg", ".odp",  ".ods",
                    ".odt",  ".oga",   ".ogv",   ".ogx",  ".otf",  ".pdf",  ".png",  ".ppt",
                    ".pptx", ".rar",   ".rtf",   ".sh",   ".svg",  ".swf",  ".tar",  ".tif",
                    ".tiff", ".ts",    ".ttf",   ".vsd",  ".wav",  ".weba", ".webm", ".webp",
                    ".woff", ".woff2", ".xhtml", ".xls",  ".xlsx", ".xml",  ".xul",  ".zip"};
    }

    /**
     * @REQUIRES: input is a valid URL to be crawled
     * @MODIFIES: does not modify anything
     * @EFFECTS: crawl specified link via HTTPS and TCP
     * @RETURNS: a buffer containing all of the contents of the HTML page crawled
     */
    Self::string crawl(const Self::string &link);
};