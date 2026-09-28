#pragma once

// Registers and binds every streamed resource from the content: the game
// opens no IMG archive (vfs/image_list.h), so where
// CStreaming::LoadCdDirectory would read their directories the texture
// dictionaries, animation blocks and streamed files of maps/streaming.json
// are registered in the vanilla order, and the models of served assets,
// their texture dictionaries and paintjobs, the named models, the texture
// folders and the streamed files are bound to the virtual image. The
// streaming buffer is sized for the largest of them.
namespace vfs {

// Hooks CStreaming::InitImageList, LoadCdDirectory and CdStreamRead
// together; all or none are created. They become live with
// core::ApplyQueuedHooks().
bool CreateStreamingHooks();

}  // namespace vfs