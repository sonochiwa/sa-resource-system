#pragma once

#include "converter/convert/dff_model.h"
#include "converter/convert/texture_binder.h"
#include "converter/gltf/gltf_document.h"
#include "converter/json_writer.h"

#include <map>
#include <string>
#include <vector>

namespace convert {

// Turns RenderWare materials into glTF materials with extras.gtasa: magic
// colours become paint and light keys, texture-name conventions become
// flags, and the MatFX, reflection and specular plugins become envMap and
// specular. Identical results share one glTF material.
class MaterialBuilder {
public:
    MaterialBuilder(gltf::Document& target, TextureBinder& binder,
                    std::vector<std::string>& conversionNotes);

    bool MaterialFor(const SourceMaterial& material, const std::string& where, int& index,
                     std::string& error);
    // Reflection Material plugins on materials without an environment map;
    // the format keeps reflection values only inside envMap.
    size_t DroppedReflections() const { return droppedReflections; }

private:
    bool BuildExtras(const SourceMaterial& material, const std::string& where,
                     std::string& extras, std::string& error);
    bool WriteEnvMap(JsonWriter& json, const SourceMaterial& material, const std::string& where,
                     std::string& error);
    bool WriteSpecular(JsonWriter& json, const SourceMaterial& material, const std::string& where,
                       std::string& error);
    void NoteOtherEffects(const SourceMaterial& material, const std::string& where);
    std::string UniqueName(const std::string& base);

    gltf::Document& document;
    TextureBinder& textures;
    std::vector<std::string>& notes;
    std::map<std::string, int> byContent;
    std::map<std::string, int> nameUses;
    size_t droppedReflections = 0;
};

}
