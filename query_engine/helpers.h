#pragma once

#include "StringLib.h"
#include <sys/types.h>

const char *Mimetype(const Self::string filename);

int HexLiteralCharacter(char c);

Self::string UnencodeUrlEncoding(const Self::string &path);

bool SafePath(const char *path);

off_t FileSize(int f);

void AccessDenied(int talkSocket);

void FileNotFound(int talkSocket);

void sendall(int sock, Self::string &msg);