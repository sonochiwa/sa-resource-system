#include "core/module.h"

namespace core {
namespace {

HMODULE g_module = nullptr;

std::wstring DirectoryOf(HMODULE module) {
    wchar_t path[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameW(module, path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) {
        return {};
    }
    std::wstring directory(path, length);
    const size_t slash = directory.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        directory.erase(slash);
    }
    return directory;
}

}  // namespace

void SetSelfModule(HMODULE module) {
    g_module = module;
}

HMODULE SelfModule() {
    return g_module;
}

std::wstring SiblingPath(const wchar_t* fileName) {
    return DirectoryOf(g_module) + L"\\" + fileName;
}

std::wstring GameDirectory() {
    return DirectoryOf(nullptr);
}

bool EnvironmentFlag(const wchar_t* name) {
    wchar_t value[16] = {};
    const DWORD length = GetEnvironmentVariableW(name, value, 16);
    return length > 0 && length < 16 && !(length == 1 && value[0] == L'0');
}

std::string Narrow(const std::wstring& text) {
    if (text.empty()) {
        return {};
    }
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(),
                                         static_cast<int>(text.size()), nullptr, 0,
                                         nullptr, nullptr);
    std::string narrow(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                        narrow.data(), size, nullptr, nullptr);
    return narrow;
}

std::wstring Widen(const std::string& text) {
    if (text.empty()) {
        return {};
    }
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0);
    std::wstring wide(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(),
                        size);
    return wide;
}

}  // namespace core
