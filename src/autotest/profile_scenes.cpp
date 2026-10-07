#include "autotest/profile_scenes.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace autotest {
namespace {

// Pershing Square, looking north over downtown Los Santos.
constexpr ScenePoint kLosSantos[] = {{1480.0f, -1720.0f}};
// A roof in downtown San Fierro, looking down north-east over the financial
// district.
constexpr ScenePoint kSanFierro[] = {{-1880.0f, 820.0f}};
// The south end of the Las Venturas Strip, looking north along it.
constexpr ScenePoint kStrip[] = {{2045.0f, 1150.0f}};
// Pershing Square, Santa Maria Beach, the Flint bridge, Flint County,
// Leafy Hollow, Foster Valley, Doherty, downtown San Fierro: about 4.9 km.
constexpr ScenePoint kDrive[] = {
    {1480.0f, -1740.0f}, {410.0f, -1800.0f},  {50.0f, -1550.0f},  {-500.0f, -1400.0f},
    {-1100.0f, -1000.0f}, {-1700.0f, -600.0f}, {-2030.0f, 150.0f}, {-1880.0f, 820.0f},
};
// The airport, downtown, Vinewood, East Los Santos, Ganton, the docks and
// Verona Beach: about 6 km.
constexpr ScenePoint kFlight[] = {
    {1700.0f, -2450.0f}, {1500.0f, -1600.0f}, {1300.0f, -850.0f}, {2500.0f, -1000.0f},
    {2500.0f, -1700.0f}, {2750.0f, -2350.0f}, {1000.0f, -2100.0f},
};

// 40 m/s is 144 km/h, a fast car; 70 m/s is 252 km/h, a light aircraft.
constexpr float kCarSpeed = 40.0f;
constexpr float kAircraftSpeed = 70.0f;
constexpr double kViewSeconds = 20.0;

constexpr ProfileScene kScenes[] = {
    {"ls", kLosSantos, std::size(kLosSantos), 0.0f, 60.0f, false, 10.0f, -10.0f, kViewSeconds,
     0.0f, 0.0f},
    {"sf", kSanFierro, std::size(kSanFierro), 0.0f, 30.0f, false, 30.0f, -20.0f, kViewSeconds,
     0.0f, 0.0f},
    {"lv", kStrip, std::size(kStrip), 0.0f, 25.0f, false, 0.0f, -6.0f, kViewSeconds, 0.0f,
     0.0f},
    {"drive", kDrive, std::size(kDrive), kCarSpeed, 3.0f, false, 0.0f, 0.0f, 0.0, 40.0f, 3.0f},
    {"flight", kFlight, std::size(kFlight), kAircraftSpeed, 150.0f, true, 0.0f, 0.0f, 0.0,
     250.0f, 110.0f},
};

float SegmentLength(const ScenePoint& a, const ScenePoint& b) {
    return std::hypot(b.x - a.x, b.y - a.y);
}

}  // namespace

const ProfileScene* FindProfileScene(const std::string& name) {
    for (const ProfileScene& scene : kScenes) {
        if (name == scene.name) {
            return &scene;
        }
    }
    return nullptr;
}

const char* DefaultProfileScenes() {
    return "ls,sf,lv,drive,flight";
}

float PathLength(const ProfileScene& scene) {
    float length = 0.0f;
    for (size_t i = 1; i < scene.pointCount; ++i) {
        length += SegmentLength(scene.points[i - 1], scene.points[i]);
    }
    return length;
}

ScenePoint PathPoint(const ProfileScene& scene, float distance) {
    float left = std::max(distance, 0.0f);
    for (size_t i = 1; i < scene.pointCount; ++i) {
        const ScenePoint& a = scene.points[i - 1];
        const ScenePoint& b = scene.points[i];
        const float length = SegmentLength(a, b);
        if (left <= length) {
            const float t = length > 0.0f ? left / length : 0.0f;
            return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
        }
        left -= length;
    }
    return scene.points[scene.pointCount - 1];
}

}  // namespace autotest
