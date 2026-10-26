#pragma once

#include <string>

namespace registry { struct Content; }

namespace vfs {

// Refuse incomplete content before native parsers can read null handles.
void RequireNativeContent(const registry::Content* content);
[[noreturn]] void StopForNativeFile(const std::string& path);

}  // namespace vfs
