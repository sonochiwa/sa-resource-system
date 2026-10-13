// ResourceConverter is the offline tool of Resource System.
//
// inspect measures the game's legacy assets: DFF models and TXD texture
// dictionaries inside the IMG archives and loose under models. It walks every
// RenderWare chunk tree itself, so plugin chunks that librw does not know
// still show up with counts, then loads every file with a headless librw
// build to find what librw can read and decode. Texture references are
// resolved through IDE TXD assignments and parent links to measure how much
// sharing a per-model export would lose. The GTA data librw skips (Rockstar
// plugin chunks, COL collision and IFP animations) is read by the tool's own
// parsers under formats, which the inspection runs over every file and checks
// for exact consumption.
//
// convert writes every model as one glTF binary: vanilla vehicles with
// extras.gtasa that carry what DFF frame names, magic material colours and
// plugin chunks encoded, the data the IDE, handling, carcols and carmods
// lines held on the root node, and vehicle.txd as shared PNG files. It also
// writes every IFP the game loads as an animation library: the stock ped
// skeleton read from male01 and one glTF animation per clip, keyed as the
// engine plays it. Peds
// become a skinned mesh on joints that carry their bone IDs, with the DFF's
// weights and inverse bind matrices, and the data of the peds.ide line.
// Each clothes item of player.img becomes one glb with a skinned mesh per
// body shape (normal, fat, ripped), vertices in vanilla order and tagged with
// their vanilla index, and each clothes TXD a folder of PNG files.
// Every model-less texture dictionary (HUD, fonts, menus, loading screens,
// radar tiles, particles, effects, grass, script sprites) becomes a folder of
// PNG files with a textureSet manifest. Every DXT texture keeps its vanilla
// blocks as a DDS beside its PNG, embedded or as a file, so the content
// loads bit-identical without any cache. The world objects (objs, tobj, anim,
// hier) and weapons of every IDE file become a glb each with its atomic or
// frame tree, 2dfx, breakable fragments, UV animations and the collision the
// engine binds from the COL archives, the data of the IDE line and the IPL
// LOD links, and shared PNGs for every texture two or more models use;
// --shard splits that work between processes by texture dictionary. The
// collision keeps the vanilla face order, from which the loader compiles the
// COL entries the engine loads. The grass models of models\grass become
// loose glb files under plants.
// Models the game loads only by name (cutscene.img, and the gta3.img models
// without the stock ped skeleton) become clumps whose frames keep their names
// and bone IDs, and the cutscene definition and camera path files of cuts.img
// are copied as data files.
//
// verify reads a converted glb back with cgltf, regenerates the vanilla frame
// names, material colours and texture names the loader would produce, and
// compares them, the geometry and the collision with the original DFF. For
// animation libraries it compares every clip, bone and key with the IFP; for
// peds the skeleton, the skin weights and the inverse bind matrices. For
// texture sets it compares the dictionary the loader builds from the PNG and
// DDS files and the manifest with the TXD; DXT blocks must equal the TXD's. For objects and
// weapons it also compares the 2dfx, breakable data and the IDE fields.
//
// convert-data copies the map, object type, path node, collision, car
// recording and script files the game loads from data\default.dat and
// data\gta.dat or streams from IMG archives unchanged into the folder layout
// of the virtual file system, rewrites both level files to name them by
// logical path, and records the order the game registers the streamed files,
// texture dictionaries and animation blocks in.
//
// validate checks content made for the format, a mod folder, a zip, one
// asset or one glb, without the game: every extras.gtasa against its
// definition in the embedded schema, the root node's asset data included,
// and the loader's own rules, run through the loader's code (vehicle tree,
// frame plan, meshes, collision, registry), so it rejects what the game
// would reject and says which node or material to fix.

#include "converter/convert/convert_command.h"
#include "converter/convert/data_converter.h"
#include "converter/inspect.h"
#include "converter/validate/validate_command.h"
#include "converter/verify/verify_command.h"
#include "converter/vehicle_description.h"
#include "version.h"

#include <windows.h>

#include <crtdbg.h>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace {

// The tool runs unattended over thousands of files, so a failed assertion, a
// heap check or a crash must end the process with an exit code instead of
// waiting on a modal dialog. CRT reports go to stderr.
void DisableErrorDialogs() {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    _CrtSetReportMode(_CRT_WARN, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_WARN, _CRTDBG_FILE_STDERR);
    _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
}

void PrintUsage() {
    std::fprintf(stderr,
                 "ResourceConverter, " PLUGIN_NAME " v" PLUGIN_VERSION "\n"
                 "Usage:\n"
                 "  ResourceConverter inspect <gameDir> <outDir>\n"
                 "  ResourceConverter convert <gameDir> <outDir> [--asset <selection>]... "
                 "[--shard <i>/<n>] [--verify]\n"
                 "  ResourceConverter verify <gameDir> <outDir> [--asset <selection>]... "
                 "[--shard <i>/<n>] [--glb <file>]\n"
                 "  ResourceConverter convert-data <gameDir> <outDir>\n"
                 "  ResourceConverter validate <mod folder | mod.zip | texture folder | model.glb "
                 "| game or mods folder> [--game <gameDir>] [--base <contentDir>] "
                 "[--verbose]\n"
                 "  ResourceConverter describe-vehicle <vehicleType>\n"
                 "  <selection>: vehicles | anims | peds | texturesets | clothes | objects | "
                 "weapons | upgrades | cutscenes | plants, or "
                 "<category>/<name>\n");
}

}

int wmain(int argc, wchar_t* argv[]) {
    DisableErrorDialogs();
    // Progress lines must appear while the scan runs, also when stdout is a pipe.
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const std::vector<std::wstring> args(argv + (argc > 2 ? 2 : argc), argv + argc);
    const std::wstring_view command = argc > 1 ? argv[1] : L"";
    if (argc == 4 && command == L"inspect") {
        return RunInspect(argv[2], argv[3]);
    }
    if (argc == 4 && command == L"convert-data") {
        return RunConvertData(argv[2], argv[3]);
    }
    if (command == L"convert") {
        return RunConvert(args);
    }
    if (command == L"verify") {
        return RunVerify(args);
    }
    if (command == L"validate") {
        return RunValidate(args);
    }
    if (argc == 3 && command == L"describe-vehicle") {
        return RunDescribeVehicle(argv[2]);
    }
    PrintUsage();
    return 2;
}
