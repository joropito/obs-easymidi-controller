// EasyMIDI: dock con tabla de mapeos editable, "Aprender", monitor y feedback automático (LEDs/anillos).
#include <obs-frontend-api.h>
#include <obs-module.h>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QMetaObject>
#include <QPointer>
#include <QPushButton>
#include <QSlider>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <cmath>
#include <cstdlib>
#include <map>
#include "device_profile.hpp"
#include "mapping.hpp"
#include "midi_io.hpp"

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("easymidi", "en-US")
using namespace easymidi;
#define TQ(k) QString::fromUtf8(obs_module_text(k))

static std::vector<DeviceProfile> g_profiles;
static const DeviceProfile *g_dev = nullptr;
static MidiIO *g_midi = nullptr;
static QWidget *g_dock = nullptr;
static QListWidget *g_log = nullptr;
static QLabel *g_status = nullptr;
static QTableWidget *g_table = nullptr;
static QPushButton *g_learnBtn = nullptr;
static std::vector<Mapping> g_maps;
static std::map<std::pair<int, int>, int> g_sent;  // (tipo,número) -> último valor enviado
static bool g_learn = false;
static std::string g_settingsPath, g_wantPort, g_connectedPort;
static QComboBox *g_combo = nullptr;
static std::string g_mapPath;

struct ActionDef { const char *id, *label; bool needsTarget; };
static const ActionDef ACTIONS[] = {
  {"scene", "Action.scene", true},
  {"mute", "Action.mute", true},
  {"volume", "Action.volume", true},
  {"tbar", "Action.tbar", true},
  {"stream", "Action.stream", false},
  {"record", "Action.record", false},
};
static const ActionDef *actionDef(const std::string &id) {
  for (auto &a : ACTIONS) if (id == a.id) return &a;
  return nullptr;
}

static void logLine(const QString &s) {
  g_log->insertItem(0, s);
  while (g_log->count() > 200) delete g_log->takeItem(g_log->count() - 1);
}
static std::vector<Mapping> qtLoadMappings(const std::string &path) {
  std::vector<Mapping> v;
  QFile f(QString::fromUtf8(path.c_str()));
  if (!f.open(QIODevice::ReadOnly)) {
    blog(LOG_WARNING, "[EasyMIDI] No se pudo abrir %s: %s", path.c_str(), f.errorString().toUtf8().constData());
    return v;
  }
  QJsonParseError err;
  QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
  if (err.error != QJsonParseError::NoError || !doc.isObject()) {
    blog(LOG_WARNING, "[EasyMIDI] Error JSON en %s: %s", path.c_str(), err.errorString().toUtf8().constData());
    return v;
  }
  for (auto val : doc.object().value("mappings").toArray()) {
    QJsonObject o = val.toObject();
    v.push_back({o.value("control").toString().toStdString(),
                 o.value("layer").toString().toStdString(),
                 o.value("action").toString().toStdString(),
                 o.value("target").toString().toStdString(),
                 o.value("dest").toString("program").toStdString()});
  }
  return v;
}
static void saveMaps() {
  if (g_mapPath.empty()) return;
  QDir().mkpath(QFileInfo(QString::fromUtf8(g_mapPath.c_str())).absolutePath());
  QJsonArray arr;
  for (auto &m : g_maps) {
    QJsonObject o;
    o["control"] = QString::fromStdString(m.control);
    o["layer"] = QString::fromStdString(m.layer);
    o["action"] = QString::fromStdString(m.action);
    o["target"] = QString::fromStdString(m.target);
    o["dest"] = QString::fromStdString(m.dest);
    arr.append(o);
  }
  QJsonObject root; root["mappings"] = arr;
  QFile f(QString::fromUtf8(g_mapPath.c_str()));
  if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    blog(LOG_WARNING, "[EasyMIDI] No se pudo guardar %s: %s", g_mapPath.c_str(), f.errorString().toUtf8().constData());
    return;
  }
  f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
}

