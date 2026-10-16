#pragma once

#include <cstddef>
#include <string>

// The scenes of the profile test (profile_test.h): fixed views of the
// densest parts of the three cities, a drive at car speed from Los Santos
// through the countryside to San Fierro, and a flight over Los Santos at
// aircraft speed.
namespace autotest {

struct ScenePoint {
    float x, y;
    float z = 0.0f;
};

struct ProfileScene {
    const char* name;
    // A fixed view has one point, a path at least two.
    const ScenePoint* points;
    size_t pointCount;
    // Metres per second along the path; 0 for a fixed view.
    float speed;
    // The camera's height above the ground, or above sea level with altitude.
    float height;
    bool altitude;
    // Fixed views: the direction of the camera, in degrees clockwise from
    // north and up from the horizon, and the seconds recorded.
    float heading;
    float pitch;
    double seconds;
    // Paths: the camera looks at the path this far ahead and this far below
    // the camera.
    float lookAhead;
    float lookDown;
    // Paths along roads: the height of the route picks the road among the
    // surfaces stacked at a point; its collision sets the camera height.
    bool sourceHeight = false;
};

bool SetProfileDriveRoute(const std::wstring& path, std::string& error);

// The scene of a name, or nullptr.
const ProfileScene* FindProfileScene(const std::string& name);

// The names of every scene, comma-separated, in the order they run by default.
const char* DefaultProfileScenes();

float PathLength(const ProfileScene& scene);

// The point at a distance along the path, clamped to its ends.
ScenePoint PathPoint(const ProfileScene& scene, float distance);

}  // namespace autotest
