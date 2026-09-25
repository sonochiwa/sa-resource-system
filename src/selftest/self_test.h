#pragma once

#include <cstdint>

// Debug-build check of the loader: once the game runs, the test vehicle is
// requested and its loaded model is dumped to the log.
namespace selftest {

// Test vehicle: model 411, INFERNUS.
constexpr int32_t kTestModelId = 411;

// Hooks CGame::Process; live after core::ApplyQueuedHooks().
bool CreateSelfTestHook();

}  // namespace selftest
