#include "engine_tests.h"

#include "converter/verify/engine_compare.h"
#include "converter/verify/engine_geometry.h"
#include "converter/verify/vehicle_setup.h"
#include "test_support.h"

#include <cstdio>
#include <string>
#include <vector>

namespace tests {
namespace {

using verify::CompareReport;
using verify::EngineClump;
using verify::LoaderLayout;
using vehicle::VehicleClass;

// A frame at the given position; -1 bone for a frame without HAnim data.
verify::EngineFrame Frame(const std::string& name, int parent, float x = 0.0f, int bone = -1) {
    verify::EngineFrame frame{name, parent, bone};
    frame.matrix = {1, 0, 0, 0, 1, 0, 0, 0, 1, x, 0, 0};
    return frame;
}

bool Mentions(const std::vector<std::string>& lines, const std::string& text) {
    for (const std::string& line : lines) {
        if (line.find(text) != std::string::npos) {
            return true;
        }
    }
    return false;
}

CompareReport Compare(const EngineClump& dff, const EngineClump& loader, LoaderLayout layout) {
    CompareReport report;
    verify::CompareEngineClumps(dff, loader, layout, VehicleClass::kAutomobile, report);
    return report;
}

// The engine reads and destroys the dummy its search meets first: the later
// of two frames of one parent, as RwFrameAddChild puts new children first.
void TestDuplicateDummies() {
    EngineClump dff;
    dff.frames = {Frame("car", -1), Frame("taillights", 0), Frame("chassis", 0),
                  Frame("taillights", 0, 2.0f)};
    const verify::VehicleSetup setup = verify::SetUpVehicle(dff, VehicleClass::kAutomobile);
    Check(setup.keys[3] == "dummy taillights" && setup.destroyed[3] && !setup.found[1] &&
              setup.keys[1] == "taillights" && setup.keys[2] == "part chassis",
          "the search finds the later of two same-named siblings first");

    EngineClump loader = dff;
    loader.frames[1].name = "~taillights";
    CompareReport report = Compare(dff, loader, LoaderLayout::kVehicle);
    Check(report.differences.empty() &&
              Mentions(report.explained, "frame taillights is named ~taillights"),
          "a frame no search reaches may carry the loader's ~");

    loader.frames[1].name = "taillights";
    loader.frames[3].name = "~taillights";
    report = Compare(dff, loader, LoaderLayout::kVehicle);
    Check(Mentions(report.differences, "frame dummy taillights matrix"),
          "the dummy the engine reads is compared even though the engine destroys it");
}

// Extras fill slots in name order; their names are not read again.
void TestExtraSlots() {
    EngineClump dff;
    dff.frames = {Frame("car", -1), Frame("chassis", 0), Frame("extra1", 1, 1.0f),
                  Frame("extra4", 1, 2.0f)};
    dff.atomics = {{2, {}}, {3, {}}};
    EngineClump loader = dff;
    loader.frames[3].name = "extra2";
    const CompareReport report = Compare(dff, loader, LoaderLayout::kVehicle);
    Check(report.differences.empty() &&
              Mentions(report.explained, "extra frame extra4 is named extra2"),
          "an extra keeps its slot under the name of its slot");
}

// Every frame below a damageable part goes; its atomics move to the part, and
// only the render callbacks read their frame names before that.
void TestCollapsedParts() {
    EngineClump dff;
    dff.frames = {Frame("car", -1), Frame("chassis", 0), Frame("bonnet_dummy", 1),
                  Frame("bonnet_ok ", 2), Frame("junk", 2)};
    dff.atomics = {{3, {}}};
    EngineClump loader;
    loader.frames = {Frame("car", -1), Frame("chassis", 0), Frame("bonnet_dummy", 1),
                     Frame("~windscreen_x", 2), Frame("bonnet_ok", 2)};
    loader.atomics = {{4, {}}};
    CompareReport report = Compare(dff, loader, LoaderLayout::kVehicle);
    Check(report.differences.empty() && Mentions(report.explained, "render callbacks read"),
          "the members of a collapsed part pair by part, their names by render tests");

    loader.frames[4].name = "bonnet_vlo";
    report = Compare(dff, loader, LoaderLayout::kVehicle);
    Check(Mentions(report.differences, "render callbacks read the names differently"),
          "a member name the render callbacks read otherwise is a difference");
    Check(verify::RenderNameTests("windscreen_ok", VehicleClass::kAutomobile) !=
                  verify::RenderNameTests("~windscreen_ok", VehicleClass::kAutomobile) &&
              verify::RenderNameTests("windscreen_ok", VehicleClass::kPlane) ==
                  verify::RenderNameTests("~windscreen_ok", VehicleClass::kPlane),
          "only the classes whose callback tests it read the windscreen prefix");
}

// A clump without skin keeps no HAnim data in the loader; its frames pair by
// name and the dropped data is explained.
void TestRigidHAnim() {
    EngineClump dff;
    dff.frames = {Frame("", -1), Frame("door_frame", 0, 0.0f, 0), Frame("door", 1, 1.0f, 1)};
    dff.atomics = {{2, {}}};
    EngineClump loader;
    loader.frames = {Frame("", -1), Frame("door_frame", 0), Frame("door", 1, 1.0f)};
    loader.atomics = {{2, {}}};
    const CompareReport report = Compare(dff, loader, LoaderLayout::kAnimatedObject);
    Check(report.differences.empty() && Mentions(report.explained, "2 frames carry HAnim data"),
          "the HAnim data of a clump without skin is explained, its frames pair by name");
}

// glTF holds one weight per joint and vertex: a bone listed twice comes back
// as the sum.
void TestRepeatedBones() {
    verify::EngineGeometry dff;
    dff.skinned = true;
    dff.skin.indices = {{1, 1, 0, 0}};
    dff.skin.weights = {{0.5f, 0.25f, 0, 0}};
    verify::EngineGeometry loader = dff;
    loader.skin.indices = {{1, 0, 0, 0}};
    loader.skin.weights = {{0.75f, 0, 0, 0}};
    CompareReport report;
    verify::CompareEngineGeometry("atomic", dff, loader, report);
    Check(report.differences.empty() && Mentions(report.explained, "list a bone twice"),
          "a repeated bone summed is explained");
    loader.skin.weights = {{0.7f, 0, 0, 0}};
    report = {};
    verify::CompareEngineGeometry("atomic", dff, loader, report);
    Check(Mentions(report.differences, "skin weights"), "other weights are a difference");
}

}  // namespace

void RunEngineTests() {
    std::printf("engine\n");
    TestDuplicateDummies();
    TestExtraSlots();
    TestCollapsedParts();
    TestRigidHAnim();
    TestRepeatedBones();
}

}  // namespace tests
