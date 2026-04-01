#pragma once

#include "StringLib.h"
#include "VectorLib.h"
#include <optional>
#include <sys/types.h>

struct SharedState;

struct SearchQuery {
	Self::string key;
	Self::string value;
};

const char *Mimetype(const Self::string filename);

bool read_request_line(int talk_socket, Self::string &request_line);

Self::vector<SearchQuery> parse_query_items(Self::string search_query);

std::optional<Self::string> decode_query_value(const Self::vector<SearchQuery> &query_items,
											   const char *key);

Self::string build_response_body(const Self::string &query, const SharedState &request_state);

Self::vector<Self::string> get_index_chunk_files(const Self::string &root_directory);

int HexLiteralCharacter(char c);

Self::string UnencodeUrlEncoding(const Self::string &path);

bool SafePath(const char *path);

off_t FileSize(int f);

void AccessDenied(int talkSocket);

void FileNotFound(int talkSocket);

void sendall(int sock, Self::string &msg);