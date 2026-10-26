#include "converter/convert/native_data.h"

#include "converter/file_io.h"
#include "vfs/native_data_path.h"
#include "vfs/logical_path.h"

#include <cstdio>
#include <string>
#include <system_error>
#include <vector>

namespace {

bool SeparateTree(const std::filesystem::path& game, const std::filesystem::path& output,
                  const char* tree) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path source = fs::weakly_canonical(game / tree, ec);
    if (ec) {
        return false;
    }
    const fs::path destination = fs::weakly_canonical(output / tree, ec);
    const std::string root = vfs::PathKey(source.generic_string());
    const std::string target = vfs::PathKey(destination.generic_string());
    if (ec || target == root || target.compare(0, root.size() + 1, root + "/") == 0) {
        std::printf("error: output %s must be outside the input %s tree\n", tree, tree);
        return false;
    }
    return true;
}

bool CopyTree(const std::filesystem::path& game, const std::filesystem::path& output,
               const char* tree, bool optional, bool (*accept)(std::string_view)) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path root = game / tree;
    if (optional && !fs::exists(root, ec) && !ec) {
        std::printf("native %s: source folder absent; no language files copied\n", tree);
        return true;
    }
    fs::recursive_directory_iterator files(root, ec), end;
    size_t count = 0;
    uint64_t total = 0;
    while (!ec && files != end) {
        const auto entry = *files;
        const std::string path = std::string(tree) + "/" + PathToUtf8(entry.path().lexically_relative(root));
        if (entry.is_regular_file(ec) && !entry.is_symlink(ec) && accept(path)) {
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
        std::printf("error: native %s scan: %s\n", tree, ec.message().c_str());
        return false;
    }
    std::printf("native %s: %zu file(s), %llu byte(s), unchanged\n", tree, count,
                static_cast<unsigned long long>(total));
    return true;
}

}  // namespace

bool NativeDataDestinationIsSeparate(const std::filesystem::path& game,
                                      const std::filesystem::path& output) {
    return SeparateTree(game, output, "data") && SeparateTree(game, output, "text");
}

bool CopyNativeData(const std::filesystem::path& game, const std::filesystem::path& output) {
    return CopyTree(game, output, "data", false, &vfs::IsNativeDataFile) &&
           CopyTree(game, output, "text", true, &vfs::IsNativeTextFile);
}
