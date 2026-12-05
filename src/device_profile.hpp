#pragma once
#include <optional>
#include <string>
#include <vector>

namespace easymidi {
struct MidiAddr { std::string msg; int number = 0; };           // "note" | "cc"
struct Control {
  std::string id, label, type, layer;
  MidiAddr input;
  std::optional<MidiAddr> led, ring;
};
struct DeviceProfile {
  std::string id, name, setup_hint;
  std::vector<std::string> match, layers;
  int default_channel = 1;
  std::vector<Control> controls;
  const Control *find(const std::string &id, const std::string &layer) const;
  // Mensaje entrante -> control (para "Botón 1 pulsado")
  const Control *lookupInput(const std::string &msg, int number) const;
};
std::optional<DeviceProfile> loadProfile(const std::string &path);
std::vector<DeviceProfile> loadProfiles(const std::string &dir);
// Devuelve el perfil cuyo `match` aparece en el nombre del puerto MIDI
const DeviceProfile *detect(const std::vector<DeviceProfile> &, const std::string &portName);
}
