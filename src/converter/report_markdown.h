#pragma once

#include "converter/asset_inventory.h"
#include "converter/ide_catalog.h"
#include "converter/texture_usage.h"

#include <string>

// Builds report.md: key numbers first, then texture sharing, librw results and
// the chunk and plugin tables.
std::string BuildMarkdownReport(const Inventory& inventory, const IdeCatalog& catalog,
                                const UsageReport& usage);
