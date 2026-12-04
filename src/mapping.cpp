#include "mapping.hpp"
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
  } catch (...) { v.clear(); }
  return v;
}
bool saveMappings(const std::string &path, const std::vector<Mapping> &v) {
  json j; j["mappings"] = json::array();
  for (auto &m : v) j["mappings"].push_back({{"control", m.control}, {"layer", m.layer}, {"action", m.action}, {"target", m.target}, {"dest", m.dest}});
  std::ofstream f(path); if (!f) return false;
  f << j.dump(1); return true;
}
}
