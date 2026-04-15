#pragma once

#include "StringLib.h"
#include "VectorLib.h"
#include "ranker.h"
#include "smart_ptr.h"
#include <optional>
#include <sys/types.h>

struct SearchQuery;
struct SharedState;
struct RemoteRankedResult;

bool read_request_line(int talk_socket, Self::string &request_line);

Self::vector<SearchQuery> parse_query_items(Self::string search_query);

std::optional<Self::string> decode_query_value(const Self::vector<SearchQuery> &query_items,
                                               const char *key);

Self::string build_response_body(const size_t total_matches,
                                 Self::vector<Self::UniquePtr<RankedDocument>> &&results);

Self::vector<Self::string> get_index_chunk_files(const Self::string &index_location_path);

int HexLiteralCharacter(char c);

Self::string UnencodeUrlEncoding(const Self::string &path);

bool SafePath(const char *path);

void sendall(int sock, Self::string &msg);

bool parse_endpoint(const Self::string &endpoint, Self::string &host, Self::string &port);

Self::string url_encode_query_value(const Self::string &value);

void send_http_ok_response(int talk_socket, const Self::string &body);

void send_http_json_response(int talk_socket, const Self::string &body);

void send_http_error_response(int talk_socket, int status_code, const char *reason,
                              const Self::string &message);

bool parse_internal_body(const Self::string &body, size_t &total_matches,
                         Self::vector<RemoteRankedResult> &results);

Self::string build_internal_response_body(size_t total_matches,
                                          const Self::vector<RemoteRankedResult> &results,
                                          size_t top_k);

Self::string build_external_response_body(size_t total_matches,
                                          const Self::vector<RemoteRankedResult> &results,
                                          size_t top_k);

void print_cli_results(size_t total_matches, const Self::vector<RemoteRankedResult> &results,
                       size_t top_k);

bool execute_distributed_query(const Self::string &query, size_t requested_k,
                               size_t &total_matches,
                               Self::vector<RemoteRankedResult> &merged);