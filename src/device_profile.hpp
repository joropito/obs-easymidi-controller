#pragma once
#include <optional>
#include <string>
#include <vector>

namespace easymidi {

/** MIDI address for a control ("note" or "cc" and its 0-127 number). */
struct MidiAddr {
  std::string msg;
  int number = 0;
};

/** Single hardware control definition loaded from a device profile. */
struct Control {
  std::string id, label, type, layer;
  MidiAddr input;
  std::optional<MidiAddr> led, ring;
};

/** Supported MIDI controller profile. */
struct DeviceProfile {
  std::string id, name, setup_hint;
  std::vector<std::string> match, layers;
  int default_channel = 1;
  std::vector<Control> controls;

  /** Finds a control by its profile id and layer. */
  const Control *find(const std::string &id, const std::string &layer) const;

  /** Maps an incoming MIDI message ("note"|"cc", number) to a control. */
  const Control *lookupInput(const std::string &msg, int number) const;
};

/** Loads a single device profile from a JSON file. */
std::optional<DeviceProfile> loadProfile(const std::string &path);

/** Loads all *.json device profiles from a directory. */
std::vector<DeviceProfile> loadProfiles(const std::string &dir);

/** Returns the first profile whose `match` substring appears in `portName`. */
const DeviceProfile *detect(const std::vector<DeviceProfile> &profiles, const std::string &portName);

}  // namespace easymidi
