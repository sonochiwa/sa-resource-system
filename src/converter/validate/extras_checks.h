#pragma once

#include "converter/validate/glb_check.h"
#include "converter/validate/report.h"
#include "converter/validate/schemas.h"

#include <string>

namespace validate {

// Validates every extras.gtasa object of the glb against its schema
// definition (node, mesh, material, scene) and warns about gtasa data on
// objects the loader never reads (asset, images, textures, samplers).
void CheckExtras(const GlbCheck& glb);

// Reports schema issues of one JSON value: unknown keys as warnings (the
// loader ignores them), everything else as errors. `prefix` is prepended to
// the issue locations ("extras.gtasa").
void ReportSchemaIssues(const JsonSchema& schema, const core::JsonValue& value,
                        const std::string& pointer, const std::string& prefix,
                        const std::string& subject, bool unknownKeysAreErrors, Report& report);

}  // namespace validate
