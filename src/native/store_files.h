#pragma once

#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

// The files of the native store's folder: one per name, named with the name
// and its stamp as 16 hex digits (vehicles/infernus.txd.0123456789abcdef).
// Safe to use from several threads.
namespace native {

struct StoredFile {
    std::wstring path;
    uint64_t size = 0;
};

class StoreFiles {
public:
    // Lists the folder. Of several files of one name, which a start cut short
    // between writing a new file and deleting the old one leaves, the newest
    // stays and the others are deleted.
    void Open(const std::wstring& root);
    bool IsOpen() const;

    // The file of a name and stamp, when it exists.
    bool Find(const std::string& name, uint64_t stamp, StoredFile& file) const;

    // Writes the file through a temporary file that replaces it, then deletes
    // the file of the name's previous stamp; false when it cannot be written.
    bool Write(const std::string& name, uint64_t stamp, const std::vector<uint8_t>& bytes,
               StoredFile& file);

private:
    struct Entry {
        uint64_t stamp = 0;
        uint64_t size = 0;
        uint64_t writeTime = 0;
    };

    std::wstring PathOf(const std::string& name, uint64_t stamp) const;
    void List(const std::wstring& directory, const std::string& prefix,
              std::vector<std::wstring>& extra);

    mutable std::mutex mutex_;
    std::wstring root_;
    std::map<std::string, Entry> entries_;
};

}  // namespace native