// ---- OBS helpers
static std::vector<std::string> sceneNames() {
  std::vector<std::string> v;
  char **n = obs_frontend_get_scene_names();
  for (char **p = n; p && *p; ++p) v.push_back(*p);
  bfree(n);
  return v;
}
static std::vector<std::string> audioSources() {
  std::vector<std::string> v;
  obs_enum_sources([](void *u, obs_source_t *s) {
    if (obs_source_get_output_flags(s) & OBS_SOURCE_AUDIO)
      static_cast<std::vector<std::string> *>(u)->push_back(obs_source_get_name(s));
    return true;
  }, &v);
  return v;
}
static bool studio() { return obs_frontend_preview_program_mode_active(); }
static std::vector<std::string> transitionNames() {  // solo las que admiten T-bar (todas menos "Corte")
  std::vector<std::string> v;
  obs_frontend_source_list l = {};
  obs_frontend_get_transitions(&l);
  for (size_t i = 0; i < l.sources.num; ++i) {
    obs_source_t *s = l.sources.array[i];
    std::string id = obs_source_get_id(s);
    if (id != "cut_transition" && id != "obs_stinger_transition") v.push_back(obs_source_get_name(s));
  }
  obs_frontend_source_list_free(&l);
  return v;
}
static std::string previewSceneName() {
  if (!studio()) return "";
  obs_source_t *s = obs_frontend_get_current_preview_scene();
  std::string n = s ? obs_source_get_name(s) : "";
  obs_source_release(s);
  return n;
}
// ---- Estado de transiciones: serializa las acciones para que preview/programa/LEDs no se desincronicen
static bool g_tbarFlip = false;  // el slider físico va y vuelve: alternamos el sentido para que siempre avance 0→1023
static bool g_transitioning = false, g_tbarActive = false;
static std::string g_qPreview, g_qProgram, g_restoreTransition;
static QTimer *g_transTimer = nullptr, *g_fbFast = nullptr, *g_fbSlow = nullptr;
static void refreshFeedback();
static void requestRefresh() {  // coalesce ráfagas; el segundo disparo re-afirma los LED por si el equipo los cambió solo
  if (g_fbFast && !g_fbFast->isActive()) g_fbFast->start(25);
  if (g_fbSlow) g_fbSlow->start(250);
}
static void setPreview(obs_source_t *s) {
  if (!studio()) obs_frontend_set_preview_program_mode(true);
  obs_frontend_set_current_preview_scene(s);
}
static void doProgram(const std::string &name) {
  obs_source_t *s = obs_get_source_by_name(name.c_str());
  if (!s) return;
  obs_source_t *cur = obs_frontend_get_current_scene();
  bool same = cur && name == obs_source_get_name(cur);
  obs_source_release(cur);
  if (!same) {
    g_transitioning = true;  // se limpia con TRANSITION_STOPPED (o por el temporizador de seguridad)
    g_transTimer->start(obs_frontend_get_transition_duration() + 400);
    if (studio()) { obs_frontend_set_current_preview_scene(s); obs_frontend_preview_program_trigger_transition(); }
    else obs_frontend_set_current_scene(s);
  }
  obs_source_release(s);
}
static void restoreTransition() {
  if (g_restoreTransition.empty()) return;
  if (obs_source_t *t = obs_get_source_by_name(g_restoreTransition.c_str())) { obs_frontend_set_current_transition(t); obs_source_release(t); }
  g_restoreTransition.clear();
}
static void endTransition() {  // fin de transición: aplica lo último que se pidió mientras tanto
  if (g_tbarActive) return;
  g_transitioning = false; g_transTimer->stop();
  if (!g_qPreview.empty()) {
    std::string n = g_qPreview; g_qPreview.clear();
    if (obs_source_t *s = obs_get_source_by_name(n.c_str())) { setPreview(s); obs_source_release(s); }
  }
  if (!g_qProgram.empty()) { std::string n = g_qProgram; g_qProgram.clear(); doProgram(n); }
}
static obs_source_t *findCutTransition() {
  obs_source_t *cut = nullptr;
  obs_frontend_source_list l = {};
  obs_frontend_get_transitions(&l);
  for (size_t i = 0; i < l.sources.num && !cut; ++i)
    if (std::string(obs_source_get_id(l.sources.array[i])) == "cut_transition")
      cut = obs_source_get_ref(l.sources.array[i]);
  obs_frontend_source_list_free(&l);
  return cut;
}
static bool g_tbarDone = false, g_tbarLocked = false;
static void moveTbar(const Mapping &m, int rawMidi) {
  if (!studio()) obs_frontend_set_preview_program_mode(true);
  if (g_tbarLocked) {
    // Trayecto anulado: esperar hasta que el fader llegue a un extremo físico (0 o 127)
    if (rawMidi <= 2 || rawMidi >= 125) {
      g_tbarLocked = false;
      g_tbarFlip = (rawMidi >= 125);
      g_tbarDone = false;
    }
    return;
  }
  if (g_transitioning) {
    if (!g_tbarActive) g_tbarLocked = true;  // anular trayecto completo si se movió antes de terminar
    return;
  }
  int v = g_tbarFlip ? (127 - rawMidi) : rawMidi;
  if (g_tbarDone) {
    if (v <= 2) return;  // histéresis para absorber rebotes físicos al invertir g_tbarFlip
    g_tbarDone = false;
  }
  if (!g_tbarActive) {
    if (v == 0) return;
    g_tbarActive = true;
    if (!m.target.empty()) {
      obs_source_t *cur = obs_frontend_get_current_transition();
      bool same = cur && m.target == obs_source_get_name(cur);
      obs_source_release(cur);
      if (!same) if (obs_source_t *t = obs_get_source_by_name(m.target.c_str())) {
        obs_frontend_set_current_transition(t); obs_source_release(t);
      }
    }
  }
  if (v >= 127) {
    if (g_restoreTransition.empty()) {
      obs_source_t *cur = obs_frontend_get_current_transition();
      if (cur) { g_restoreTransition = obs_source_get_name(cur); obs_source_release(cur); }
    }
    obs_source_t *cut = findCutTransition();
    obs_frontend_release_tbar();
    if (cut) {
      obs_frontend_set_current_transition(cut);
      obs_source_release(cut);
    }
    obs_frontend_preview_program_trigger_transition();
    g_tbarDone = true;
    g_tbarFlip = !g_tbarFlip;
    g_tbarActive = false;
    g_transitioning = true;
    g_transTimer->start(400);
    logLine(QString("[MIDI] FIN raw=%1 v=%2 -> cut+swap").arg(rawMidi).arg(v));
  } else if (v == 0) {
    obs_frontend_set_tbar_position(0);
    obs_frontend_release_tbar();
    g_tbarActive = false;
    endTransition();
  } else {
    int pos = (v * 1023) / 127;
    obs_frontend_set_tbar_position(pos);
  }
}
static float volToUnit(float mul) { return std::cbrt(mul); }  // curva de fader tipo OBS (cúbica)

