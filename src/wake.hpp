#pragma once

namespace fit {

// One worker consumes notifications from the UI. Multiple events may coalesce.
class Wake {
public:
    Wake();
    ~Wake();
    Wake(const Wake&) = delete;
    Wake& operator=(const Wake&) = delete;
    void signal() const;
    bool take() const;
#ifdef _WIN32
    void* handle;
#else
    int handle;
#endif
};

} // namespace fit
