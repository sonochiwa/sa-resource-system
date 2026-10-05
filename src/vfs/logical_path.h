#pragma once

#include <string>
#include <string_view>

// Logical VFS paths (format.md 2.2): segments of printable ASCII separated by
// '/', compared case-insensitively.
namespace vfs {

// True when every segment is non-empty, is not "." or "..", does not end
// with a space or a dot, and holds printable ASCII other than < > : " | ? *
// and the comma.
bool IsValidLogicalPath(std::string_view path);

// The comparison key of a path: lower case, '\' turned into '/'.
std::string PathKey(std::string_view path);

// The last segment; the whole path when it has no '/'.
std::string_view LastSegment(std::string_view path);

// Everything before the last '/'; empty for a single segment.
std::string_view ParentPath(std::string_view path);

// A glTF uri with its %XX escapes decoded: a uri names a file with a space
// as %20 (RFC 3986).
std::string DecodeUri(std::string_view uri);

// A relative path as a uri: every character a uri path cannot hold as it is
// (a space, %, #, ...) as its %XX escape, so DecodeUri gives the path back.
std::string EncodeUri(std::string_view path);

// Joins a directory path and a relative reference that may start with "../"
// segments. Fails when the reference climbs above the root.
bool ResolveRelative(std::string_view directory, std::string_view reference, std::string& out);

// Case-insensitive ASCII comparison, as the game compares names.
bool EqualsIgnoreCase(std::string_view a, std::string_view b);

}  // namespace vfs
