#pragma once
#include <string>
#include <vector>
namespace easymidi {
// "Cuando uso <control> (capa) → hago <acción> sobre <destino>". El feedback (LED/anillo) es automático.
struct Mapping {
  std::string control, layer;  // id del perfil + capa, p.ej. "button_1", "A"
  std::string action;          // scene | mute | stream | record | volume | tbar
  std::string target;          // nombre de escena/fuente/transición (vacío si no aplica)
  std::string dest = "program";  // solo para "scene": program | preview
  bool operator==(const Mapping &o) const { return control == o.control && layer == o.layer; }
};
std::vector<Mapping> loadMappings(const std::string &path);
bool saveMappings(const std::string &path, const std::vector<Mapping> &);
std::string loadLastDevice(const std::string &settingsPath);
void saveLastDevice(const std::string &settingsPath, const std::string &port);
}
