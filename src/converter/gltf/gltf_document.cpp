#include "converter/gltf/gltf_document.h"

#include <algorithm>
#include <cstring>
#include <limits>

namespace gltf {

namespace {

// Every accessor component type divides four, so four-byte alignment of each
// buffer view satisfies the glTF alignment rule for all of them.
constexpr size_t kBufferViewAlignment = 4;

}

size_t ComponentCount(AccessorType type) {
    switch (type) {
    case AccessorType::Scalar:
        return 1;
    case AccessorType::Vec2:
        return 2;
    case AccessorType::Vec3:
        return 3;
    case AccessorType::Vec4:
        return 4;
    case AccessorType::Mat4:
        return 16;
    }
    return 1;
}

int Document::AddBufferView(const void* data, size_t size) {
    binary.resize((binary.size() + kBufferViewAlignment - 1) / kBufferViewAlignment *
                  kBufferViewAlignment);
    BufferView view;
    view.offset = binary.size();
    view.length = size;
    binary.resize(binary.size() + size);
    if (size > 0) {
        std::memcpy(binary.data() + view.offset, data, size);
    }
    bufferViews.push_back(view);
    return static_cast<int>(bufferViews.size() - 1);
}

int Document::AddFloatAccessor(const std::vector<float>& values, AccessorType type, bool bounds) {
    Accessor accessor;
    accessor.component = ComponentType::Float;
    accessor.type = type;
    const size_t components = ComponentCount(type);
    accessor.count = values.size() / components;
    accessor.bufferView = AddBufferView(values.data(), values.size() * sizeof(float));
    if (bounds && components == 3 && accessor.count > 0) {
        accessor.hasBounds = true;
        accessor.min.fill(std::numeric_limits<float>::max());
        accessor.max.fill(std::numeric_limits<float>::lowest());
        for (size_t i = 0; i < values.size(); ++i) {
            accessor.min[i % 3] = std::min(accessor.min[i % 3], values[i]);
            accessor.max[i % 3] = std::max(accessor.max[i % 3], values[i]);
        }
    }
    accessors.push_back(accessor);
    return static_cast<int>(accessors.size() - 1);
}

int Document::AddByteAccessor(const std::vector<uint8_t>& values, AccessorType type,
                              bool normalized) {
    Accessor accessor;
    accessor.component = ComponentType::UnsignedByte;
    accessor.type = type;
    accessor.normalized = normalized;
    accessor.count = values.size() / ComponentCount(type);
    accessor.bufferView = AddBufferView(values.data(), values.size());
    accessors.push_back(accessor);
    return static_cast<int>(accessors.size() - 1);
}

int Document::AddShortAccessor(const std::vector<uint16_t>& values, AccessorType type,
                               bool normalized) {
    Accessor accessor;
    accessor.component = ComponentType::UnsignedShort;
    accessor.type = type;
    accessor.normalized = normalized;
    accessor.count = values.size() / ComponentCount(type);
    accessor.bufferView = AddBufferView(values.data(), values.size() * sizeof(uint16_t));
    accessors.push_back(accessor);
    return static_cast<int>(accessors.size() - 1);
}

int Document::AddIndexAccessor(const std::vector<uint32_t>& indices, size_t vertexCount) {
    Accessor accessor;
    accessor.type = AccessorType::Scalar;
    accessor.count = indices.size();
    if (vertexCount <= std::numeric_limits<uint16_t>::max()) {
        std::vector<uint16_t> narrow;
        narrow.reserve(indices.size());
        for (uint32_t index : indices) {
            narrow.push_back(static_cast<uint16_t>(index));
        }
        accessor.component = ComponentType::UnsignedShort;
        accessor.bufferView = AddBufferView(narrow.data(), narrow.size() * sizeof(uint16_t));
    } else {
        accessor.component = ComponentType::UnsignedInt;
        accessor.bufferView = AddBufferView(indices.data(), indices.size() * sizeof(uint32_t));
    }
    accessors.push_back(accessor);
    return static_cast<int>(accessors.size() - 1);
}

int Document::AddNode(Node node) {
    nodes.push_back(std::move(node));
    return static_cast<int>(nodes.size() - 1);
}

}
