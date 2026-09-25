#include "converter/report_json_files.h"

#include "converter/ascii_text.h"
#include "converter/report_summary.h"
#include "converter/rw_ids.h"

#include <map>

namespace {

void WriteLibrwLoad(JsonWriter& json, const LibrwLoad& load) {
    json.BoolField("ok", load.ok);
    json.StringField("error", load.error);
    json.BeginArrayField("messages");
    for (const std::string& message : load.messages) {
        json.String(message);
    }
    json.EndArray();
}

void WriteTextureList(JsonWriter& json, const UsageReport& usage) {
    json.BeginArrayField("textures");
    for (const TextureUse& use : usage.textures) {
        json.BeginObject();
        json.StringField("txd", use.txd->name);
        json.StringField("source", use.txd->source);
        json.StringField("name", use.texture->name);
        json.StringField("format", DescribeTextureFormat(*use.texture));
        json.UIntField("width", use.texture->width);
        json.UIntField("height", use.texture->height);
        json.UIntField("levels", use.texture->levels);
        json.UIntField("rgbaBytes", use.rgbaBytes);
        json.UIntField("storedBytes", use.texture->storedBytes);
        json.UIntField("models", use.models);
        json.EndObject();
    }
    json.EndArray();
}

void WriteUnresolved(JsonWriter& json, const UsageReport& usage) {
    std::map<std::string, size_t> byReason;
    for (const UnresolvedReference& reference : usage.unresolved) {
        ++byReason[UnresolvedReasonText(reference.reason)];
    }
    json.BeginObjectField("unresolvedByReason");
    for (const auto& [reason, count] : byReason) {
        json.UIntField(reason, count);
    }
    json.EndObject();
    json.BeginArrayField("unresolved");
    for (const UnresolvedReference& reference : usage.unresolved) {
        json.BeginObject();
        json.StringField("model", reference.model);
        json.StringField("txd", reference.txd);
        json.StringField("texture", reference.texture);
        json.StringField("role", TextureRoleName(reference.role));
        json.StringField("reason", UnresolvedReasonText(reference.reason));
        json.EndObject();
    }
    json.EndArray();
}

void WriteBindings(JsonWriter& json, const UsageReport& usage) {
    json.BeginArrayField("models");
    for (const ModelBinding& binding : usage.bindings) {
        json.BeginObject();
        json.StringField("model", binding.model);
        json.StringField("txd", binding.txd);
        json.StringField("binding", BindingOriginName(binding.origin));
        json.StringField("dffSource", binding.dff->source);
        json.EndObject();
    }
    json.EndArray();
    json.BeginArrayField("ideModelsWithoutDff");
    for (const std::string& model : usage.ideModelsWithoutDff) {
        json.String(model);
    }
    json.EndArray();
    json.BeginArrayField("txdsWithoutModels");
    for (const TxdRecord* txd : usage.txdsWithoutModels) {
        json.BeginObject();
        json.StringField("source", txd->source);
        json.StringField("name", txd->name);
        json.UIntField("textures", txd->textures.size());
        json.EndObject();
    }
    json.EndArray();
}

}

void WriteTextureUsageJson(JsonWriter& json, const UsageReport& usage) {
    json.BeginObjectField("textureUsage");
    json.UIntField("ideModels", usage.ideModels);
    json.UIntField("duplicateIdeModelLines", usage.duplicateIdeModels);
    json.UIntField("shadowedDffs", usage.shadowedDffs);
    json.UIntField("shadowedTxds", usage.shadowedTxds);
    json.UIntField("references", usage.references);
    json.UIntField("resolved", usage.resolved);
    json.BeginArrayField("distribution");
    for (size_t bucket = 0; bucket < kUsageBucketCount; ++bucket) {
        json.BeginObject();
        json.StringField("models", UsageBucketLabel(bucket));
        json.UIntField("textures", usage.distribution[bucket]);
        json.EndObject();
    }
    json.EndArray();
    WriteUnresolved(json, usage);
    WriteBindings(json, usage);
    WriteTextureList(json, usage);
    json.EndObject();
}

void WriteDffFilesJson(JsonWriter& json, const Inventory& inventory) {
    json.BeginArrayField("dffs");
    for (const DffRecord& dff : inventory.dffs) {
        json.BeginObject();
        json.StringField("source", dff.source);
        json.StringField("name", dff.name);
        json.UIntField("bytes", dff.bytes);
        json.StringField("version", FormatLibraryVersion(dff.version));
        json.BeginArrayField("topLevelChunks");
        for (uint32_t type : dff.rootTypes) {
            json.String(ChunkLabel(type));
        }
        json.EndArray();
        json.StringField("chunkWalkError", dff.scanError);
        json.BeginObjectField("librw");
        WriteLibrwLoad(json, dff.librw);
        json.UIntField("atomics", dff.librw.atomics);
        json.UIntField("clumps", dff.librw.clumps.size());
        json.EndObject();
        json.BeginArrayField("textureReferences");
        for (const TextureReference& reference : dff.textureRefs) {
            json.BeginObject();
            json.StringField("name", reference.name);
            json.StringField("mask", reference.mask);
            json.StringField("role", TextureRoleName(reference.role));
            json.EndObject();
        }
        json.EndArray();
        json.EndObject();
    }
    json.EndArray();
}

void WriteTxdFilesJson(JsonWriter& json, const Inventory& inventory) {
    json.BeginArrayField("txds");
    for (const TxdRecord& txd : inventory.txds) {
        std::map<std::string, const LibrwTextureDecode*> decodes;
        for (const LibrwTextureDecode& decode : txd.librw.textures) {
            decodes.emplace(ToLowerAscii(decode.name), &decode);
        }
        json.BeginObject();
        json.StringField("source", txd.source);
        json.StringField("name", txd.name);
        json.UIntField("bytes", txd.bytes);
        json.StringField("version", FormatLibraryVersion(txd.version));
        json.StringField("chunkWalkError", txd.scanError);
        json.BeginObjectField("librw");
        WriteLibrwLoad(json, txd.librw);
        json.EndObject();
        json.BeginArrayField("textures");
        for (const NativeTexture& texture : txd.textures) {
            const auto decode = decodes.find(ToLowerAscii(texture.name));
            json.BeginObject();
            json.StringField("name", texture.name);
            json.StringField("format", DescribeTextureFormat(texture));
            json.UIntField("width", texture.width);
            json.UIntField("height", texture.height);
            json.UIntField("depth", texture.depth);
            json.UIntField("levels", texture.levels);
            json.UIntField("storedBytes", texture.storedBytes);
            json.BoolField("decoded", decode != decodes.end() && decode->second->ok);
            json.BoolField("paletteExpanded",
                           decode != decodes.end() && decode->second->expandedPalette);
            json.StringField("decodeError", decode != decodes.end() ? decode->second->error
                                                                    : "not loaded by librw");
            json.EndObject();
        }
        json.EndArray();
        json.EndObject();
    }
    json.EndArray();
}
