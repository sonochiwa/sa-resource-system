#include "core/hook.h"

#include "core/log.h"

#include "MinHook.h"

#include <windows.h>

#include <cwchar>

namespace core {
namespace {

constexpr DWORD kFreezeLockWaitMs = 10000;

MH_STATUS ApplyQueuedUnderFreezeLock() {
    wchar_t name[64] = {};
    swprintf_s(name, L"Local\\GtaSaMinHookFreeze-%lu", GetCurrentProcessId());
    const HANDLE mutex = CreateMutexW(nullptr, FALSE, name);
    const DWORD wait = mutex ? WaitForSingleObject(mutex, kFreezeLockWaitMs) : WAIT_FAILED;
    const MH_STATUS status = MH_ApplyQueued();
    if (wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED) {
        ReleaseMutex(mutex);
    }
    if (mutex) {
        CloseHandle(mutex);
    }
    return status;
}

}  // namespace

bool InitializeHooks() {
    const MH_STATUS status = MH_Initialize();
    if (status != MH_OK && status != MH_ERROR_ALREADY_INITIALIZED) {
        Log("MinHook initialization failed: %s", MH_StatusToString(status));
        return false;
    }
    return true;
}

bool CreateHook(const CodeSite& site, void* detour, void** original, bool overForeignDetour) {
    if (!VerifySite(site) && !(overForeignDetour && IsForeignDetour(site))) {
        return false;
    }

    void* target = reinterpret_cast<void*>(site.address);
    MH_STATUS status = MH_CreateHook(target, detour, original);
    if (status == MH_OK) {
        status = MH_QueueEnableHook(target);
        if (status != MH_OK) {
            MH_RemoveHook(target);
        }
    }
    if (status != MH_OK) {
        Log("hook %s failed: %s", site.name, MH_StatusToString(status));
        *original = nullptr;
        return false;
    }
    return true;
}

bool CreateAddressHook(const char* name, void* target, void* detour, void** original) {
    MH_STATUS status = target ? MH_CreateHook(target, detour, original) : MH_ERROR_NOT_EXECUTABLE;
    if (status == MH_OK) {
        status = MH_QueueEnableHook(target);
        if (status != MH_OK) {
            MH_RemoveHook(target);
        }
    }
    if (status != MH_OK) {
        Log("hook %s failed: %s", name, MH_StatusToString(status));
        *original = nullptr;
        return false;
    }
    return true;
}

void RemoveHook(const CodeSite& site) {
    MH_RemoveHook(reinterpret_cast<void*>(site.address));
}

bool ApplyQueuedHooks() {
    const MH_STATUS status = ApplyQueuedUnderFreezeLock();
    if (status != MH_OK) {
        Log("applying hooks failed: %s", MH_StatusToString(status));
        return false;
    }
    Log("hooks applied");
    return true;
}

}  // namespace core
