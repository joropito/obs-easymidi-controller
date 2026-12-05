#include "device_profile.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
using nlohmann::json;
namespace easymidi {
static MidiAddr addr(const json &j) { return {j.value("msg", ""), j.value("number", 0)}; }
std::optional<DeviceProfile> loadProfile(const std::string &path) {
  try {
    std::ifstream f(path); json j = json::parse(f);
    DeviceProfile p;
    p.id = j.at("id"); p.name = j.at("name");
    p.setup_hint = j.value("setup_hint", "");
    p.match = j.at("match").get<std::vector<std::string>>();
    p.layers = j.value("layers", std::vector<std::string>{});
    p.default_channel = j.value("default_channel", 1);
    for (auto &c : j.at("controls")) {
      Control k;
      k.id = c.at("id"); k.label = c.value("label", k.id);
      k.type = c.at("type"); k.layer = c.value("layer", "");
      k.input = addr(c.at("input"));
      if (c.contains("led")) k.led = addr(c["led"]);
      if (c.contains("ring")) k.ring = addr(c["ring"]);
      p.controls.push_back(std::move(k));
    }
    return p;
  } catch (...) { return std::nullopt; }
}
std::vector<DeviceProfile> loadProfiles(const std::string &dir) {
  std::vector<DeviceProfile> out;
  for (auto &e : std::filesystem::directory_iterator(dir))
    if (e.path().extension() == ".json")
      if (auto p = loadProfile(e.path().string())) out.push_back(*p);
  return out;
}
const Control *DeviceProfile::find(const std::string &i, const std::string &l) const {
  for (auto &c : controls) if (c.id == i && c.layer == l) return &c;
  return nullptr;
}
const Control *DeviceProfile::lookupInput(const std::string &m, int n) const {
  for (auto &c : controls) if (c.input.msg == m && c.input.number == n) return &c;
  return nullptr;
}
const DeviceProfile *detect(const std::vector<DeviceProfile> &ps, const std::string &port) {
  auto low = [](std::string s){ std::transform(s.begin(), s.end(), s.begin(), ::tolower); return s; };
  for (auto &p : ps) for (auto &m : p.match)
    if (low(port).find(low(m)) != std::string::npos) return &p;
  return nullptr;
}
}
