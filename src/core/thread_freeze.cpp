#include "core/thread_freeze.h"

#include <cwchar>

namespace core {

ThreadFreezeLock::ThreadFreezeLock(DWORD waitMilliseconds) {
    wchar_t name[64] = {};
    swprintf_s(name, L"Local\\GtaSaMinHookFreeze-%lu", GetCurrentProcessId());
    mutex_ = CreateMutexW(nullptr, FALSE, name);
    if (!mutex_) {
        error_ = GetLastError();
        return;
    }
    const DWORD wait = WaitForSingleObject(mutex_, waitMilliseconds);
    held_ = wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
    if (!held_) {
        error_ = wait == WAIT_FAILED ? GetLastError() : wait;
    }
}

ThreadFreezeLock::~ThreadFreezeLock() {
    if (held_) {
        ReleaseMutex(mutex_);
    }
    if (mutex_) {
        CloseHandle(mutex_);
    }
}

}  // namespace core
