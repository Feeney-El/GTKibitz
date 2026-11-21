#include "app_config.h"

#include <nlohmann/json.hpp>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

#ifndef GTK_BOARD_CONFIG_PATH
#define GTK_BOARD_CONFIG_PATH "config.json"
#endif

namespace {
constexpr int kConfigVersion = 1;
namespace fs = std::filesystem;
using json = nlohmann::json;
}

AppConfig& AppConfig::instance() {
    static AppConfig config;
    return config;
}

AppConfig::AppConfig() : m_path(GTK_BOARD_CONFIG_PATH) {}

void AppConfig::seed_defaults() {
    m_engines.clear();
#if defined(_WIN32)
    m_engines.push_back({"Raphael-4.2.0", "C:/Users/wangt/Documents/engine/Raphael-4.2.0-Windows-avx2.exe", {}, "go depth {depth}"});
#elif defined(__APPLE__)
    m_engines.push_back({"Patricia-5", "/Users/tao/Documents/Patricia-5/engine/patricia", {}, "go depth {depth}"});
    // Maia 1100 is Lc0 with the Maia weights; its strength is in the weights, and a single node
    // returns the raw policy move.
    m_engines.push_back({"Maia 1100 (Lc0)", "/Users/tao/Documents/lc0/build/release/lc0",
                         {{"WeightsFile", "/Users/tao/Documents/lc0/build/release/maia-1100.pb.gz"}},
                         "go nodes 1"});
#else
    m_engines.push_back({"patricia_v3", "/home/wt/Documents/patricia-v3/patricia_v3", {}, "go depth {depth}"});
#endif
}

bool AppConfig::load() {
    m_engines.clear();
    m_error.clear();
    m_writable = true;

    if (!fs::exists(m_path)) {
        seed_defaults();
        return save();
    }

    std::ifstream in(m_path);
    std::stringstream buffer;
    buffer << in.rdbuf();

    try {
        const json root = json::parse(buffer.str());
        if (!root.is_object() || !root.contains("engines") || !root["engines"].is_array()) {
            throw std::runtime_error("expected an \"engines\" array");
        }
        for (const auto& item : root["engines"]) {
            EngineEntry entry;
            entry.name = item.at("name").get<std::string>();
            entry.path = item.at("path").get<std::string>();
            if (item.contains("options")) {
                for (const auto& [key, value] : item["options"].items()) {
                    entry.options[key] = value.get<std::string>();
                }
            }
            if (item.contains("go")) entry.go = item["go"].get<std::string>();
            m_engines.push_back(entry);
        }
    } catch (const std::exception& e) {
        m_error = std::string("config.json could not be read (") + e.what() + "). It will not be overwritten.";
        m_engines.clear();
        m_writable = false;
        return false;
    }
    return true;
}

bool AppConfig::save() {
    if (!m_writable) return false;

    json engines = json::array();
    for (const auto& entry : m_engines) {
        json item = {{"name", entry.name}, {"path", entry.path}, {"go", entry.go}};
        item["options"] = json::object();
        for (const auto& [key, value] : entry.options) item["options"][key] = value;
        engines.push_back(item);
    }
    const json root = {{"version", kConfigVersion}, {"engines", engines}};

    // Written to a temporary file and renamed, so a crash cannot leave a half-written config.
    const std::string temp = m_path + ".tmp";
    {
        std::ofstream out(temp);
        if (!out) {
            m_error = "Could not write " + m_path;
            return false;
        }
        out << root.dump(2) << '\n';
    }
    std::error_code ec;
    fs::rename(temp, m_path, ec);
    if (ec) {
        m_error = "Could not save " + m_path + ": " + ec.message();
        return false;
    }
    return true;
}

bool AppConfig::add_engine(const EngineEntry& entry) {
    for (const auto& existing : m_engines) {
        if (existing.name == entry.name) return false;
    }
    m_engines.push_back(entry);
    m_engines_changed();
    return true;
}

bool AppConfig::remove_engine(const std::string& name) {
    for (auto it = m_engines.begin(); it != m_engines.end(); ++it) {
        if (it->name == name) {
            m_engines.erase(it);
            m_engines_changed();
            return true;
        }
    }
    return false;
}
