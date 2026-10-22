#pragma once

#include <windows.h>

namespace core {

// Coordinates thread freezes across plugins in this process. No freeze is
// permitted when Held() is false; a failed acquisition never owns the mutex.
class ThreadFreezeLock {
public:
    explicit ThreadFreezeLock(DWORD waitMilliseconds = 10000);
    ~ThreadFreezeLock();

    ThreadFreezeLock(const ThreadFreezeLock&) = delete;
    ThreadFreezeLock& operator=(const ThreadFreezeLock&) = delete;

    bool Held() const { return held_; }
    DWORD Error() const { return error_; }

private:
    HANDLE mutex_ = nullptr;
    bool held_ = false;
    DWORD error_ = ERROR_SUCCESS;
};

}  // namespace core
