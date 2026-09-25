#include "converter/formats/gta_plugins.h"

namespace formats {

namespace {

constexpr size_t kSpecularNameSize = 24;

}

ParseStatus ParseNodeName(ByteSpan data, NodeName& node) {
    ByteReader reader(data);
    const ByteSpan text = reader.Take(data.size);
    node.name.assign(reinterpret_cast<const char*>(text.data), text.size);
    for (char c : node.name) {
        node.unusualBytes += c < ' ' || c > '~' ? 1 : 0;
    }
    if (data.size == 0) {
        reader.Fail(ParseFailure::Invalid, "empty node name");
    }
    return reader.Finish("the node name");
}

ParseStatus ParseNightVertexColours(ByteSpan data, uint32_t vertexCount,
                                    NightVertexColours& night) {
    ByteReader reader(data);
    night.present = reader.U32() != 0;
    if (night.present && reader.HasItems(vertexCount, 4)) {
        night.colours.resize(vertexCount);
        for (Rgba& colour : night.colours) {
            colour = reader.ReadRgba();
        }
    }
    return reader.Finish(night.present ? "one colour per vertex" : "the absent-colours flag");
}

ParseStatus ParseReflectionMaterial(ByteSpan data, ReflectionMaterial& reflection) {
    ByteReader reader(data);
    reflection.scaleX = reader.F32();
    reflection.scaleY = reader.F32();
    reflection.offsetX = reader.F32();
    reflection.offsetY = reader.F32();
    reflection.shininess = reader.F32();
    reflection.unused = reader.U32();
    return reader.Finish("the reflection material");
}

ParseStatus ParseSpecularMaterial(ByteSpan data, SpecularMaterial& specular) {
    ByteReader reader(data);
    specular.level = reader.F32();
    specular.texture = reader.FixedString(kSpecularNameSize);
    return reader.Finish("the specular material");
}

ParseStatus ParsePipelineSet(ByteSpan data, uint32_t& pipelineId) {
    ByteReader reader(data);
    pipelineId = reader.U32();
    return reader.Finish("the pipeline ID");
}

}
