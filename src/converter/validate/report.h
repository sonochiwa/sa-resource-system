#pragma once

#include <cstddef>
#include <cstdio>
#include <string>
#include <vector>

// What validate found. An error means the loader rejects the asset (or the
// game would misbehave), a warning that it loads with something ignored or
// lost, an info a note printed only with --verbose.
namespace validate {

enum class Severity { kError, kWarning, kInfo };

struct Diagnostic {
    Severity severity = Severity::kError;
    // Logical path of the asset, or the mod or file when no asset applies.
    std::string asset;
    // What inside the asset: "asset.json", "infernus.glb node "door_lf" (#12)".
    std::string subject;
    std::string message;
    // How to fix it; may be empty.
    std::string fix;
};

class Report {
public:
    // Diagnostics added from now on belong to this asset.
    void SetAsset(const std::string& asset) { asset_ = asset; }
    const std::string& Asset() const { return asset_; }

    void Add(Severity severity, const std::string& subject, const std::string& message,
             const std::string& fix = std::string());
    void Error(const std::string& subject, const std::string& message,
               const std::string& fix = std::string()) {
        Add(Severity::kError, subject, message, fix);
    }
    void Warning(const std::string& subject, const std::string& message,
                 const std::string& fix = std::string()) {
        Add(Severity::kWarning, subject, message, fix);
    }
    void Info(const std::string& subject, const std::string& message) {
        Add(Severity::kInfo, subject, message);
    }

    const std::vector<Diagnostic>& Diagnostics() const { return diagnostics_; }
    size_t Count(Severity severity) const;
    // True when an error was added for the current asset.
    bool AssetHasErrors() const;

    // Prints the diagnostics grouped by asset, infos only when verbose.
    void Print(std::FILE* out, bool verbose) const;

private:
    std::string asset_;
    std::vector<Diagnostic> diagnostics_;
};

}  // namespace validate