// ---- Ejecutar una acción
static void execute(const Mapping &m, const MidiEvent &e) {
  if (m.action == "volume") {
    if (m.target.empty() || e.msg != "cc") return;
    if (obs_source_t *s = obs_get_source_by_name(m.target.c_str())) {
      float u = e.value / 127.f; obs_source_set_volume(s, u * u * u); obs_source_release(s);
    }
    return;
  }
  if (m.action == "tbar") { if (e.msg == "cc") moveTbar(m, e.value); return; }
  if (!e.pressed()) return;
  if (m.action == "scene") {
    if (g_transitioning || g_tbarActive) {  // transición en curso: se recuerda solo lo último pedido
      (m.dest == "preview" ? g_qPreview : g_qProgram) = m.target;
      return;
    }
    if (m.dest == "preview") {
      if (obs_source_t *s = obs_get_source_by_name(m.target.c_str())) { setPreview(s); obs_source_release(s); }
    } else doProgram(m.target);
  } else if (m.action == "mute") {
    if (obs_source_t *s = obs_get_source_by_name(m.target.c_str())) { obs_source_set_muted(s, !obs_source_muted(s)); obs_source_release(s); }
  } else if (m.action == "stream") {
    obs_frontend_streaming_active() ? obs_frontend_streaming_stop() : obs_frontend_streaming_start();
  } else if (m.action == "record") {
    obs_frontend_recording_active() ? obs_frontend_recording_stop() : obs_frontend_recording_start();
  }
}

