#pragma once

#include <windows.h>

#include <string>

namespace core {

// The ASI module itself. Set once from DllMain.
void SetSelfModule(HMODULE module);
HMODULE SelfModule();

// A file next to the ASI, which may sit in the game directory or in scripts.
std::wstring SiblingPath(const wchar_t* fileName);

// The directory holding gta_sa.exe, without a trailing separator.
std::wstring GameDirectory();

// True when the environment variable is set to a value other than 0.
bool EnvironmentFlag(const wchar_t* name);

// Converts a path to UTF-8 for the log and for cgltf.
std::string Narrow(const std::wstring& text);

// Converts UTF-8 text, such as a path read from JSON, to UTF-16.
std::wstring Widen(const std::string& text);

}  // namespace core
