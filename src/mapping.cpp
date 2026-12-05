#include "mapping.hpp"
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
using nlohmann::json;
namespace fs = std::filesystem;

namespace easymidi {
static fs::path u8(const std::string &s) { return fs::u8path(s); }

std::vector<Mapping> loadMappings(const std::string &path) {
  std::vector<Mapping> v;
  try {
    std::ifstream f(u8(path), std::ios::binary);
    if (!f) return v;
    for (auto &m : json::parse(f).at("mappings"))
      v.push_back({m.at("control"), m.value("layer", ""), m.at("action"), m.value("target", ""), m.value("dest", "program")});
  } catch (...) {
    v.clear();
    std::error_code ec;
    fs::copy_file(u8(path), u8(path + ".corrupt"), fs::copy_options::overwrite_existing, ec);
  }
  return v;
}

bool saveMappings(const std::string &path, const std::vector<Mapping> &v) {
  if (path.empty()) return false;
  std::error_code ec;
  fs::create_directories(u8(path).parent_path(), ec);
  json j;
  j["mappings"] = json::array();
  for (auto &m : v)
    j["mappings"].push_back({{"control", m.control}, {"layer", m.layer}, {"action", m.action}, {"target", m.target}, {"dest", m.dest}});
  std::ofstream f(u8(path), std::ios::binary | std::ios::trunc);
  if (!f) return false;
  f << j.dump(1);
  f.flush();
  return f.good();
}

std::string loadLastDevice(const std::string &p) {
  try { std::ifstream f(u8(p), std::ios::binary); if (!f) return ""; return json::parse(f).value("last_device", ""); } catch (...) { return ""; }
}

void saveLastDevice(const std::string &p, const std::string &port) {
  if (p.empty()) return;
  std::error_code ec;
  fs::create_directories(u8(p).parent_path(), ec);
  std::ofstream f(u8(p), std::ios::binary | std::ios::trunc);
  if (f) { f << json{{"last_device", port}}.dump(1); f.flush(); }
}
}
