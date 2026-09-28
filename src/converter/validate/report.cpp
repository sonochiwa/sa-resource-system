#include "converter/validate/report.h"

#include <algorithm>

namespace validate {
namespace {

const char* Label(Severity severity) {
    switch (severity) {
    case Severity::kError: return "error  ";
    case Severity::kWarning: return "warning";
    case Severity::kInfo: return "info   ";
    }
    return "";
}

}  // namespace

void Report::Add(Severity severity, const std::string& subject, const std::string& message,
                 const std::string& fix) {
    // Diagnostics of one asset are added together, so duplicates can only
    // sit at the end.
    for (auto it = diagnostics_.rbegin(); it != diagnostics_.rend() && it->asset == asset_; ++it) {
        if (it->severity == severity && it->subject == subject && it->message == message) {
            return;
        }
    }
    diagnostics_.push_back({severity, asset_, subject, message, fix});
}

size_t Report::Count(Severity severity) const {
    return static_cast<size_t>(
        std::count_if(diagnostics_.begin(), diagnostics_.end(),
                      [severity](const Diagnostic& d) { return d.severity == severity; }));
}

bool Report::AssetHasErrors() const {
    return std::any_of(diagnostics_.begin(), diagnostics_.end(), [this](const Diagnostic& d) {
        return d.severity == Severity::kError && d.asset == asset_;
    });
}

void Report::Print(std::FILE* out, bool verbose) const {
    std::vector<std::string> assets;
    for (const Diagnostic& d : diagnostics_) {
        if (std::find(assets.begin(), assets.end(), d.asset) == assets.end()) {
            assets.push_back(d.asset);
        }
    }
    for (const std::string& asset : assets) {
        bool header = false;
        for (Severity severity : {Severity::kError, Severity::kWarning, Severity::kInfo}) {
            for (const Diagnostic& d : diagnostics_) {
                if (d.asset != asset || d.severity != severity ||
                    (severity == Severity::kInfo && !verbose)) {
                    continue;
                }
                if (!header) {
                    std::fprintf(out, "\n%s\n", asset.empty() ? "(input)" : asset.c_str());
                    header = true;
                }
                std::fprintf(out, "  %s %s%s%s\n", Label(severity), d.subject.c_str(),
                             d.subject.empty() ? "" : ": ", d.message.c_str());
                if (!d.fix.empty()) {
                    std::fprintf(out, "          fix: %s\n", d.fix.c_str());
                }
            }
        }
    }
}

}  // namespace validate
