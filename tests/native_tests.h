#pragma once

// The identity of a plugin build that owns the cache: it follows the code and
// data of the PE file, not the stamps of the link. The cache of another
// build is moved aside whole, and the native store keeps one file per name.
namespace tests {

void RunNativeTests();

}  // namespace tests
