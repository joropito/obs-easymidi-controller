// EasyMIDI: dock con selección de dispositivo, monitor legible y mapeo base:
//   Botón N (capa A) -> cambia a la escena N; el LED del botón de la escena activa se enciende.
#include <obs-frontend-api.h>
#include <obs-module.h>
#include <QComboBox>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>
#include <QMetaObject>
#include <cstdlib>
#include "device_profile.hpp"
#include "midi_io.hpp"

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("easymidi", "en-US")

using namespace easymidi;

static std::vector<DeviceProfile> g_profiles;
static const DeviceProfile *g_dev = nullptr;
static MidiIO *g_midi = nullptr;
static QWidget *g_dock = nullptr;
static QListWidget *g_log = nullptr;
static QLabel *g_status = nullptr;

static void logLine(const QString &s) {
  if (!g_log) return;
  g_log->insertItem(0, s);
  while (g_log->count() > 200) delete g_log->takeItem(g_log->count() - 1);
}

static std::vector<std::string> sceneNames() {
  std::vector<std::string> v;
  char **names = obs_frontend_get_scene_names();
  for (char **p = names; p && *p; ++p) v.push_back(*p);
  bfree(names);
  return v;
}

static void refreshLeds() {
  if (!g_dev || !g_midi) return;
  auto scenes = sceneNames();
  obs_source_t *cur = obs_frontend_get_current_scene();
  std::string curName = cur ? obs_source_get_name(cur) : "";
  obs_source_release(cur);
  for (int i = 1; i <= 16; ++i) {
    auto *c = g_dev->find("button_" + std::to_string(i), "A");
    if (!c || !c->led) continue;
    bool active = (size_t)(i - 1) < scenes.size() && scenes[i - 1] == curName;
    bool exists = (size_t)(i - 1) < scenes.size();
    g_midi->sendNote(g_dev->default_channel, c->led->number, active ? 1 : (exists ? 0 : 0));
  }
}

static void onMidi(const MidiEvent &e) {  // hilo de RtMidi -> hilo de Qt
  QMetaObject::invokeMethod(g_dock, [e]() {
    if (!g_dev) return;
    const Control *c = g_dev->lookupInput(e.msg, e.number);
    if (!c) { logLine(QString("%1 %2 = %3 (sin perfil)").arg(e.msg.c_str()).arg(e.number).arg(e.value)); return; }
    if (c->type == "button")
      logLine(QString("%1 (capa %2) %3").arg(c->label.c_str(), c->layer.c_str(), e.pressed() ? "pulsado" : "soltado"));
    else
      logLine(QString("%1 (capa %2) = %3").arg(c->label.c_str(), c->layer.c_str()).arg(e.value));
    if (c->type == "button" && e.pressed() && c->layer == "A" && c->id.rfind("button_", 0) == 0) {
      size_t idx = std::stoul(c->id.substr(7)) - 1;
      auto scenes = sceneNames();
      if (idx < scenes.size()) {
        obs_source_t *s = obs_get_source_by_name(scenes[idx].c_str());
        if (s) { obs_frontend_set_current_scene(s); obs_source_release(s); }
      }
    }
  }, Qt::QueuedConnection);
}

static void connectDevice(const QString &port) {
  g_midi->close();
  g_dev = detect(g_profiles, port.toStdString());
  auto ins = g_midi->inputs(), outs = g_midi->outputs();
  int ii = -1, oi = -1;
  for (size_t i = 0; i < ins.size(); ++i) if (QString::fromStdString(ins[i]) == port) ii = (int)i;
  for (size_t i = 0; i < outs.size(); ++i)
    if (g_dev) { for (auto &m : g_dev->match) if (QString::fromStdString(outs[i]).contains(QString::fromStdString(m), Qt::CaseInsensitive)) oi = (int)i; }
  if (ii < 0 || !g_midi->openInput(ii, onMidi)) { g_status->setText("No se pudo abrir la entrada MIDI"); return; }
  if (oi >= 0) g_midi->openOutput(oi);
  g_status->setText(g_dev ? QString("✔ Dispositivo homologado: %1").arg(g_dev->name.c_str())
                          : QString("Dispositivo no homologado (modo genérico)"));
  refreshLeds();
}

static void onFrontendEvent(enum obs_frontend_event ev, void *) {
  if (ev == OBS_FRONTEND_EVENT_SCENE_CHANGED || ev == OBS_FRONTEND_EVENT_SCENE_LIST_CHANGED ||
      ev == OBS_FRONTEND_EVENT_FINISHED_LOADING)
    if (g_dock) QMetaObject::invokeMethod(g_dock, []() { refreshLeds(); }, Qt::QueuedConnection);
}

bool obs_module_load(void) {
  std::string dir;
  if (const char *e = getenv("EASYMIDI_DEVICES")) dir = e;
  else if (char *p = obs_module_file("devices")) { dir = p; bfree(p); }
  if (!dir.empty()) try { g_profiles = loadProfiles(dir); } catch (...) {}
  blog(LOG_INFO, "[EasyMIDI] %zu perfiles de dispositivo cargados desde %s", g_profiles.size(), dir.c_str());

  g_midi = new MidiIO();
  g_dock = new QWidget();
  auto *lay = new QVBoxLayout(g_dock);
  auto *combo = new QComboBox();
  auto *refresh = new QPushButton("Actualizar dispositivos");
  g_status = new QLabel("Elige tu controlador");
  g_log = new QListWidget();
  lay->addWidget(new QLabel("Controlador MIDI"));
  lay->addWidget(combo); lay->addWidget(refresh); lay->addWidget(g_status);
  lay->addWidget(new QLabel("Monitor (Botón N → escena N)"));
  lay->addWidget(g_log, 1);

  auto fill = [combo]() {
    combo->clear(); combo->addItem("— ninguno —");
    for (auto &n : g_midi->inputs()) combo->addItem(QString::fromStdString(n));
  };
  fill();
  QObject::connect(refresh, &QPushButton::clicked, g_dock, fill);
  QObject::connect(combo, &QComboBox::activated, g_dock, [combo](int i) {
    if (i <= 0) { g_midi->close(); g_dev = nullptr; g_status->setText("Desconectado"); return; }
    connectDevice(combo->itemText(i));
  });
  obs_frontend_add_dock_by_id("easymidi", "EasyMIDI", g_dock);
  obs_frontend_add_event_callback(onFrontendEvent, nullptr);
  return true;
}
void obs_module_unload(void) {
  obs_frontend_remove_event_callback(onFrontendEvent, nullptr);
  delete g_midi; g_midi = nullptr;
}