// ---- Feedback automático (se consulta el estado de OBS y solo se envía lo que cambió)
static void sendOnce(int type, int number, int value, bool note) {
  auto key = std::make_pair(type, number);
  if (type == 1) {  // anillos de encoder: solo si cambian (para no pelear con el giro en curso)
    auto it = g_sent.find(key);
    if (it != g_sent.end() && it->second == value) return;
    g_sent[key] = value;
  }  // LEDs: siempre se re-envían, así el controlador converge con OBS aunque se pierda un mensaje
  try {
    if (note) g_midi->sendNote(g_dev->default_channel, number, value);
    else g_midi->sendCC(g_dev->default_channel, number, value);
  } catch (const std::exception &ex) {
    blog(LOG_WARNING, "[EasyMIDI] Error enviando MIDI: %s", ex.what());
    g_midi->close(); g_connectedPort.clear();
    if (g_status) g_status->setText(TQ("Status.disconnected"));
  } catch (...) {
    blog(LOG_WARNING, "[EasyMIDI] Error desconocido enviando MIDI");
    g_midi->close(); g_connectedPort.clear();
    if (g_status) g_status->setText(TQ("Status.disconnected"));
  }
}
static void refreshFeedback() {
  if (!g_dev || !g_midi) return;
  obs_source_t *cur = obs_frontend_get_current_scene();
  std::string curName = cur ? obs_source_get_name(cur) : "";
  obs_source_release(cur);
  std::string prevName = previewSceneName();
  for (auto &m : g_maps) {
    const Control *c = g_dev->find(m.control, m.layer);
    if (!c) continue;
    if (c->led) {
      bool on = false;
      if (m.action == "scene") on = (m.target == (m.dest == "preview" ? prevName : curName));
      else if (m.action == "stream") on = obs_frontend_streaming_active();
      else if (m.action == "record") on = obs_frontend_recording_active();
      else if (m.action == "mute") {
        if (obs_source_t *s = obs_get_source_by_name(m.target.c_str())) { on = !obs_source_muted(s); obs_source_release(s); }
      }
      sendOnce(0, c->led->number, on ? 1 : 0, true);
    }
    if (c->ring && m.action == "volume")
      if (obs_source_t *s = obs_get_source_by_name(m.target.c_str())) {
        sendOnce(1, c->ring->number, (int)std::lround(volToUnit(obs_source_get_volume(s)) * 127), false);
        obs_source_release(s);
      }
  }
}
static void clearAllLeds() {  // al conectar: apaga todo y vuelve a calcular
  g_sent.clear();
  if (!g_dev) return;
  try {
    for (auto &c : g_dev->controls) if (c.led) g_midi->sendNote(g_dev->default_channel, c.led->number, 0);
  } catch (const std::exception &ex) {
    blog(LOG_WARNING, "[EasyMIDI] Error enviando MIDI: %s", ex.what());
    g_midi->close(); g_connectedPort.clear();
    if (g_status) g_status->setText(TQ("Status.disconnected"));
  } catch (...) {
    blog(LOG_WARNING, "[EasyMIDI] Error desconocido enviando MIDI");
    g_midi->close(); g_connectedPort.clear();
    if (g_status) g_status->setText(TQ("Status.disconnected"));
  }
}

