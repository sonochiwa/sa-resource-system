#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

// mods\ids.json: the model IDs given to asset paths that no vanilla IDE line
// pinned (format.md 2.4). The file is not cache; saves, IPL files and
// scripts refer to these IDs.
namespace registry {

class IdTable {
public:
    // Reads the file; a missing file is an empty table.
    bool Load(const std::wstring& path, std::vector<std::string>& notes);
    // Writes the table when it changed since Load.
    bool Save(const std::wstring& path);

    // The ID recorded for a path key, or -1.
    int32_t Find(const std::string& key) const;
    void Assign(const std::string& key, int32_t id);
    const std::map<std::string, int32_t>& Entries() const { return ids_; }

private:
    std::map<std::string, int32_t> ids_;
    bool dirty_ = false;
};

// The first ID of the free vanilla ranges that is not in `used`: the gaps
// between vanilla IDs first, SA-MP's object range 18631-19999 last. -1 when
// all are taken.
int32_t AllocateId(const std::set<int32_t>& used);

// IDs the engine or SA-MP reserve even though no vanilla IDE line uses them:
// 0-999 and the empty car-group filler 2000.
bool IsReservedId(int32_t id);

}  // namespace registry
