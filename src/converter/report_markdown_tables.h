#pragma once

#include "converter/asset_inventory.h"
#include "converter/ide_catalog.h"

#include <string>

// Reference tables of report.md: plugins, chunk types, archives and IDE files.
void AppendPluginTables(std::string& out, const Inventory& inventory);
void AppendChunkTables(std::string& out, const Inventory& inventory);
void AppendSourceTables(std::string& out, const Inventory& inventory, const IdeCatalog& catalog);
