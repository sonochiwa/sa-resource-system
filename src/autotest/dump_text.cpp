#include "autotest/dump_text.h"

#include "core/log.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>

namespace autotest {
namespace {

std::string Rounded(double value, double scale, const char* format) {
    const double rounded = std::round(value * scale) / scale;
    return Format(format, rounded == 0.0 ? 0.0 : rounded);
}

}  // namespace

std::string Format(const char* format, ...) {
    char buffer[512];
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    return buffer;
}

std::string Number(double value) {
    return Rounded(value, 1000.0, "%.3f");
}

std::string Precise(double value) {
    return Rounded(value, 100000.0, "%.5f");
}

std::string Vector(const game::RwV3d& vector) {
    return "(" + Number(vector.x) + " " + Number(vector.y) + " " + Number(vector.z) + ")";
}

void Indent(Lines& lines, const Lines& block, const std::string& prefix) {
    for (const std::string& line : block) {
        lines.push_back(prefix + line);
    }
}

void Emit(const Lines& lines) {
    for (const std::string& line : lines) {
        core::Log("%s", line.c_str());
    }
}

}  // namespace autotest
