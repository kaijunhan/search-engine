#pragma once

#include "StringLib.h"
#include "VectorLib.h"
#include "ranker.h"
#include "smart_ptr.h"
#include <optional>
#include <sys/types.h>

struct SharedState;

struct SearchQuery {
    Self::string key;
    Self::string value;
};

bool read_request_line(int talk_socket, Self::string &request_line);

Self::vector<SearchQuery> parse_query_items(Self::string search_query);

std::optional<Self::string> decode_query_value(const Self::vector<SearchQuery> &query_items,
                                               const char *key);

Self::string build_response_body(const Self::string &query, const size_t total_matches,
                                 Self::vector<Self::UniquePtr<RankedDocument>> &&results);

Self::vector<Self::string> get_index_chunk_files(const Self::string &root_directory);

int HexLiteralCharacter(char c);

Self::string UnencodeUrlEncoding(const Self::string &path);

bool SafePath(const char *path);

void sendall(int sock, Self::string &msg);