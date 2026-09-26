// ResourceConverter is the offline tool of Resource System. It has five
// commands.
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
// convert writes vanilla vehicles in the new format: a glTF binary per model
// whose extras.gtasa carry what DFF frame names, magic material colours and
// plugin chunks encoded, an asset.json built from the IDE, handling, carcols
// and carmods lines, and vehicle.txd as shared PNG files. It also writes every
// IFP the game loads as an animation library: the stock ped skeleton read from
// male01 and one glTF animation per clip, keyed as the engine plays it.
//
// verify reads a converted glb back with cgltf, regenerates the vanilla frame
// names, material colours and texture names the loader would produce, and
// compares them, the geometry and the collision with the original DFF. For
// animation libraries it compares every clip, bone and key with the IFP.
//
// convert-objects writes the world objects (objs, tobj, anim, hier) and the
// weapons of every IDE file: a glb per model with its atomic or frame tree,
// 2dfx, breakable fragments, UV animations and the collision the engine binds
// from the COL archives, an asset.json from the IDE line and the IPL LOD
// links, and every texture two or more models use as a shared PNG. Processes
// can split the work by texture dictionary with --shard. verify-objects reads
// the result back and compares it with the DFF, COL, TXD and IDE data.

#include "converter/convert/convert_command.h"
#include "converter/convert/object_command.h"
#include "converter/inspect.h"
#include "converter/verify/verify_command.h"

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
                 "Usage:\n"
                 "  ResourceConverter inspect <gameDir> <outDir>\n"
                 "  ResourceConverter convert <gameDir> <outDir> "
                 "[--asset vehicles/<name> | anims | anims/<name>]... "
                 "[--verify]\n"
                 "  ResourceConverter verify <gameDir> <outDir> "
                 "[--asset vehicles/<name> | anims | anims/<name>]... "
                 "[--glb <file>]\n"
                 "  ResourceConverter convert-objects <gameDir> <outDir> [--shard <i>/<n>] "
                 "[--model <name>]... [--verify]\n"
                 "  ResourceConverter verify-objects <gameDir> <outDir> [--shard <i>/<n>] "
                 "[--model <name>]... [--glb <file>]\n");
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
    if (command == L"convert") {
        return RunConvert(args);
    }
    if (command == L"verify") {
        return RunVerify(args);
    }
    if (command == L"convert-objects") {
        return RunConvertObjects(args);
    }
    if (command == L"verify-objects") {
        return RunVerifyObjects(args);
    }
    PrintUsage();
    return 2;
}