// ---- Tabla de mapeos
static QString controlText(const Control &c) {  // "Button 1 (layer A)" en el idioma de OBS
  QString base = QString::fromStdString(c.label);
  const std::string &id = c.id;
  if (id.rfind("button_", 0) == 0) base = TQ("Label.button") + " " + QString::fromStdString(id.substr(7));
  else if (id == "fader") base = TQ("Label.fader");
  else if (id.rfind("enc", 0) == 0 && id.size() > 4) {
    bool push = id.find("_push") != std::string::npos;
    base = TQ("Label.encoder") + " " + QString(id[3]) + " (" + TQ(push ? "Label.push" : "Label.turn") + ")";
  }
  return QString("%1 (%2 %3)").arg(base, TQ("Label.layer"), QString::fromStdString(c.layer));
}
static QString controlLabel(const Mapping &m) {
  for (auto &pr : g_profiles)  // funciona aunque el controlador aún no esté conectado
    if (auto *c = pr.find(m.control, m.layer)) return controlText(*c);
  return QString("%1 (%2 %3)").arg(m.control.c_str(), TQ("Label.layer"), m.layer.c_str());
}
static void fillTargets(QComboBox *cb, const std::string &action, const std::string &current) {
  cb->clear();
  auto *def = actionDef(action);
  cb->setEnabled(def && def->needsTarget);
  if (!def || !def->needsTarget) return;
  auto list = action == "scene" ? sceneNames() : action == "tbar" ? transitionNames() : audioSources();
  for (auto &n : list) cb->addItem(QString::fromStdString(n));
  int i = cb->findText(QString::fromStdString(current));
  if (i < 0 && !current.empty()) { cb->addItem(QString::fromStdString(current)); i = cb->count() - 1; }
  cb->setCurrentIndex(i);
}
static void rebuildTable() {
  g_table->setRowCount(0);
  for (size_t r = 0; r < g_maps.size(); ++r) {
    g_table->insertRow((int)r);
    g_table->setItem((int)r, 0, new QTableWidgetItem(controlLabel(g_maps[r])));
    auto *act = new QComboBox();
    for (auto &a : ACTIONS) act->addItem(TQ(a.label), a.id);
    act->setCurrentIndex(act->findData(QString::fromStdString(g_maps[r].action)));
    auto *tgt = new QComboBox();
    fillTargets(tgt, g_maps[r].action, g_maps[r].target);
    g_table->setCellWidget((int)r, 1, act);
    auto *dst = new QComboBox();
    dst->addItem(TQ("Dest.program"), "program"); dst->addItem(TQ("Dest.preview"), "preview");
    dst->setCurrentIndex(dst->findData(QString::fromStdString(g_maps[r].dest)));
    dst->setEnabled(g_maps[r].action == "scene");
    g_table->setCellWidget((int)r, 2, tgt);
    g_table->setCellWidget((int)r, 3, dst);
    QObject::connect(dst, &QComboBox::activated, g_table, [r, dst](int) {
      g_maps[r].dest = dst->currentData().toString().toStdString(); saveMaps(); g_sent.clear(); refreshFeedback();
    });
    QObject::connect(act, &QComboBox::activated, g_table, [r, act, tgt, dst](int) {
      g_maps[r].action = act->currentData().toString().toStdString();
      g_maps[r].target.clear();
      dst->setEnabled(g_maps[r].action == "scene");
      fillTargets(tgt, g_maps[r].action, "");
      if (tgt->count()) g_maps[r].target = tgt->currentText().toStdString();
      saveMaps(); g_sent.clear(); refreshFeedback();
    });
    QObject::connect(tgt, &QComboBox::activated, g_table, [r, tgt](int) {
      g_maps[r].target = tgt->currentText().toStdString(); saveMaps(); g_sent.clear(); refreshFeedback();
    });
  }
}
static void addMapping(const Control &c) {
  Mapping m{c.id, c.layer, c.type == "button" ? "scene" : c.type == "fader" ? "tbar" : "volume", "", "program"};
  for (size_t i = 0; i < g_maps.size(); ++i) if (g_maps[i] == m) { g_table->selectRow((int)i); return; }
  auto list = m.action == "scene" ? sceneNames() : m.action == "tbar" ? transitionNames() : audioSources();
  if (!list.empty()) m.target = list[0];
  g_maps.push_back(m); saveMaps(); rebuildTable();
  g_table->selectRow((int)g_maps.size() - 1);
}

// ---- MIDI entrante (hilo RtMidi -> Qt)
static void onMidi(const MidiEvent &e) {
  QMetaObject::invokeMethod(g_dock, [e]() {
    if (!g_dev) return;
    const Control *c = g_dev->lookupInput(e.msg, e.number);
    if (!c) { logLine(QString("%1 %2 = %3 (%4)").arg(e.msg.c_str()).arg(e.number).arg(e.value).arg(TQ("Log.noprofile"))); return; }
    if (c->type == "button")
      logLine(QString("%1 %2").arg(controlText(*c), TQ(e.pressed() ? "Log.pressed" : "Log.released")));
    else
      logLine(QString("%1 = %2").arg(controlText(*c)).arg(e.value));
    if (g_learn) {
      if (c->type == "button" && !e.pressed()) return;
      g_learn = false; g_learnBtn->setText(TQ("UI.learn")); g_status->setText(TQ("Status.added"));
      addMapping(*c); return;
    }
    for (auto &m : g_maps) if (m.control == c->id && m.layer == c->layer) execute(m, e);
    requestRefresh();
  }, Qt::QueuedConnection);
}

