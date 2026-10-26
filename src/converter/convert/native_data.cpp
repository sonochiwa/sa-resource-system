#include "converter/convert/native_data.h"

#include "converter/file_io.h"
#include "vfs/native_data_path.h"
#include "vfs/logical_path.h"

#include <cstdio>
#include <string>
#include <system_error>
#include <vector>

bool NativeDataDestinationIsSeparate(const std::filesystem::path& game,
                                      const std::filesystem::path& output) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path source = fs::weakly_canonical(game / "data", ec);
    if (ec) {
        return false;
    }
    const fs::path destination = fs::weakly_canonical(output / "data", ec);
    const std::string root = vfs::PathKey(source.generic_string());
    const std::string target = vfs::PathKey(destination.generic_string());
    if (ec || target == root || target.compare(0, root.size() + 1, root + "/") == 0) {
        std::printf("error: output data must be outside the input data tree\n");
        return false;
    }
    return true;
}

bool CopyNativeData(const std::filesystem::path& game, const std::filesystem::path& output) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path root = game / "data";
    fs::recursive_directory_iterator files(root, ec), end;
    size_t count = 0;
    uint64_t total = 0;
    while (!ec && files != end) {
        const auto entry = *files;
        const std::string path = "data/" + PathToUtf8(entry.path().lexically_relative(root));
        if (entry.is_regular_file(ec) && !entry.is_symlink(ec) && vfs::IsNativeDataFile(path)) {
            std::vector<uint8_t> bytes;
            std::string error;
            const fs::path destination = output / fs::u8path(path);
            if (!MakeDirectories(destination.parent_path(), error) ||
                !ReadFileBytes(entry.path(), bytes, error) ||
                !WriteFileBytes(destination, bytes.data(), bytes.size(), error)) {
                std::printf("error: %s\n", error.c_str());
                return false;
            }
            ++count;
            total += bytes.size();
        }
        files.increment(ec);
    }
    if (ec) {
        std::printf("error: native data scan: %s\n", ec.message().c_str());
        return false;
    }
    std::printf("native data: %zu file(s), %llu byte(s), unchanged\n", count,
                static_cast<unsigned long long>(total));
    return true;
}
