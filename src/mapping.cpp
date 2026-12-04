#include "mapping.hpp"
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
using nlohmann::json;
namespace easymidi {
std::vector<Mapping> loadMappings(const std::string &path) {
  std::vector<Mapping> v;
  try {
    std::ifstream f(path); if (!f) return v;
    for (auto &m : json::parse(f).at("mappings"))
      v.push_back({m.at("control"), m.value("layer", ""), m.at("action"), m.value("target", ""), m.value("dest", "program")});
  } catch (...) {  // nunca perder la configuración: se conserva una copia del archivo ilegible
    v.clear();
    std::error_code ec; std::filesystem::copy_file(path, path + ".corrupt", std::filesystem::copy_options::overwrite_existing, ec);
  }
  return v;
}
bool saveMappings(const std::string &path, const std::vector<Mapping> &v) {
  json j; j["mappings"] = json::array();
  for (auto &m : v) j["mappings"].push_back({{"control", m.control}, {"layer", m.layer}, {"action", m.action}, {"target", m.target}, {"dest", m.dest}});
  std::ofstream f(path); if (!f) return false;
  f << j.dump(1); return true;
}
std::string loadLastDevice(const std::string &p) {
  try { std::ifstream f(p); if (!f) return ""; return json::parse(f).value("last_device", ""); } catch (...) { return ""; }
}
void saveLastDevice(const std::string &p, const std::string &port) {
  std::ofstream f(p); if (f) f << json{{"last_device", port}}.dump(1);
}
}
