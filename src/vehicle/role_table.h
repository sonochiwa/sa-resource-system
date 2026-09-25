#pragma once

#include <string>

// Frame names the loader writes for vehicle roles (format.md sections 5.2 to
// 5.4). The stock SetClump path finds parts by these names.
namespace vehicle {

struct PartName {
    // The frame that carries the component ID, e.g. door_lf_dummy.
    std::string pivot;
    // The stem of member frames: door_lf gives door_lf_ok, door_lf_dam.
    std::string base;
    bool wheel = false;
    // The wheel whose mesh the engine clones to the other wheels.
    bool mainWheel = false;
    bool chassis = false;
};

// Automobile (vehicles.ide "car") parts. False for a role, side or index the
// class table does not have.
bool AutomobilePart(const std::string& role, const std::string& side, int index, PartName& part);

bool DummyFrameName(const std::string& dummy, std::string& name);
bool UpgradeFrameName(const std::string& slot, bool damaged, std::string& name);

// Frame name of a role-less node: its glTF name with Blender's suffix
// removed, or node<N> when that name could be mistaken for a convention
// (format.md section 3.4).
std::string LooseFrameName(const char* gltfName, size_t nodeIndex);

}  // namespace vehicle
