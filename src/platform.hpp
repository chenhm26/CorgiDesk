#pragma once

#include <chrono>
#include <cstdint>
#ifdef _WIN32
#include <windows.h>
#else
#include <string.h>
#endif

namespace fit {

inline uint64_t ticks() {
#ifdef _WIN32
    return GetTickCount64();
#else
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
#endif
}

inline void eraseBytes(void* data, size_t size) {
#ifdef _WIN32
    SecureZeroMemory(data, size);
#else
    explicit_bzero(data, size);
#endif
}

} // namespace fit
