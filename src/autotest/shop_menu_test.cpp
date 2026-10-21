#include "autotest/shop_menu_test.h"

#include "autotest/upgrade_test.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/frontend.h"
#include "game/shop_menu_test_addresses.h"
#include "game/shop_ui_test_addresses.h"
#include "game/test_addresses.h"
#include "game/upgrade_addresses.h"
#include "game/upgrade_test_addresses.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace autotest {
namespace {

enum class Phase {
    kDisabled, kWait, kCategories, kWheels, kListHold, kItemView, kPreview, kConfirm, kDone
};
Phase g_phase = Phase::kDisabled;
DWORD g_start = 0;
DWORD g_next = 0;
DWORD g_until = 0;
bool g_cross = false;
int32_t g_part = -1;
int32_t g_balance = 0;
constexpr int32_t kPrice = 25;
constexpr DWORD kPreviewMs = 20000;
constexpr DWORD kResultHoldMs = 15000;

struct Menu {
    int32_t selected = -1;
    std::vector<std::string> labels;
};

template <typename T>
const T& Field(const void* object, size_t offset) {
    return *reinterpret_cast<const T*>(static_cast<const uint8_t*>(object) + offset);
}

int32_t Balance() {
    return Field<int32_t>(reinterpret_cast<const void*>(game::kShopTestPlayerInfo),
                          game::kShopTestPlayerMoney);
}

const char* Text(const char* key) {
    using Get = const char*(__thiscall*)(void*, const char*);
    const char* text = reinterpret_cast<Get>(game::kTextGet.address)(
        reinterpret_cast<void*>(game::kTheText), key);
    return text ? text : "";
}

bool ReadMenu(Menu& result) {
    const int8_t index = *reinterpret_cast<const int8_t*>(game::kShopMenuCurrent);
    if (index < 0 || index > 1 ||
        reinterpret_cast<const uint8_t*>(game::kShopMenuActive)[index] == 0) {
        return false;
    }
    const auto* menu = reinterpret_cast<const uint8_t* const*>(game::kShopMenuPointers)[index];
    if (!menu || Field<uint8_t>(menu, game::kShopMenuType) != 0) {
        return false;
    }
    const auto count = Field<uint8_t>(menu, game::kShopMenuRowCount);
    result.selected = Field<int8_t>(menu, game::kShopMenuSelected);
    if (count == 0 || count > game::kShopMenuMaximumRows || result.selected < 0 ||
        result.selected >= count) {
        return false;
    }
    for (size_t row = 0; row < count; ++row) {
        char key[game::kShopMenuKeySize + 1] = {};
        std::memcpy(key, menu + game::kShopMenuRowTitles + row * game::kShopMenuKeySize,
                    game::kShopMenuKeySize);
        result.labels.emplace_back(key[0] ? Text(key) : "");
    }
    return true;
}

int32_t Find(const Menu& menu, const char* label) {
    for (size_t i = 0; i < menu.labels.size(); ++i) {
        if (menu.labels[i] == label) {
            return static_cast<int32_t>(i);
        }
    }
    return -1;
}

void Pulse(bool cross, DWORD now) {
    g_cross = cross;
    g_until = now + 80;
    g_next = now + 500;
    core::Log("shop menu test: native pad %s", cross ? "Cross" : "analogue Down");
}

void Fail(const char* reason) {
    core::Log("shop menu test: FAILED %s; balance %d original %d", reason, Balance(), g_balance);
    g_phase = Phase::kDisabled;
    game::RequestQuit();
}

void Navigate(const Menu& menu, DWORD now) {
    const bool category = g_phase == Phase::kCategories;
    const int32_t target = Find(menu, category ? "Wheels" : "UI Ring");
    if (target < 0) {
        return;
    }
    core::Log("shop menu test: %s selected %d target %d rows %u label '%s'",
              category ? "categories" : "wheels", menu.selected, target,
              static_cast<unsigned>(menu.labels.size()), menu.labels[menu.selected].c_str());
    if (menu.selected != target) {
        Pulse(false, now);
    } else if (category) {
        Pulse(true, now);
        g_phase = Phase::kWheels;
        g_next = now + 1000;
    } else {
        const int32_t price = reinterpret_cast<int32_t(__cdecl*)(uint32_t)>(
            game::kShopGetPrice.address)(static_cast<uint32_t>(g_part));
        if (price != kPrice || Balance() != g_balance) {
            Fail("preview price or wallet differs");
            return;
        }
        core::Log("shop menu test: LIST_SELECTED id %d price %d money %d",
                  g_part, price, g_balance);
        g_phase = Phase::kListHold;
        g_next = now + 1000;
    }
}

void AwaitItemView(const Menu& menu, uint8_t* car, DWORD now) {
    const auto fitted = FittedUpgrades(car);
    if (menu.labels.size() != 1 || Find(menu, "UI Ring") != menu.selected ||
        std::find(fitted.begin(), fitted.end(), g_part) == fitted.end()) {
        return;
    }
    const int32_t price = reinterpret_cast<int32_t(__cdecl*)(uint32_t)>(
        game::kShopGetPrice.address)(static_cast<uint32_t>(g_part));
    if (price != kPrice || Balance() != g_balance) {
        Fail("item view price or balance differs");
        return;
    }
    core::Log("shop menu test: PREVIEW id %d price %d money %d; stock item view, "
              "fitted preview yes; purchase not confirmed", g_part, price, g_balance);
    g_phase = Phase::kPreview;
    g_next = now + kPreviewMs;
}

void ConfirmPurchase(uint8_t* car, DWORD now) {
    const auto fitted = FittedUpgrades(car);
    if (Balance() == g_balance - kPrice &&
        std::find(fitted.begin(), fitted.end(), g_part) != fitted.end()) {
        core::Log("shop menu test: PASSED native menu purchase id %d price %d "
                  "money %d -> %d fitted yes; no Buy/wallet/save writes",
                  g_part, kPrice, g_balance, Balance());
        g_phase = Phase::kDone;
        g_next = now + kResultHoldMs;
    }
}

}  // namespace

