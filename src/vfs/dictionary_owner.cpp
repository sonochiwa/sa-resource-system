#include "vfs/dictionary_owner.h"

namespace vfs {

bool OwnsDictionary(registry::AssetType type) {
    return type == registry::AssetType::kVehicle || type == registry::AssetType::kPed;
}

const DictionaryUser* SlotOwner(const std::vector<DictionaryUser>& users) {
    for (const DictionaryUser& user : users) {
        if (OwnsDictionary(user.type)) {
            return &user;
        }
    }
    return users.empty() ? nullptr : &users.front();
}

}  // namespace vfs
