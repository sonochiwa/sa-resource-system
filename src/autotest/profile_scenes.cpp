#include "autotest/profile_scenes.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <utility>
#include <vector>

namespace autotest {
namespace {

// Pershing Square, looking north over downtown Los Santos.
constexpr ScenePoint kLosSantos[] = {{1480.0f, -1720.0f}};
// A roof in downtown San Fierro, looking down north-east over the financial
// district.
constexpr ScenePoint kSanFierro[] = {{-1880.0f, 820.0f}};
// The south end of the Las Venturas Strip, looking north along it.
constexpr ScenePoint kStrip[] = {{2045.0f, 1150.0f}};
std::vector<ScenePoint> g_drive;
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

ProfileScene g_sceneTable[] = {
    {"ls", kLosSantos, std::size(kLosSantos), 0.0f, 60.0f, false, 10.0f, -10.0f, kViewSeconds,
     0.0f, 0.0f},
    {"sf", kSanFierro, std::size(kSanFierro), 0.0f, 30.0f, false, 30.0f, -20.0f, kViewSeconds,
     0.0f, 0.0f},
    {"lv", kStrip, std::size(kStrip), 0.0f, 25.0f, false, 0.0f, -6.0f, kViewSeconds, 0.0f,
     0.0f},
    {"drive", nullptr, 0, kCarSpeed, 3.0f, false, 0.0f, 0.0f, 0.0, 40.0f, 3.0f, true},
    {"flight", kFlight, std::size(kFlight), kAircraftSpeed, 150.0f, true, 0.0f, 0.0f, 0.0,
     250.0f, 110.0f},
};

float SegmentLength(const ScenePoint& a, const ScenePoint& b) {
    return std::hypot(b.x - a.x, b.y - a.y);
}

}  // namespace

bool SetProfileDriveRoute(const std::wstring& path, std::string& error) {
    std::ifstream input{std::filesystem::path(path)};
    if (!input) {
        error = "a readable XYZ road route is required";
        return false;
    }
    std::vector<ScenePoint> points;
    std::string line;
    while (std::getline(input, line)) {
        if (line.empty()) {
            continue;
        }
        ScenePoint point = {};
        std::string extra;
        std::istringstream row(line);
        if (line.size() > 256 || !(row >> point.x >> point.y >> point.z) || row >> extra ||
            !std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z) ||
            std::fabs(point.x) > 3000.0f || std::fabs(point.y) > 3000.0f ||
            std::fabs(point.z) > 1000.0f || points.size() >= 16384) {
            error = "road route needs bounded finite XYZ points, at most 16384";
            return false;
        }
        if (!points.empty()) {
            const float gap = SegmentLength(points.back(), point);
            if (gap < 0.01f || gap > 100.0f) {
                error = "road route links must span 0.01 to 100 metres in XY";
                return false;
            }
        }
        points.push_back(point);
    }
    if (input.bad() || points.size() < 2) {
        error = "road route is incomplete";
        return false;
    }
    g_drive = std::move(points);
    for (ProfileScene& scene : g_sceneTable) {
        if (std::string(scene.name) == "drive") {
            scene.points = g_drive.data();
            scene.pointCount = g_drive.size();
        }
    }
    return true;
}

const ProfileScene* FindProfileScene(const std::string& name) {
    for (const ProfileScene& scene : g_sceneTable) {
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
            return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t,
                    a.z + (b.z - a.z) * t};
        }
        left -= length;
    }
    return scene.points[scene.pointCount - 1];
}

}  // namespace autotest