static void connectDevice(const QString &port) {
  g_midi->close();
  g_dev = detect(g_profiles, port.toStdString());
  auto ins = g_midi->inputs(), outs = g_midi->outputs();
  int ii = -1, oi = -1;
  for (size_t i = 0; i < ins.size(); ++i) if (QString::fromStdString(ins[i]) == port) ii = (int)i;
  if (g_dev)
    for (size_t i = 0; i < outs.size(); ++i)
      for (auto &m : g_dev->match)
        if (QString::fromStdString(outs[i]).contains(QString::fromStdString(m), Qt::CaseInsensitive)) oi = (int)i;
  if (ii < 0 || !g_midi->openInput(ii, onMidi)) { g_status->setText(TQ("Status.openfail")); return; }
  if (oi >= 0) g_midi->openOutput(oi);
  g_status->setText(g_dev ? TQ("Status.connected").arg(g_dev->name.c_str()) : TQ("Status.generic"));
  g_connectedPort = port.toStdString();
  saveLastDevice(g_settingsPath, g_connectedPort);
  rebuildTable(); clearAllLeds(); refreshFeedback();
}

static void onFrontendEvent(enum obs_frontend_event ev, void *) {
  if (ev == OBS_FRONTEND_EVENT_SCENE_LIST_CHANGED || ev == OBS_FRONTEND_EVENT_FINISHED_LOADING ||
      ev == OBS_FRONTEND_EVENT_TRANSITION_LIST_CHANGED)
    QMetaObject::invokeMethod(g_dock, []() { rebuildTable(); requestRefresh(); }, Qt::QueuedConnection);
  else if (ev == OBS_FRONTEND_EVENT_TRANSITION_STOPPED)
    QMetaObject::invokeMethod(g_dock, []() {
      obs_source_t *cur = obs_frontend_get_current_scene();
      std::string prog = cur ? obs_source_get_name(cur) : "";
      obs_source_release(cur);
      logLine(QString("[OBS] TRANSITION_STOPPED tbar=%1 prog=%2 prev=%3")
              .arg(obs_frontend_get_tbar_position())
              .arg(QString::fromStdString(prog), QString::fromStdString(previewSceneName())));
      if (!g_tbarActive) { restoreTransition(); endTransition(); requestRefresh(); }
    }, Qt::QueuedConnection);
  else if (ev == OBS_FRONTEND_EVENT_SCENE_CHANGED)
    QMetaObject::invokeMethod(g_dock, []() {
      obs_source_t *cur = obs_frontend_get_current_scene();
      std::string prog = cur ? obs_source_get_name(cur) : "";
      obs_source_release(cur);
      logLine(QString("[OBS] SCENE_CHANGED prog=%1 prev=%2")
              .arg(QString::fromStdString(prog), QString::fromStdString(previewSceneName())));
      requestRefresh();
    }, Qt::QueuedConnection);
  else if (ev == OBS_FRONTEND_EVENT_PREVIEW_SCENE_CHANGED ||
           ev == OBS_FRONTEND_EVENT_STUDIO_MODE_ENABLED || ev == OBS_FRONTEND_EVENT_STUDIO_MODE_DISABLED)
    QMetaObject::invokeMethod(g_dock, []() { requestRefresh(); }, Qt::QueuedConnection);  // cambios hechos desde OBS
}

