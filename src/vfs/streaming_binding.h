#pragma once

// Replaces the IMG binding of every resource the virtual file system
// provides: after CStreaming::LoadCdDirectory has read the IMG directories
// (so slot order stays vanilla), the models of served assets, their texture
// dictionaries and paintjobs, and the streamed map, path, recording and
// script files are rebound to the virtual image, and the streaming buffer is
// sized for the largest of them.
namespace vfs {

// Hooks CStreaming::LoadCdDirectory and CdStreamRead together; both or
// neither are created. They become live with core::ApplyQueuedHooks().
bool CreateStreamingHooks();

}  // namespace vfs
