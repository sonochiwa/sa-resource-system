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
// colours become paint and light keys with the stored colour kept as
// legacyColor, texture-name conventions become flags, and the MatFX,
// reflection and specular plugins become envMap, dualTexture, bumpMap and
// specular, and records texture hints. Colours are written linear.
// Identical results share one glTF material.
class MaterialBuilder {
public:
    MaterialBuilder(gltf::Document& target, TextureBinder& binder,
                    std::vector<std::string>& conversionNotes);

    bool MaterialFor(const SourceMaterial& material, const std::string& where, int& index,
                     std::string& error);
    // glTF materials whose texture is a paintjob placeholder (remap), with the
    // DFF material they came from.
    const std::map<int, SourceMaterial>& RemapMaterials() const { return remapMaterials; }
    // A copy of a remap material with its base colour texture and hint replaced,
    // for a paintjob variant; -1 on failure.
    int PaintjobCopy(int material, int texture, const TextureImage& paintjob,
                     const std::string& variant, std::string& error);
    // World objects: magic colours and texture names mean nothing, so no
    // paint, light, plate, remap or dirt keys are derived.
    void DisableVehicleConventions() { vehicleConventions = false; }
    // The UV Animation Dictionary the materials' uvAnimations name.
    void SetUvAnimations(const std::vector<formats::UvAnimation>* dictionary) {
        uvAnimations = dictionary;
    }

private:
    bool BuildExtras(const SourceMaterial& material, const std::string& where,
                     const TextureImage* paintjob, std::string& extras, std::string& error);
    bool WriteEnvMap(JsonWriter& json, const SourceMaterial& material, const std::string& where,
                     std::string& error);
    bool WriteSpecular(JsonWriter& json, const SourceMaterial& material, const std::string& where,
                       std::string& error);
    bool WriteMatFx(JsonWriter& json, const SourceMaterial& material, const std::string& where,
                    std::string& error);
    // An effect texture no dictionary of the model has keeps its name, with
    // a note: the game finds no texture for it either.
    bool EffectTexture(const std::string& name, const std::string& what,
                       const std::string& where, std::string& reference, std::string& error);
    void WriteTextureHints(JsonWriter& json, const SourceMaterial& material,
                           const TextureImage* paintjob);
    void NoteOtherEffects(const SourceMaterial& material, const std::string& where);
    void WriteUvAnimations(JsonWriter& json, const SourceMaterial& material,
                           const std::string& where);
    std::string UniqueName(const std::string& base);

    gltf::Document& document;
    TextureBinder& textures;
    std::vector<std::string>& notes;
    std::map<std::string, int> byContent;
    std::map<std::string, int> nameUses;
    std::map<int, SourceMaterial> remapMaterials;
    bool vehicleConventions = true;
    const std::vector<formats::UvAnimation>* uvAnimations = nullptr;
};

}