bool obs_module_load(void) {
  std::string dir;
  if (const char *e = getenv("EASYMIDI_DEVICES")) dir = e;
  else if (char *p = obs_module_file("devices")) { dir = p; bfree(p); }
  if (!dir.empty()) try { g_profiles = loadProfiles(dir); } catch (...) {}
  blog(LOG_INFO, "[EasyMIDI] %zu perfiles de dispositivo cargados desde %s", g_profiles.size(), dir.c_str());
  if (char *p = obs_module_config_path("mappings.json")) {
    g_mapPath = p; bfree(p);
    QDir().mkpath(QFileInfo(QString::fromStdString(g_mapPath)).absolutePath());
    g_maps = qtLoadMappings(g_mapPath);
    g_settingsPath = QFileInfo(QString::fromStdString(g_mapPath)).absolutePath().toStdString() + "/settings.json";
    g_wantPort = loadLastDevice(g_settingsPath);
    blog(LOG_INFO, "[EasyMIDI] %zu mapeos cargados de %s; último dispositivo: '%s'", g_maps.size(), g_mapPath.c_str(), g_wantPort.c_str());
  }

  g_midi = new MidiIO();
  g_dock = new QWidget();
  auto *lay = new QVBoxLayout(g_dock);
  auto *combo = new QComboBox();
  g_combo = combo;
  auto *refresh = new QPushButton(TQ("UI.refresh"));
  g_status = new QLabel(TQ("Status.choose"));
  g_learnBtn = new QPushButton(TQ("UI.learn"));
  auto *del = new QPushButton(TQ("UI.delete"));
  g_table = new QTableWidget(0, 4);
  g_table->setHorizontalHeaderLabels({TQ("UI.col.when"), TQ("UI.col.do"), TQ("UI.col.on"), TQ("UI.col.dest")});
  g_table->horizontalHeader()->setStretchLastSection(true);
  g_table->setSelectionBehavior(QAbstractItemView::SelectRows);
  g_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
  g_log = new QListWidget();
  auto *row = new QHBoxLayout(); row->addWidget(g_learnBtn); row->addWidget(del);
  lay->addWidget(new QLabel(TQ("UI.midi")));
  lay->addWidget(combo); lay->addWidget(refresh); lay->addWidget(g_status);
  lay->addLayout(row); lay->addWidget(g_table, 2);
  lay->addWidget(new QLabel(TQ("UI.monitor"))); lay->addWidget(g_log, 1);

  auto fill = [combo]() {
    combo->clear(); combo->addItem(TQ("UI.none"));
    for (auto &n : g_midi->inputs()) combo->addItem(QString::fromStdString(n));
    if (!g_wantPort.empty()) {
      int idx = combo->findText(QString::fromStdString(g_wantPort));
      if (idx > 0) { combo->setCurrentIndex(idx); if (g_connectedPort != g_wantPort) connectDevice(combo->itemText(idx)); }
    }
  };
  fill(); rebuildTable();
  QObject::connect(refresh, &QPushButton::clicked, g_dock, fill);
  QObject::connect(combo, &QComboBox::activated, g_dock, [combo](int i) {
    if (i <= 0) {
      g_midi->close(); g_dev = nullptr; g_connectedPort.clear(); g_wantPort.clear(); saveLastDevice(g_settingsPath, "");
      g_status->setText(TQ("Status.disconnected")); return;
    }
    g_wantPort = combo->itemText(i).toStdString();
    connectDevice(combo->itemText(i));
  });
  QObject::connect(g_learnBtn, &QPushButton::clicked, g_dock, []() {
    if (!g_dev) { g_status->setText(TQ("Status.pickfirst")); return; }
    g_learn = !g_learn;
    g_learnBtn->setText(g_learn ? TQ("UI.learning") : TQ("UI.learn"));
    g_status->setText(g_learn ? TQ("Status.waiting") : TQ("Status.cancelled"));
  });
  QObject::connect(del, &QPushButton::clicked, g_dock, []() {
    int r = g_table->currentRow();
    if (r < 0 || r >= (int)g_maps.size()) return;
    g_maps.erase(g_maps.begin() + r); saveMaps(); rebuildTable();
  });
  g_transTimer = new QTimer(g_dock); g_transTimer->setSingleShot(true);  // seguridad si no llega TRANSITION_STOPPED
  QObject::connect(g_transTimer, &QTimer::timeout, g_dock, []() { restoreTransition(); endTransition(); requestRefresh(); });
  g_fbFast = new QTimer(g_dock); g_fbFast->setSingleShot(true);
  g_fbSlow = new QTimer(g_dock); g_fbSlow->setSingleShot(true);
  QObject::connect(g_fbFast, &QTimer::timeout, g_dock, []() { refreshFeedback(); });
  QObject::connect(g_fbSlow, &QTimer::timeout, g_dock, []() { refreshFeedback(); });
  auto *timer = new QTimer(g_dock);  // estado de mute/stream/rec/volumen cambia desde OBS sin avisar
  QObject::connect(timer, &QTimer::timeout, g_dock, []() {
    refreshFeedback();
    static int tick = 0;  // reconecta solo al último dispositivo (arranque / enchufado en caliente), cada ~3 s
    if (g_connectedPort.empty() && !g_wantPort.empty() && ++tick % 10 == 0) {
      for (auto &n : g_midi->inputs())
        if (n == g_wantPort) { g_combo->setCurrentText(QString::fromStdString(n)); connectDevice(QString::fromStdString(n)); break; }
    }
  });
  timer->start(300);

  obs_frontend_add_dock_by_id("easymidi", obs_module_text("UI.dock"), g_dock);
  obs_frontend_add_event_callback(onFrontendEvent, nullptr);
  return true;
}
void obs_module_unload(void) {
  obs_frontend_remove_event_callback(onFrontendEvent, nullptr);
  delete g_midi; g_midi = nullptr;
}
