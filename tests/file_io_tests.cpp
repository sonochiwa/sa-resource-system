#include "file_io_tests.h"

#include "converter/file_io.h"
#include "test_support.h"

#include <windows.h>

#include <filesystem>
#include <iterator>
#include <string>
#include <vector>

namespace tests {
namespace {

void TestCompleteReplacement() {
    const std::filesystem::path folder = TemporaryDirectory(L"complete_write");
    const auto path = folder / L"\u0446\u0432\u0435\u0442.glb";
    std::string error;
    Check(WriteFileText(path, "old complete result", error), "atomic write: seed file");
    Check(WriteFileText(path, "new", error), "atomic write: replace a longer file");
    Check(ReadFile(path.wstring()) == "new", "atomic write: no old trailing bytes");
    Check(WriteFileBytes(path, nullptr, 0, error), "atomic write: replace with an empty file");
    Check(ReadFile(path.wstring()).empty(), "atomic write: empty replacement complete");
    Check(std::distance(std::filesystem::directory_iterator(folder),
                        std::filesystem::directory_iterator()) == 1,
          "atomic write: successful replacement removes temporary sibling");
}

void TestLockedDestination() {
    const std::filesystem::path folder = TemporaryDirectory(L"locked_write");
    const auto path = folder / L"result.glb";
    WriteFile(path.wstring(), "old complete result");
    HANDLE locked = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(locked != INVALID_HANDLE_VALUE, "atomic write: hold destination without delete sharing");
    if (locked == INVALID_HANDLE_VALUE) {
        return;
    }
    std::string error;
    Check(!WriteFileText(path, "replacement", error), "atomic write: locked replacement fails");
    Check(error.find("cannot replace") != std::string::npos,
          "atomic write: locked replacement has a diagnostic");
    Check(CloseHandle(locked) != FALSE, "atomic write: close destination reader");
    Check(ReadFile(path.wstring()) == "old complete result",
          "atomic write: failed replacement keeps old complete destination");
    Check(std::distance(std::filesystem::directory_iterator(folder),
                        std::filesystem::directory_iterator()) == 1,
          "atomic write: failed replacement removes temporary sibling");
}

void TestInvalidDestination() {
    const std::filesystem::path folder = TemporaryDirectory(L"invalid_write");
    const auto directory = folder / L"result.glb";
    std::filesystem::create_directory(directory);
    WriteFile((directory / L"keep.txt").wstring(), "keep");
    std::string error;
    Check(!WriteFileText(directory, "replacement", error), "atomic write: directory is not a file");
    Check(ReadFile((directory / L"keep.txt").wstring()) == "keep",
          "atomic write: destination directory contents survive failure");
    Check(!WriteFileText(folder / L"absent" / L"result.glb", "replacement", error),
          "atomic write: missing parent reports failure without creating unrelated directories");
}

bool HasPartialSibling(const std::filesystem::path& path) {
    const std::wstring prefix = path.filename().wstring() + L".rs-";
    for (const auto& item : std::filesystem::directory_iterator(path.parent_path())) {
        std::error_code code;
        if (item.path().filename().wstring().find(prefix) == 0 && item.file_size(code) > 0 &&
            !code) {
            return true;
        }
    }
    return false;
}

void TestInterruptedWrite() {
    const std::filesystem::path folder = TemporaryDirectory(L"interrupted_write");
    const auto path = folder / L"result.glb";
    WriteFile(path.wstring(), "old complete result");
    wchar_t executable[32768]{};
    const DWORD length = GetModuleFileNameW(nullptr, executable, 32768);
    Check(length > 0 && length < 32768, "atomic write: find worker executable");
    if (length == 0 || length >= 32768) {
        return;
    }
    std::wstring command = L"\"" + std::wstring(executable) + L"\" --atomic-write-fixture \"" +
                           path.wstring() + L"\"";
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION worker{};
    const BOOL created = CreateProcessW(executable, command.data(), nullptr, nullptr, FALSE,
                                        CREATE_NO_WINDOW, nullptr, nullptr, &startup, &worker);
    Check(created != FALSE, "atomic write: launch owned interruption worker");
    if (!created) {
        return;
    }
    const ULONGLONG deadline = GetTickCount64() + 10000;
    bool partial = false;
    while (WaitForSingleObject(worker.hProcess, 0) == WAIT_TIMEOUT &&
           GetTickCount64() < deadline) {
        if (HasPartialSibling(path)) {
            partial = true;
            break;
        }
        Sleep(0);
    }
    Check(partial, "atomic write: observe bytes in the worker's temporary sibling");
    const BOOL terminated = TerminateProcess(worker.hProcess, 73);
    Check(terminated != FALSE, "atomic write: interrupt owned worker before replacement");
    Check(WaitForSingleObject(worker.hProcess, 10000) == WAIT_OBJECT_0,
          "atomic write: interrupted worker exits");
    DWORD exitCode = 0;
    Check(GetExitCodeProcess(worker.hProcess, &exitCode) && exitCode == 73,
          "atomic write: worker was terminated, not successfully completed");
    Check(CloseHandle(worker.hThread) != FALSE, "atomic write: close worker thread handle");
    Check(CloseHandle(worker.hProcess) != FALSE, "atomic write: close worker process handle");
    Check(ReadFile(path.wstring()) == "old complete result",
          "atomic write: interruption preserves previous complete output");
    Check(partial && HasPartialSibling(path), "atomic write: orphan remains isolated from output");
    std::string error;
    Check(WriteFileText(path, "recovered complete result", error),
          "atomic write: a later run ignores the orphan and replaces normally");
    Check(ReadFile(path.wstring()) == "recovered complete result",
          "atomic write: retry has complete output");
}

}

int RunAtomicWriteFixture(const wchar_t* path) {
    const std::vector<uint8_t> bytes(256u << 20, 0x5a);
    std::string error;
    return WriteFileBytes(path, bytes.data(), bytes.size(), error) ? 0 : 2;
}

void RunFileIoTests() {
    TestCompleteReplacement();
    TestLockedDestination();
    TestInvalidDestination();
    TestInterruptedWrite();
}

}
