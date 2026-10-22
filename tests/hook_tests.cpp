#include "hook_tests.h"

#include "core/hook.h"
#include "core/thread_freeze.h"
#include "test_support.h"

#include "MinHook.h"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cwchar>
#include <thread>

namespace tests {
namespace {

void FreezeName(wchar_t (&name)[64]) {
    swprintf_s(name, L"Local\\GtaSaMinHookFreeze-%lu", GetCurrentProcessId());
}

void TestAvailableLock() {
    const core::ThreadFreezeLock first(0);
    Check(first.Held() && first.Error() == ERROR_SUCCESS, "freeze: acquire available lock");
    const core::ThreadFreezeLock recursive(0);
    Check(recursive.Held(), "freeze: same-thread recursive acquisition retains ownership");
    Check(core::ApplyQueuedHooks(), "freeze: apply empty queue under acquired recursive lock");
}

void TestContendedLock() {
    const HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    const HANDLE release = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    Check(ready && release, "freeze: create contention synchronization events");
    if (!ready || !release) {
        if (ready) {
            CloseHandle(ready);
        }
        if (release) {
            CloseHandle(release);
        }
        return;
    }
    std::atomic<bool> held{false};
    std::thread owner([&] {
        const core::ThreadFreezeLock freeze;
        held = freeze.Held();
        SetEvent(ready);
        WaitForSingleObject(release, INFINITE);
    });
    Check(WaitForSingleObject(ready, 5000) == WAIT_OBJECT_0 && held,
          "freeze: another thread owns the process lock");
    {
        const core::ThreadFreezeLock denied(0);
        Check(!denied.Held() && denied.Error() == WAIT_TIMEOUT,
              "freeze: contended acquisition reports timeout without ownership");
    }
    Check(!core::ApplyQueuedHooks(), "freeze: hook apply refuses a contended lock");
    SetEvent(release);
    owner.join();
    CloseHandle(ready);
    CloseHandle(release);
    Check(core::ApplyQueuedHooks(), "freeze: hook apply succeeds after owner releases");
}

void TestCreationFailure() {
    wchar_t name[64] = {};
    FreezeName(name);
    const HANDLE event = CreateEventW(nullptr, TRUE, FALSE, name);
    Check(event != nullptr, "freeze: occupy mutex name with a different kernel object");
    if (!event) {
        return;
    }
    {
        const core::ThreadFreezeLock denied(0);
        Check(!denied.Held() && denied.Error() == ERROR_INVALID_HANDLE,
              "freeze: mutex creation failure never claims ownership");
    }
    Check(!core::ApplyQueuedHooks(), "freeze: hook apply refuses a failed mutex creation");
    CloseHandle(event);
    Check(core::ApplyQueuedHooks(), "freeze: released object name can be acquired again");
}

void TestAbandonedLock() {
    wchar_t name[64] = {};
    FreezeName(name);
    const HANDLE keepAlive = CreateMutexW(nullptr, FALSE, name);
    Check(keepAlive != nullptr, "freeze: retain mutex while owner thread exits");
    if (!keepAlive) {
        return;
    }
    std::atomic<bool> owned{false};
    std::thread owner([&] {
        owned = WaitForSingleObject(keepAlive, 5000) == WAIT_OBJECT_0;
        // Deliberately leave ownership behind on thread exit.
    });
    owner.join();
    Check(owned, "freeze: terminated thread actually owned the mutex");
    {
        const core::ThreadFreezeLock recovered(0);
        Check(recovered.Held(), "freeze: abandoned wait transfers ownership");
    }
    std::atomic<bool> available{false};
    std::thread next([&] {
        const core::ThreadFreezeLock freeze(0);
        available = freeze.Held();
    });
    next.join();
    Check(available, "freeze: recovered ownership released for a different thread");
    CloseHandle(keepAlive);
}

}  // namespace

void RunHookTests() {
    std::puts("thread freeze coordination");
    const bool initialized = core::InitializeHooks();
    Check(initialized, "freeze: initialize the actual MinHook runtime");
    if (!initialized) {
        return;
    }
    TestAvailableLock();
    TestContendedLock();
    TestCreationFailure();
    TestAbandonedLock();
    const core::ThreadFreezeLock freeze;
    Check(freeze.Held(), "freeze: acquire coordination lock before hook cleanup");
    if (freeze.Held()) {
        Check(MH_Uninitialize() == MH_OK, "freeze: clean up the actual MinHook runtime");
    }
}

}  // namespace tests
