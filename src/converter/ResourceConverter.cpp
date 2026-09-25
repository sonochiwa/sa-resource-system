// ResourceConverter is the offline tool of Resource System. Its one command,
// inspect, measures the game's legacy assets: DFF models and TXD texture
// dictionaries inside the IMG archives and loose under models.
//
// It walks every RenderWare chunk tree itself, so plugin chunks that librw
// does not know still show up with counts, then loads every file with a
// headless librw build to find what librw can read and decode. Texture
// references are resolved through IDE TXD assignments and parent links to
// measure how much sharing a per-model export would lose.
//
// The GTA data librw skips (Rockstar plugin chunks, COL collision and IFP
// animations) is read by the tool's own parsers under formats, which the
// inspection runs over every file and checks for exact consumption.

#include "converter/inspect.h"

#include <windows.h>

#include <crtdbg.h>
#include <cstdio>
#include <cstdlib>
#include <string_view>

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
    std::fprintf(stderr, "Usage: ResourceConverter inspect <gameDir> <outDir>\n");
}

}

int wmain(int argc, wchar_t* argv[]) {
    DisableErrorDialogs();
    // Progress lines must appear while the scan runs, also when stdout is a pipe.
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc == 4 && std::wstring_view(argv[1]) == L"inspect") {
        return RunInspect(argv[2], argv[3]);
    }
    PrintUsage();
    return 2;
}
