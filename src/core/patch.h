#pragma once

#include <cstddef>
#include <cstdint>

namespace core {

// Bytes the plugin expects at a fixed address of the executable: the start of
// a function it hooks or calls.
struct CodeSite {
    const char* name;
    uintptr_t address;
    const char* bytes;
    size_t size;
};

// Builds a site from a string literal of expected bytes.
template <size_t N>
constexpr CodeSite Site(const char* name, uintptr_t address, const char (&bytes)[N]) {
    return CodeSite{name, address, bytes, N - 1};
}

bool IsReadable(uintptr_t address, size_t size);

// Compares the site with the running image and logs the outcome.
bool VerifySite(const CodeSite& site);

// True when the site starts with a jump into another module: a detour that a
// plugin loaded earlier wrote over the expected bytes. Logs the module.
bool IsForeignDetour(const CodeSite& site);

}  // namespace core
