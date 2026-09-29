#pragma once

#include <cstdint>
#include <string>

// One model of an autotest model list: loaded through the streaming as the
// game loads it, dumped by its kind (vehicle_dump.h, ped_dump.h,
// object_dump.h) and released again.
namespace autotest {

// Marks a model deletable and removes it, with its texture dictionary and
// paintjob dictionaries, once nothing references them.
void ReleaseModel(int32_t modelId);

// A world object, time object, weapon or clump object model.
bool IsObjectModel(void* modelInfo);

// Requests the model (a special character slot by the IMG name `slotName`,
// when not empty), loads it with its paintjob dictionaries, dumps it and
// releases it. MODEL_MALE01 stays loaded, as the game keeps it.
void TestModel(int32_t modelId, const std::string& slotName);

// Dumps a model that is loaded, by its kind.
void DumpModel(int32_t modelId);

}  // namespace autotest
