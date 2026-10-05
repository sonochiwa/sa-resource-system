#include "converter/validate/validate_command.h"

#include "converter/validate/report.h"
#include "converter/validate/schemas.h"
#include "converter/validate/validate_input.h"
#include "converter/validate/validation.h"
#include "core/module.h"

#include <cstdio>

namespace {

bool ParseArguments(const std::vector<std::wstring>& args, validate::InputOptions& options,
                    bool& verbose, std::string& error) {
    for (size_t i = 0; i < args.size(); ++i) {
        const std::wstring& arg = args[i];
        const bool hasValue = i + 1 < args.size();
        if (arg == L"--verbose") {
            verbose = true;
        } else if (arg == L"--game" && hasValue) {
            options.gameDirectory = args[++i];
        } else if (arg == L"--base" && hasValue) {
            options.baseDirectory = args[++i];
        } else if (arg.compare(0, 2, L"--") != 0 && options.path.empty()) {
            options.path = arg;
        } else {
            error = "unexpected argument " + core::Narrow(arg);
            return false;
        }
    }
    if (options.path.empty()) {
        error = "no path to validate";
        return false;
    }
    return true;
}

}  // namespace

int RunValidate(const std::vector<std::wstring>& args) {
    validate::InputOptions options;
    bool verbose = false;
    std::string error;
    if (!ParseArguments(args, options, verbose, error)) {
        std::fprintf(stderr, "error: %s\nUsage: ResourceConverter validate <mod folder | mod.zip "
                             "| texture folder | model.glb | game or mods folder> [--game <dir>] "
                             "[--base <dir>] [--verbose]\n",
                     error.c_str());
        return 1;
    }
    validate::Schemas schemas;
    validate::ValidationInput input;
    if (!validate::LoadSchemas(schemas, error) ||
        !validate::ResolveInput(options, input, error)) {
        std::printf("error: %s\n", error.c_str());
        return 1;
    }
    std::printf("validate %s\n", input.description.c_str());
    if (input.hasBase) {
        std::printf("base content: %s\n", core::Narrow(input.layers.front().root).c_str());
    } else {
        std::printf("no base content found (pass --game <dir>): base textures, IDs and handling "
                    "lines are not checked\n");
    }
    validate::Report report;
    const size_t assets = validate::Validate(input, schemas, report);
    validate::ReleaseInput(input);
    report.Print(stdout, verbose);
    const size_t errors = report.Count(validate::Severity::kError);
    const size_t warnings = report.Count(validate::Severity::kWarning);
    std::printf("\n%zu asset(s) checked: %zu error(s), %zu warning(s)\n", assets, errors,
                warnings);
    return errors == 0 ? 0 : 1;
}
