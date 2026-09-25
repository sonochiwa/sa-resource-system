#include "converter/inspect.h"

#include "converter/asset_inventory.h"
#include "converter/file_io.h"
#include "converter/ide_catalog.h"
#include "converter/report_json.h"
#include "converter/report_markdown.h"
#include "converter/report_parsers.h"
#include "converter/texture_usage.h"

#include <cstdio>
#include <cwctype>
#include <string>
#include <system_error>

namespace {

std::wstring LowerGeneric(const std::filesystem::path& path) {
    std::wstring text = path.generic_wstring();
    for (wchar_t& c : text) {
        c = static_cast<wchar_t>(std::towlower(c));
    }
    while (!text.empty() && text.back() == L'/') {
        text.pop_back();
    }
    return text;
}

// The game copy is read-only input; refusing an output directory inside it
// keeps the tool from ever writing there.
bool IsInside(const std::filesystem::path& path, const std::filesystem::path& directory) {
    const std::wstring inner = LowerGeneric(path);
    const std::wstring outer = LowerGeneric(directory);
    return inner.compare(0, outer.size(), outer) == 0 &&
           (inner.size() == outer.size() || inner[outer.size()] == L'/');
}

bool WriteReport(const std::filesystem::path& path, const std::string& text) {
    std::string error;
    if (!WriteFileText(path, text, error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return false;
    }
    std::printf("Wrote %s\n", PathToUtf8(path).c_str());
    return true;
}

}

int RunInspect(const std::filesystem::path& gameDir, const std::filesystem::path& outDir) {
    std::error_code code;
    const std::filesystem::path game = std::filesystem::weakly_canonical(gameDir, code);
    const std::filesystem::path out = std::filesystem::weakly_canonical(outDir, code);
    if (code || !std::filesystem::is_directory(game)) {
        std::fprintf(stderr, "Game directory not found: %s\n", PathToUtf8(gameDir).c_str());
        return 1;
    }
    if (IsInside(out, game)) {
        std::fprintf(stderr, "The output directory must be outside the game directory.\n");
        return 1;
    }

    std::string error;
    IdeCatalog catalog;
    if (!LoadIdeCatalog(game, catalog, error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    std::printf("IDE: %zu files, %zu model lines\n", catalog.files.size(), catalog.models.size());

    Inventory inventory;
    if (!BuildInventory(game, inventory, error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    const UsageReport usage = AnalyzeTextureUsage(inventory, catalog);
    std::printf("DFF: %zu, TXD: %zu, texture references: %zu, unresolved: %zu\n",
                inventory.dffs.size(), inventory.txds.size(), usage.references,
                usage.unresolved.size());
    std::printf("GTA data parser failures: %llu\n",
                static_cast<unsigned long long>(CountParserFailures(inventory.formats)));

    std::filesystem::create_directories(out, code);
    if (code) {
        std::fprintf(stderr, "Cannot create %s: %s\n", PathToUtf8(out).c_str(),
                     code.message().c_str());
        return 1;
    }
    const bool written =
        WriteReport(out / "report.md", BuildMarkdownReport(inventory, catalog, usage)) &&
        WriteReport(out / "report.json", BuildJsonReport(inventory, catalog, usage));
    return written ? 0 : 1;
}
