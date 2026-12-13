#include <Geode/Geode.hpp>
#include <Geode/modify/LevelSelectLayer.hpp>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cctype>
#include <vector>

using namespace geode::prelude;

static std::string trimCopy(const std::string& input) {
    size_t start = 0;
    while (start < input.size() && std::isspace(static_cast<unsigned char>(input[start]))) {
        ++start;
    }
    size_t end = input.size();
    while (end > start && std::isspace(static_cast<unsigned char>(input[end - 1]))) {
        --end;
    }
    return input.substr(start, end - start);
}

static std::string unquoteCopy(const std::string& val) {
    if (val.size() >= 2 && val.front() == '"' && val.back() == '"') {
        return val.substr(1, val.size() - 2);
    }
    return val;
}

static std::string readEntireFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) {
        return "";
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return trimCopy(ss.str());
}

static int extractLeadingInt(const std::string& stem) {
    size_t pos = 0;
    while (pos < stem.size() && std::isdigit(static_cast<unsigned char>(stem[pos]))) {
        ++pos;
    }
    if (pos == 0) {
        return 999999;
    }
    try {
        return std::stoi(stem.substr(0, pos));
    } catch (...) {
        return 999999;
    }
}

static GJGameLevel* loadLevelFromIniAndString(const std::filesystem::path& iniPath) {
    std::ifstream in(iniPath);
    if (!in.is_open()) {
        return nullptr;
    }

    auto* level = GJGameLevel::create();
    level->m_levelType = GJLevelType::Main;

    std::string line;
    while (std::getline(in, line)) {
        // Strip comments starting with ';' or '#'
        auto commentPos = line.find_first_of(";#");
        if (commentPos != std::string::npos) {
            line = line.substr(0, commentPos);
        }
        line = trimCopy(line);
        if (line.empty() || line.front() == '[') {
            continue;
        }

        auto eqPos = line.find('=');
        if (eqPos == std::string::npos) {
            continue;
        }

        std::string key = trimCopy(line.substr(0, eqPos));
        std::string rawVal = trimCopy(line.substr(eqPos + 1));
        std::string val = unquoteCopy(rawVal);

        try {
            if (key == "m_levelID") {
                level->m_levelID = std::stoi(val);
            } else if (key == "m_levelName") {
                level->m_levelName = val;
            } else if (key == "m_difficulty") {
                level->m_difficulty = static_cast<GJDifficulty>(std::stoi(val));
            } else if (key == "m_stars") {
                level->m_stars = std::stoi(val);
            } else if (key == "m_audioTrack") {
                level->m_audioTrack = std::stoi(val);
            } else if (key == "m_songID") {
                level->m_songID = std::stoi(val);
            } else if (key == "m_songIDs") {
                level->m_songIDs = val;
            } else if (key == "m_sfxIDs") {
                level->m_sfxIDs = val;
            } else if (key == "m_twoPlayerMode") {
                level->m_twoPlayerMode = (val == "true" || val == "1");
            } else if (key == "m_capacityString") {
                level->m_capacityString = val;
            } else if (key == "m_demon") {
                level->m_demon = (val == "true" || val == "1") ? 1 : 0;
            } else if (key == "m_demonDifficulty") {
                level->m_demonDifficulty = std::stoi(val);
            } else if (key == "m_coins") {
                level->m_coins = std::stoi(val);
            }
        } catch (...) {
            log::warn("More Levels: Could not parse key '{}' with value '{}' in {}", key, val, iniPath);
        }
    }

    // Look for matching <stem>.string.txt (e.g., 1.object.ini -> 1.string.txt)
    std::string stem = iniPath.stem().string(); // e.g. "1.object" from "1.object.ini"
    auto dotPos = stem.find('.');
    std::string prefix = (dotPos != std::string::npos) ? stem.substr(0, dotPos) : stem;

    auto stringPath = iniPath.parent_path() / (prefix + ".string.txt");
    if (std::filesystem::exists(stringPath)) {
        level->m_levelString = readEntireFile(stringPath);
    }

    return level;
}

class $modify(MoreLevelsSelectLayer, LevelSelectLayer) {
    bool init(int page) {
        if (!LevelSelectLayer::init(page)) {
            return false;
        }

        auto levelsDir = Mod::get()->getResourcesDir() / "levels";
        if (!std::filesystem::exists(levelsDir) || !std::filesystem::is_directory(levelsDir)) {
            return true;
        }

        std::vector<std::filesystem::path> iniFiles;
        for (const auto& entry : std::filesystem::directory_iterator(levelsDir)) {
            if (entry.is_regular_file()) {
                auto fileName = entry.path().filename().string();
                if (fileName.size() >= 11 && fileName.ends_with(".object.ini")) {
                    iniFiles.push_back(entry.path());
                }
            }
        }

        if (iniFiles.empty()) {
            return true;
        }

        std::sort(iniFiles.begin(), iniFiles.end(), [](const auto& a, const auto& b) {
            int numA = extractLeadingInt(a.filename().string());
            int numB = extractLeadingInt(b.filename().string());
            if (numA != numB) {
                return numA < numB;
            }
            return a.filename().string() < b.filename().string();
        });

        auto* customLevels = CCArray::create();
        for (const auto& iniPath : iniFiles) {
            if (auto* lvl = loadLevelFromIniAndString(iniPath)) {
                customLevels->addObject(lvl);
            }
        }

        if (customLevels->count() == 0) {
            return true;
        }

        if (m_scrollLayer) {
            auto* pages = CCArray::create();
            for (unsigned int i = 0; i < customLevels->count(); ++i) {
                pages->addObject(LevelPage::create(nullptr));
            }

            auto parent = m_scrollLayer->getParent();
            int zOrder = m_scrollLayer->getZOrder();
            m_scrollLayer->removeFromParent();

            m_scrollLayer = BoomScrollLayer::create(
                pages,
                0,
                true,
                customLevels,
                static_cast<DynamicScrollDelegate*>(this)
            );

            if (parent) {
                parent->addChild(m_scrollLayer, zOrder);
            }

            int targetPage = std::clamp(page, 0, static_cast<int>(customLevels->count()) - 1);
            m_scrollLayer->instantMoveToPage(targetPage);
            this->updatePageWithObject(
                pages->objectAtIndex(targetPage),
                customLevels->objectAtIndex(targetPage)
            );
        }

        return true;
    }
};