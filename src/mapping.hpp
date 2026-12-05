#pragma once
#include <string>
#include <vector>

namespace easymidi {

/** Maps a hardware control + layer to an OBS action, target, and destination. */
struct Mapping {
  std::string control, layer;     ///< Profile control id and layer (e.g. "button_1", "A")
  std::string action;             ///< scene | mute | stream | record | volume | tbar
  std::string target;             ///< Scene, source, or transition name (empty if unused)
  std::string dest = "program";   ///< For "scene": "program" | "preview"
  bool operator==(const Mapping &o) const { return control == o.control && layer == o.layer; }
};

/** Loads mappings from a JSON file. */
std::vector<Mapping> loadMappings(const std::string &path);

/** Saves mappings to a JSON file. */
bool saveMappings(const std::string &path, const std::vector<Mapping> &);

/** Loads the last selected MIDI port from settings.json. */
std::string loadLastDevice(const std::string &settingsPath);

/** Saves the last selected MIDI port to settings.json. */
void saveLastDevice(const std::string &settingsPath, const std::string &port);

}  // namespace easymidi
