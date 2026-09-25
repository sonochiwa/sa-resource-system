#pragma once

#include "converter/asset_inventory.h"
#include "converter/json_writer.h"
#include "converter/texture_usage.h"

// Sections of report.json with one entry per file, texture or model.
void WriteTextureUsageJson(JsonWriter& json, const UsageReport& usage);
void WriteDffFilesJson(JsonWriter& json, const Inventory& inventory);
void WriteTxdFilesJson(JsonWriter& json, const Inventory& inventory);
