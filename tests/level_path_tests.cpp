#include "level_path_tests.h"

#include "core/module.h"
#include "registry/level_path.h"
#include "test_support.h"

#include <windows.h>

#include <filesystem>
#include <string>
#include <vector>

namespace tests {
namespace {

void Build(registry::Content& content, const std::wstring& game, const std::wstring& layer) {
    content.gameDirectory = game;
    content.cacheDirectory = game + L"\\cache";
    std::vector<std::string> notes;
    content.files.Build({{"mod", layer}}, notes);
}

void TestLongLevelPaths() {
    const auto game = TemporaryDirectory(L"long_level_paths");
    const auto layer = game + L"\\mods\\" + std::wstring(65, L'x');
    const std::string logical = "maps/area/roles.ipl";
    const auto source = layer + L"\\maps\\area\\roles.ipl";
    WriteFile(source, "inst\r\nfirst\r\nend\r\n");
    WriteFile(layer + L"\\maps\\other\\roles.ipl", "second");
    registry::Content content;
    Build(content, game, layer);
    std::string first, second, otherLevel;
    Check(registry::ResolveLevelPath(content, logical, "gta.dat", 0, first),
          "level path: long physical path stages successfully");
    Check(first.size() <= 61 && std::filesystem::path(first).filename() == L"roles.ipl",
          "level path: staged filename fits native buffer and keeps related IPL basename");
    Check(ReadFile(game + L"\\" + std::wstring(first.begin(), first.end())) ==
              "inst\r\nfirst\r\nend\r\n",
          "level path: staged file is byte exact");
    Check(registry::ResolveLevelPath(content, "maps/other/roles.ipl", "gta.dat", 1, second) &&
              first != second &&
              ReadFile(game + L"\\" + std::wstring(second.begin(), second.end())) == "second",
          "level path: equal basenames in different entries do not overwrite each other");
    Check(registry::ResolveLevelPath(content, logical, "default.dat", 0, otherLevel) &&
              otherLevel != first,
          "level path: default and GTA level aliases do not collide");
    WriteFile(source, "changed");
    std::string refreshed;
    Check(registry::ResolveLevelPath(content, logical, "gta.dat", 0, refreshed) &&
              refreshed == first && ReadFile(game + L"\\" +
                                            std::wstring(first.begin(), first.end())) == "changed",
          "level path: a later resolution refreshes bytes rather than trusting stale cache");
    HANDLE locked = CreateFileW(source.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(locked != INVALID_HANDLE_VALUE, "level path: hold source exclusively");
    if (locked != INVALID_HANDLE_VALUE) {
        std::string rejected = "unchanged";
        Check(!registry::ResolveLevelPath(content, logical, "gta.dat", 0, rejected) &&
                  rejected == "unchanged",
              "level path: failed staging does not publish an unsafe or stale path");
        Check(CloseHandle(locked) != FALSE, "level path: close source reader");
    }
    Check(ReadFile(source) == "changed", "level path: staging leaves original mod file intact");
    std::string unbounded;
    Check(registry::ResolveLevelPath(content, logical, "gta.dat", 0, unbounded, false) &&
              unbounded == core::Narrow(source.substr(game.size() + 1)),
          "level path: pointer-based keywords keep long physical paths without copying");
    std::string missing;
    Check(!registry::ResolveLevelPath(content, "maps/missing.ipl", "gta.dat", 0, missing),
          "level path: missing logical path fails");
}

void TestLevelPathBoundary() {
    const auto game = TemporaryDirectory(L"level_path_boundary");
    for (const size_t length : {size_t{61}, size_t{62}}) {
        const std::wstring tail = L"\\maps\\a.ipl";
        const std::wstring directory(length - tail.size(), L'x');
        const std::wstring relative = directory + tail;
        WriteFile(game + L"\\" + relative, "boundary");
        registry::Content content;
        Build(content, game, game + L"\\" + directory);
        std::string path;
        Check(registry::ResolveLevelPath(content, "maps/a.ipl", "gta.dat", length, path),
              "level path: native buffer boundary resolves");
        Check((path == core::Narrow(relative)) == (length == 61),
              "level path: room includes both sanitized line ending bytes and NUL");
        Check(ReadFile(game + L"\\" + std::wstring(path.begin(), path.end())) == "boundary",
              "level path: boundary resolution retains source bytes");
    }
}

}  // namespace

void RunLevelPathTests() {
    Check(registry::LevelPathBounded("IPL maps/own.ipl") &&
              registry::LevelPathBounded("TEXDICTION models/own.txd") &&
              !registry::LevelPathBounded("IMG models/own.img") &&
              !registry::LevelPathBounded("IDE maps/own.ide"),
          "level path: only native filename-copy keywords need staging");
    Check(registry::LevelPathStart("COLFILE 0 maps/own.col") == 10,
          "level path: COLFILE slot is skipped");
    Check(registry::LevelPathStart("# IPL maps/own.ipl") == std::string::npos,
          "level path: comments have no rewritten path");
    Check(registry::LevelPathFits(std::string(61, 'x')) &&
              !registry::LevelPathFits(std::string(62, 'x')),
          "level path: shared validator boundary includes line ending and NUL");
    Check(!registry::LevelPathFits(registry::LevelPathAlias(std::string(60, 'x'),
                                                          "gta.dat", 100)),
          "level path: offline alias check rejects an unstageable basename");
    TestLongLevelPaths();
    TestLevelPathBoundary();
}

}  // namespace tests
