#pragma once

namespace tests {

// The JSON Schema subset and the embedded format schemas (schema_tests.cpp).
void RunSchemaTests();

// ResourceConverter validate on generated mods: inputs, manifests, glb
// structure, vehicle, ped and collision rules (validate_tests.cpp).
void RunValidateTests();

}  // namespace tests
