// PORT (Linux): __argc / __argv filled from /proc/self/cmdline before main
#include "msvc_compat.hpp"
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
int __argc = 0;
char** __argv = nullptr;
namespace {
struct ArgInit {
    ArgInit() {
        static std::string data;
        static std::vector<char*> ptrs;
        std::ifstream f("/proc/self/cmdline", std::ios::binary);
        data.assign(std::istreambuf_iterator<char>(f), {});
        for (size_t i = 0; i < data.size();) {
            ptrs.push_back(&data[i]);
            i += std::strlen(&data[i]) + 1;
        }
        __argc = int(ptrs.size());
        ptrs.push_back(nullptr);
        __argv = ptrs.data();
    }
} gArgInit;
}
