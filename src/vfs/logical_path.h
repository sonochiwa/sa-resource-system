#pragma once

#include <string>
#include <string_view>

// Logical VFS paths (format.md 2.4): ASCII segments of A-Z a-z 0-9 _ - .
// separated by '/', compared case-insensitively.
namespace vfs {

// True when every segment is non-empty, uses only the allowed characters and
// is not "." or "..".
bool IsValidLogicalPath(std::string_view path);

// The comparison key of a path: lower case, '\' turned into '/'.
std::string PathKey(std::string_view path);

// The last segment; the whole path when it has no '/'.
std::string_view LastSegment(std::string_view path);

// Everything before the last '/'; empty for a single segment.
std::string_view ParentPath(std::string_view path);

// Joins a directory path and a relative reference that may start with "../"
// segments. Fails when the reference climbs above the root.
bool ResolveRelative(std::string_view directory, std::string_view reference, std::string& out);

// Case-insensitive ASCII comparison, as the game compares names.
bool EqualsIgnoreCase(std::string_view a, std::string_view b);

}  // namespace vfs
