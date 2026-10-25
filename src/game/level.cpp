// game/level.cpp - see level.h
#include "game/level.h"

#include "core/log.h"
#include "core/strings.h"
#include "core/vfs.h"
#include "game/city_builder.h"

#include <set>

namespace reborn {

namespace {
const char* const kDefaultDaylight = "data/text/tileengine/daylight.ini";
}

std::vector<std::string> ListLevels() {
    std::vector<std::string> levels;
    std::set<std::string> seen;
    for (const char* list : {"data/maps/singleplayer.ini", "data/maps/multiplayer.ini"}) {
        IniFile ini;
        if (!ini.Load(list)) continue;
        for (const IniFile::Section& s : ini.Sections()) {
            const std::string path = Vfs::Normalize(s.Get("mapfile"));
            if (!path.empty() && GetVfs().Exists(path) && seen.insert(path).second) levels.push_back(path);
        }
    }
    for (const std::string& file : GetVfs().List("custom/"))
        if (EndsWith(file, "/map.ini") && seen.insert(file).second) levels.push_back(file);
    return levels;
}

bool Level::Load(const std::string& levelIniPath) {
    mPath = Vfs::Normalize(levelIniPath);
    if (!mIni.Load(mPath)) {
        LogError("level ini not found: %s", mPath.c_str());
        return false;
    }
    mName = mIni.Get("lobby", "area") + " - " + mIni.Get("lobby", "name");

    const std::string tileMap = mIni.Get("maps", "tilemap");
    std::vector<uint8_t> bytes;
    if (!GetVfs().Read(tileMap, bytes)) {
        LogError("tile map not found: %s", tileMap.c_str());
        return false;
    }
    std::string error;
    if (!mMap.Parse(bytes.data(), bytes.size(), &error)) {
        LogError("tile map %s: %s", tileMap.c_str(), error.c_str());
        return false;
    }
    LogInfo("Level '%s': %s, %dx%d tiles", mName.c_str(), tileMap.c_str(), mMap.width, mMap.height);

    mCatalog.Load(mIni.Get("tileobjects", "groundarea"), mIni.Get("tileobjects", "streetaccessoriesarea"));
    mStartHour = mIni.GetFloat("environment", "starthour", 12.f);
    mDayMusic = mIni.Get("sound", "daymusic");
    mNightMusic = mIni.Get("sound", "nightmusic");
    if (!mDaylight.Load(mIni.Get("environment", "daylightvalues", kDefaultDaylight)))
        mDaylight.Load(kDefaultDaylight);

    mObjects = BuildCity(mMap, mCatalog);
    LogInfo("Level built: %zu objects", mObjects.size());
    return true;
}

std::vector<StaticObject> Level::RenderObjects() const {
    std::vector<StaticObject> result;
    result.reserve(mObjects.size());
    for (const LevelObject& o : mObjects) result.push_back(o.render);
    return result;
}

}  // namespace reborn
