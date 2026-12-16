// PORT (Linux): MSVC CRT shims, force-included on non-Windows builds
#pragma once
#ifndef _WIN32
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <strings.h>
#include <unistd.h>
inline int _stricmp(const char* a, const char* b) { return strcasecmp(a, b); }
inline int _strnicmp(const char* a, const char* b, size_t n) { return strncasecmp(a, b, n); }
inline int _fileno(FILE* f) { return fileno(f); }
inline int _dupenv_s(char** buf, size_t* len, const char* name) {
    const char* v = std::getenv(name);
    if (v == nullptr) { *buf = nullptr; if (len) *len = 0; return 0; }
    *buf = strdup(v);
    if (len) *len = std::strlen(v) + 1;
    return 0;
}
inline int localtime_s(struct tm* out, const time_t* t) { return localtime_r(t, out) ? 0 : EINVAL; }
inline int fopen_s(FILE** f, const char* name, const char* mode) {
    *f = std::fopen(name, mode);
    return *f ? 0 : errno;
}
extern int __argc;
extern char** __argv;
#endif
