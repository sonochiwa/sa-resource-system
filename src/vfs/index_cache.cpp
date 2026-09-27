#include "vfs/index_cache.h"

#include "core/file.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>
#include <vector>

namespace vfs {
namespace {

// "RSIX" and the layout version; a different value discards the file.
constexpr uint32_t kMagic = 0x58495352;
constexpr uint32_t kVersion = 1;

class Reader {
public:
    explicit Reader(const std::vector<uint8_t>& bytes) : bytes_(bytes) {}

    bool U32(uint32_t& value) { return Raw(&value, sizeof(value)); }
    bool U64(uint64_t& value) { return Raw(&value, sizeof(value)); }
    bool Bytes(std::string& text) {
        uint32_t length = 0;
        if (!U32(length) || bytes_.size() - offset_ < length) {
            return false;
        }
        text.assign(reinterpret_cast<const char*>(bytes_.data() + offset_), length);
        offset_ += length;
        return true;
    }

private:
    bool Raw(void* out, size_t size) {
        if (bytes_.size() - offset_ < size) {
            return false;
        }
        std::memcpy(out, bytes_.data() + offset_, size);
        offset_ += size;
        return true;
    }

    const std::vector<uint8_t>& bytes_;
    size_t offset_ = 0;
};

void PutU32(std::string& out, uint32_t value) {
    out.append(reinterpret_cast<const char*>(&value), sizeof(value));
}

void PutU64(std::string& out, uint64_t value) {
    out.append(reinterpret_cast<const char*>(&value), sizeof(value));
}

void PutBytes(std::string& out, const std::string& text) {
    PutU32(out, static_cast<uint32_t>(text.size()));
    out += text;
}

std::string Utf16Bytes(const std::wstring& text) {
    std::string out;
    out.append(reinterpret_cast<const char*>(text.data()), text.size() * sizeof(wchar_t));
    return out;
}

std::wstring FromUtf16Bytes(const std::string& bytes) {
    return std::wstring(reinterpret_cast<const wchar_t*>(bytes.data()),
                        bytes.size() / sizeof(wchar_t));
}

}  // namespace

void IndexCache::Load(const std::wstring& path) {
    records_.clear();
    if (!core::FileExists(path)) {
        return;
    }
    std::vector<uint8_t> bytes;
    if (!core::ReadWholeFile(path, bytes)) {
        return;
    }
    Reader reader(bytes);
    uint32_t magic = 0;
    uint32_t version = 0;
    uint32_t count = 0;
    if (!reader.U32(magic) || !reader.U32(version) || !reader.U32(count) || magic != kMagic ||
        version != kVersion) {
        return;
    }
    for (uint32_t i = 0; i < count; ++i) {
        std::string physical;
        uint32_t kind = 0;
        Record record;
        if (!reader.Bytes(physical) || !reader.U32(kind) || !reader.U64(record.size) ||
            !reader.U64(record.writeTime) || !reader.Bytes(record.payload)) {
            records_.clear();
            return;
        }
        records_[{FromUtf16Bytes(physical), kind}] = std::move(record);
    }
}

bool IndexCache::Save(const std::wstring& path) {
    size_t unused = 0;
    for (const auto& [key, record] : records_) {
        unused += record.used ? 0 : 1;
    }
    if (!dirty_ && unused == 0) {
        return true;
    }
    std::string out;
    PutU32(out, kMagic);
    PutU32(out, kVersion);
    PutU32(out, static_cast<uint32_t>(records_.size() - unused));
    for (const auto& [key, record] : records_) {
        if (!record.used) {
            continue;
        }
        PutBytes(out, Utf16Bytes(key.first));
        PutU32(out, key.second);
        PutU64(out, record.size);
        PutU64(out, record.writeTime);
        PutBytes(out, record.payload);
    }
    std::error_code code;
    std::filesystem::create_directories(std::filesystem::path(path).parent_path(), code);
    const std::wstring temporary = path + L".tmp";
    FILE* file = _wfopen(temporary.c_str(), L"wb");
    if (!file) {
        return false;
    }
    const bool written = std::fwrite(out.data(), 1, out.size(), file) == out.size();
    if (std::fclose(file) != 0 || !written) {
        return false;
    }
    std::filesystem::rename(temporary, path, code);
    dirty_ = code ? dirty_ : false;
    return !code;
}

const std::string* IndexCache::Find(const std::wstring& physical, uint64_t size,
                                    uint64_t writeTime, CacheKind kind) {
    auto found = records_.find({physical, static_cast<uint32_t>(kind)});
    if (found == records_.end() || found->second.size != size ||
        found->second.writeTime != writeTime) {
        ++misses_;
        return nullptr;
    }
    ++hits_;
    found->second.used = true;
    return &found->second.payload;
}

bool IndexCache::Contains(const std::wstring& physical, uint64_t size, uint64_t writeTime,
                          CacheKind kind) const {
    const auto found = records_.find({physical, static_cast<uint32_t>(kind)});
    return found != records_.end() && found->second.size == size &&
           found->second.writeTime == writeTime;
}

void IndexCache::Store(const std::wstring& physical, uint64_t size, uint64_t writeTime,
                       CacheKind kind, std::string payload) {
    Record& record = records_[{physical, static_cast<uint32_t>(kind)}];
    record.size = size;
    record.writeTime = writeTime;
    record.payload = std::move(payload);
    record.used = true;
    dirty_ = true;
}

}  // namespace vfs