bool PrepareShopMenuTest(bool fixture) {
    char flag[4] = {};
    const DWORD length = GetEnvironmentVariableA("RESOURCESYSTEM_SHOP_UI_PURCHASE_TEST", flag, 4);
    if (length == 0) {
        return true;
    }
    if (length != 1 || flag[0] != '1' || !fixture ||
        GetEnvironmentVariableA("RESOURCESYSTEM_PHYSICAL_DRIVE_TEST", nullptr, 0) != 0 ||
        GetEnvironmentVariableA("RESOURCESYSTEM_PHYSICAL_FLIGHT_TEST", nullptr, 0) != 0 ||
        !core::VerifyPattern(game::kTextGet) || !core::VerifyPattern(game::kShopGetPrice) ||
        !core::VerifyPattern(game::kShopMenuLayout) ||
        !core::VerifyPattern(game::kShopMenuRowsLayout)) {
        return false;
    }
    g_phase = Phase::kWait;
    return true;
}

void DriveShopMenuTestPad() {
    if (g_phase == Phase::kDisabled) {
        return;
    }
    const bool active = g_until != 0 && static_cast<int32_t>(g_until - GetTickCount()) > 0;
    auto* pad = reinterpret_cast<uint8_t*>(game::kPlayerPad);
    *reinterpret_cast<int16_t*>(pad + game::kPadButtonCross) = active && g_cross ? 255 : 0;
    *reinterpret_cast<int16_t*>(pad + game::kPadLeftStickY) = active && !g_cross ? 128 : 0;
}

void RunShopMenuTest(uint8_t* car) {
    if (g_phase == Phase::kDisabled) {
        return;
    }
    const DWORD now = GetTickCount();
    if (!g_start) {
        g_start = now;
        g_balance = Balance();
        g_part = ModelIdOf("ui_ring");
        if (g_part < 0 || g_balance < kPrice) {
            Fail("owned ui_ring or affordable wallet missing");
            return;
        }
    }
    if (now - g_start > 90000) {
        Fail("native menu flow timed out");
        return;
    }
    if (now < g_next) {
        return;
    }
    if (g_phase == Phase::kDone) {
        g_phase = Phase::kDisabled;
        game::RequestQuit();
        return;
    }
    if (g_phase == Phase::kConfirm) {
        ConfirmPurchase(car, now);
        return;
    }
    Menu menu;
    if (!ReadMenu(menu)) {
        return;
    }
    if (g_phase == Phase::kWait && Find(menu, "Wheels") >= 0) {
        g_phase = Phase::kCategories;
    }
    if (g_phase == Phase::kListHold) {
        Pulse(true, now);
        g_phase = Phase::kItemView;
    } else if (g_phase == Phase::kItemView) {
        AwaitItemView(menu, car, now);
    } else if (g_phase == Phase::kPreview) {
        if (Find(menu, "UI Ring") != menu.selected || Balance() != g_balance) {
            Fail("preview selection or balance changed before confirm");
            return;
        }
        Pulse(true, now);
        g_phase = Phase::kConfirm;
    } else {
        Navigate(menu, now);
    }
}

}  // namespace autotest
