#pragma once

#include "converter/asset_inventory.h"
#include "converter/ide_catalog.h"
#include "converter/texture_usage.h"

#include <string>

// Builds report.json: every number of report.md plus the per-file data behind it.
std::string BuildJsonReport(const Inventory& inventory, const IdeCatalog& catalog,
                            const UsageReport& usage);
