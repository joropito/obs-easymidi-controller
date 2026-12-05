// EasyMIDI: dock con tabla de mapeos editable, "Aprender", monitor y feedback automático (LEDs/anillos).
#include <obs-frontend-api.h>
#include <obs-module.h>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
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
#include <exception>
#include <map>
#include <string>
#include <utility>
#include <vector>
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
static QCheckBox *g_chkAll = nullptr;
static QComboBox *g_combo = nullptr, *g_profCombo = nullptr;
static std::vector<Mapping> g_maps;
static std::map<std::pair<int, int>, int> g_sent;  // (tipo,número) -> último valor enviado
static bool g_learn = false;
static std::string g_mapPath, g_profDir, g_curProfile = "Default", g_settingsPath, g_wantPort, g_connectedPort;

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

static void loadSettings() {
  QFile f(QString::fromUtf8(g_settingsPath.c_str()));
  if (!f.open(QIODevice::ReadOnly)) return;
  QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
  if (!doc.isObject()) return;
  g_wantPort = doc.object().value("last_device").toString().toStdString();
  QString lp = doc.object().value("last_profile").toString("Default");
  if (!lp.isEmpty()) g_curProfile = lp.toStdString();
}
static void saveSettings() {
  if (g_settingsPath.empty()) return;
  QDir().mkpath(QFileInfo(QString::fromUtf8(g_settingsPath.c_str())).absolutePath());
  QJsonObject o;
  o["last_device"] = QString::fromStdString(g_wantPort);
  o["last_profile"] = QString::fromStdString(g_curProfile);
  QFile f(QString::fromUtf8(g_settingsPath.c_str()));
  if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
}
static std::string profilePath(const std::string &name) {
  return g_profDir + "/" + name + ".json";
}
static void rebuildTable();
static void refreshFeedback();
static void switchProfile(const std::string &name) {
  g_curProfile = name.empty() ? "Default" : name;
  g_mapPath = profilePath(g_curProfile);
  g_maps = qtLoadMappings(g_mapPath);
  g_sent.clear();
  saveSettings();
  rebuildTable();
  refreshFeedback();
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
  QJsonObject root;
  root["mappings"] = arr;
  QFile f(QString::fromUtf8(g_mapPath.c_str()));
  if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    blog(LOG_WARNING, "[EasyMIDI] No se pudo guardar %s: %s", g_mapPath.c_str(), f.errorString().toUtf8().constData());
    return;
  }
  f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
}

// ---- OBS helpers
static bool studio() { return obs_frontend_preview_program_mode_active(); }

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

static std::string programSceneName() {
  obs_source_t *s = obs_frontend_get_current_scene();
  std::string n = s ? obs_source_get_name(s) : "";
  obs_source_release(s);
  return n;
}

static std::string previewSceneName() {
  if (!studio()) return "";
  obs_source_t *s = obs_frontend_get_current_preview_scene();
  std::string n = s ? obs_source_get_name(s) : "";
  obs_source_release(s);
  return n;
}

static std::string currentTransitionName() {
  obs_source_t *t = obs_frontend_get_current_transition();
  std::string n = t ? obs_source_get_name(t) : "";
  obs_source_release(t);
  return n;
}

static bool isTbarCompatible(obs_source_t *s) {
  std::string id = obs_source_get_id(s);
  return id != "cut_transition" && id != "obs_stinger_transition";
}

static std::vector<std::string> transitionNames() {
  std::vector<std::string> v;
  obs_frontend_source_list l = {};
  obs_frontend_get_transitions(&l);
  for (size_t i = 0; i < l.sources.num; ++i)
    if (isTbarCompatible(l.sources.array[i])) v.push_back(obs_source_get_name(l.sources.array[i]));
  obs_frontend_source_list_free(&l);
  return v;
}

static obs_source_t *findTransitionById(const std::string &id) {
  obs_source_t *found = nullptr;
  obs_frontend_source_list l = {};
  obs_frontend_get_transitions(&l);
  for (size_t i = 0; i < l.sources.num && !found; ++i)
    if (std::string(obs_source_get_id(l.sources.array[i])) == id)
      found = obs_source_get_ref(l.sources.array[i]);
  obs_frontend_source_list_free(&l);
  return found;
}

static obs_source_t *findTransitionByName(const std::string &name) {
  if (name.empty()) return nullptr;
  obs_source_t *found = nullptr;
  obs_frontend_source_list l = {};
  obs_frontend_get_transitions(&l);
  for (size_t i = 0; i < l.sources.num && !found; ++i)
    if (name == obs_source_get_name(l.sources.array[i]))
      found = obs_source_get_ref(l.sources.array[i]);
  obs_frontend_source_list_free(&l);
  return found;
}

static obs_source_t *findTbarTransition(const std::string &configuredName) {
  if (obs_source_t *t = findTransitionByName(configuredName)) {
    if (isTbarCompatible(t)) return t;
    obs_source_release(t);
  }
  if (obs_source_t *fade = findTransitionById("fade_transition")) return fade;
  obs_source_t *fallback = nullptr;
  obs_frontend_source_list l = {};
  obs_frontend_get_transitions(&l);
  for (size_t i = 0; i < l.sources.num && !fallback; ++i)
    if (isTbarCompatible(l.sources.array[i])) fallback = obs_source_get_ref(l.sources.array[i]);
  obs_frontend_source_list_free(&l);
  return fallback;
}

// ---- Estado de transiciones y T-Bar
static bool g_tbarSynced = false;
static bool g_tbarFlip = false;       // el fader físico va y vuelve: alternamos sentido para avanzar siempre 0->1023
static bool g_tbarDone = false;       // histéresis en el extremo al terminar
static bool g_tbarActive = false;     // T-Bar actualmente tomado
static bool g_tbarFinishing = false;  // cierre/cancelación en curso (esperando restaurar transición original)
static bool g_transitioning = false;
static std::string g_qPreview, g_qProgram;
static std::string g_savedTransition;  // transición original de OBS antes de tocar el T-Bar
static std::string g_tbarOldProg, g_tbarNewProg;
static QTimer *g_transTimer = nullptr, *g_fbFast = nullptr, *g_fbSlow = nullptr;

static void refreshFeedback();
static void requestRefresh() {  // agrupa ráfagas; el segundo disparo re-afirma los LED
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
  if (programSceneName() != name) {
    g_transitioning = true;
    g_transTimer->start(obs_frontend_get_transition_duration() + 400);
    if (studio()) {
      obs_frontend_set_current_preview_scene(s);
      obs_frontend_preview_program_trigger_transition();
    } else {
      obs_frontend_set_current_scene(s);
    }
  }
  obs_source_release(s);
}

static void restoreTransition() {
  if (g_savedTransition.empty()) return;
  if (currentTransitionName() != g_savedTransition) {
    if (obs_source_t *t = findTransitionByName(g_savedTransition)) {
      obs_frontend_set_current_transition(t);
      obs_source_release(t);
    }
  }
  g_savedTransition.clear();
}

static void endTransition() {
  if (g_tbarActive || g_tbarFinishing) return;
  g_transitioning = false;
  g_transTimer->stop();
  if (!g_qPreview.empty()) {
    std::string n = g_qPreview;
    g_qPreview.clear();
    if (obs_source_t *s = obs_get_source_by_name(n.c_str())) { setPreview(s); obs_source_release(s); }
  }
  if (!g_qProgram.empty()) {
    std::string n = g_qProgram;
    g_qProgram.clear();
    doProgram(n);
  }
}

static void applyTbarSwap(const std::string &newProg, const std::string &oldProg) {
  if (newProg.empty()) return;
  if (programSceneName() != newProg) {
    if (obs_source_t *s = obs_get_source_by_name(newProg.c_str())) {
      obs_frontend_set_current_scene(s);
      obs_source_release(s);
    }
  }
  if (studio() && !oldProg.empty() && previewSceneName() != oldProg) {
    if (obs_source_t *s = obs_get_source_by_name(oldProg.c_str())) {
      obs_frontend_set_current_preview_scene(s);
      obs_source_release(s);
    }
  }
}

static QPointer<QSlider> g_tbarW;
static QSlider *tbarWidget() {
  if (g_tbarW) return g_tbarW;
  auto *w = static_cast<QWidget *>(obs_frontend_get_main_window());
  if (!w) return nullptr;
  for (auto *s : w->findChildren<QSlider *>())
    if (s->property("themeID").toString() == "tBarSlider") { g_tbarW = s; break; }
  return g_tbarW;
}
static void tbarSet(int pos) { if (auto *s = tbarWidget()) s->setValue(pos); else obs_frontend_set_tbar_position(pos); }
static void tbarRelease() { if (auto *s = tbarWidget()) Q_EMIT s->sliderReleased(); else obs_frontend_release_tbar(); }
static void moveTbar(const Mapping &m, int rawMidi) {
  if (!studio()) obs_frontend_set_preview_program_mode(true);
  if (!g_tbarSynced) {
    g_tbarFlip = (rawMidi >= 64);
    g_tbarSynced = true;
  }
  if (g_transitioning || g_tbarFinishing) return;

  int v = g_tbarFlip ? (127 - rawMidi) : rawMidi;
  if (g_tbarDone) {
    if (v <= 2) return;  // histéresis en el extremo al invertir dirección
    g_tbarDone = false;
  }

  if (!g_tbarActive) {
    if (v == 0) return;
    obs_source_t *tbarTrans = findTbarTransition(m.target);
    if (!tbarTrans) return;

    // Guarda la transición original de OBS y las escenas exactas antes de empezar
    if (g_savedTransition.empty()) {
      std::string cur = currentTransitionName();
      g_savedTransition = (cur == "Cut") ? obs_source_get_name(tbarTrans) : cur;
    }
    g_tbarOldProg = programSceneName();
    g_tbarNewProg = previewSceneName();

    bool isCut = currentTransitionName() == "Cut";
    if (currentTransitionName() != obs_source_get_name(tbarTrans)) {
      obs_frontend_set_current_transition(tbarTrans);
      if (isCut) { obs_source_release(tbarTrans); return; }
    }
    obs_source_release(tbarTrans);
    g_tbarActive = true;
  }

  if (v >= 127) {
    obs_frontend_release_tbar();
    g_tbarDone = true;
    g_tbarFlip = !g_tbarFlip;
    g_tbarActive = false;
    if (previewSceneName() != programSceneName()) {
      if (obs_source_t *cut = findTransitionById("cut_transition")) {
        obs_frontend_set_current_transition(cut);
        obs_source_release(cut);
      }
      obs_frontend_preview_program_trigger_transition();
      g_transitioning = true;
      g_transTimer->start(400);
    } else {
      restoreTransition();
      endTransition();
      requestRefresh();
    }
  } else if (v == 0) {
    obs_frontend_set_tbar_position(0);
    obs_frontend_release_tbar();
    g_tbarActive = false;
    restoreTransition();
    endTransition();
  } else {
    int pos = (v * 1023) / 127;
    obs_frontend_set_tbar_position(pos);
  }
}

static float volToUnit(float mul) { return std::cbrt(mul); }  // curva cúbica de fader tipo OBS

// ---- Ejecutar una acción
static void execute(const Mapping &m, const MidiEvent &e) {
  if (m.action == "volume") {
    if (m.target.empty() || e.msg != "cc") return;
    if (obs_source_t *s = obs_get_source_by_name(m.target.c_str())) {
      float u = e.value / 127.f;
      obs_source_set_volume(s, u * u * u);
      obs_source_release(s);
    }
    return;
  }
  if (m.action == "tbar") { if (e.msg == "cc") moveTbar(m, e.value); return; }
  if (!e.pressed()) return;
  if (m.action == "scene") {
    if (g_transitioning || g_tbarActive || g_tbarFinishing) {
      (m.dest == "preview" ? g_qPreview : g_qProgram) = m.target;
      return;
    }
    if (m.dest == "preview") {
      if (obs_source_t *s = obs_get_source_by_name(m.target.c_str())) { setPreview(s); obs_source_release(s); }
    } else {
      doProgram(m.target);
    }
  } else if (m.action == "mute") {
    if (obs_source_t *s = obs_get_source_by_name(m.target.c_str())) {
      obs_source_set_muted(s, !obs_source_muted(s));
      obs_source_release(s);
    }
  } else if (m.action == "stream") {
    obs_frontend_streaming_active() ? obs_frontend_streaming_stop() : obs_frontend_streaming_start();
  } else if (m.action == "record") {
    obs_frontend_recording_active() ? obs_frontend_recording_stop() : obs_frontend_recording_start();
  }
}

// ---- Feedback automático (LEDs / anillos)
static bool safeSendMidi(bool note, int number, int value) {
  if (!g_dev || !g_midi || g_connectedPort.empty()) return false;
  try {
    if (note) g_midi->sendNote(g_dev->default_channel, number, value);
    else g_midi->sendCC(g_dev->default_channel, number, value);
    return true;
  } catch (const std::exception &ex) {
    blog(LOG_WARNING, "[EasyMIDI] Error enviando MIDI: %s", ex.what());
  } catch (...) {
    blog(LOG_WARNING, "[EasyMIDI] Error desconocido enviando MIDI");
  }
  g_midi->close();
  g_connectedPort.clear();
  if (g_status) g_status->setText(TQ("Status.disconnected"));
  return false;
}

static bool sendOnce(int type, int number, int value, bool note) {
  auto key = std::make_pair(type, number);
  if (type == 1) {  // anillos de encoder: solo si cambia
    auto it = g_sent.find(key);
    if (it != g_sent.end() && it->second == value) return true;
    g_sent[key] = value;
  }
  return safeSendMidi(note, number, value);
}

static void refreshFeedback() {
  if (!g_dev || !g_midi || g_connectedPort.empty()) return;
  std::string curName = programSceneName();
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
        if (obs_source_t *s = obs_get_source_by_name(m.target.c_str())) {
          on = !obs_source_muted(s);
          obs_source_release(s);
        }
      }
      if (!sendOnce(0, c->led->number, on ? 1 : 0, true)) return;
    }
    if (c->ring && m.action == "volume") {
      if (obs_source_t *s = obs_get_source_by_name(m.target.c_str())) {
        int val = (int)std::lround(volToUnit(obs_source_get_volume(s)) * 127);
        obs_source_release(s);
        if (!sendOnce(1, c->ring->number, val, false)) return;
      }
    }
  }
}

static void clearAllLeds() {
  g_sent.clear();
  if (!g_dev) return;
  for (auto &c : g_dev->controls)
    if (c.led && !safeSendMidi(true, c.led->number, 0)) return;
}

// ---- Tabla de mapeos
static QString controlText(const Control &c) {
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
  for (auto &pr : g_profiles)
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
  if (g_chkAll) { g_chkAll->blockSignals(true); g_chkAll->setChecked(false); g_chkAll->blockSignals(false); }
  for (size_t r = 0; r < g_maps.size(); ++r) {
    g_table->insertRow((int)r);
    auto *chkWrap = new QWidget();
    auto *chkLay = new QHBoxLayout(chkWrap);
    chkLay->setContentsMargins(0, 0, 0, 0);
    chkLay->setAlignment(Qt::AlignCenter);
    auto *chk = new QCheckBox();
    chkLay->addWidget(chk);
    g_table->setCellWidget((int)r, 0, chkWrap);
    g_table->setItem((int)r, 1, new QTableWidgetItem(controlLabel(g_maps[r])));
    auto *act = new QComboBox();
    for (auto &a : ACTIONS) act->addItem(TQ(a.label), a.id);
    act->setCurrentIndex(act->findData(QString::fromStdString(g_maps[r].action)));
    auto *tgt = new QComboBox();
    fillTargets(tgt, g_maps[r].action, g_maps[r].target);
    g_table->setCellWidget((int)r, 2, act);
    auto *dst = new QComboBox();
    dst->addItem(TQ("Dest.program"), "program");
    dst->addItem(TQ("Dest.preview"), "preview");
    dst->setCurrentIndex(dst->findData(QString::fromStdString(g_maps[r].dest)));
    dst->setEnabled(g_maps[r].action == "scene");
    g_table->setCellWidget((int)r, 3, tgt);
    g_table->setCellWidget((int)r, 4, dst);
    QObject::connect(dst, &QComboBox::activated, g_table, [r, dst](int) {
      g_maps[r].dest = dst->currentData().toString().toStdString();
      saveMaps(); g_sent.clear(); refreshFeedback();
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
      g_maps[r].target = tgt->currentText().toStdString();
      saveMaps(); g_sent.clear(); refreshFeedback();
    });
  }
}

static void addMapping(const Control &c) {
  Mapping m{c.id, c.layer, c.type == "button" ? "scene" : c.type == "fader" ? "tbar" : "volume", "", "program"};
  for (size_t i = 0; i < g_maps.size(); ++i) if (g_maps[i] == m) { g_table->selectRow((int)i); return; }
  auto list = m.action == "scene" ? sceneNames() : m.action == "tbar" ? transitionNames() : audioSources();
  if (!list.empty()) m.target = list[0];
  g_maps.push_back(m);
  saveMaps();
  rebuildTable();
  g_table->selectRow((int)g_maps.size() - 1);
}

// ---- MIDI entrante (hilo RtMidi -> Qt)
static void onMidi(const MidiEvent &e) {
  QMetaObject::invokeMethod(g_dock, [e]() {
    if (!g_dev) return;
    const Control *c = g_dev->lookupInput(e.msg, e.number);
    if (!c) {
      logLine(QString("%1 %2 = %3 (%4)").arg(e.msg.c_str()).arg(e.number).arg(e.value).arg(TQ("Log.noprofile")));
      return;
    }
    if (c->type == "button")
      logLine(QString("%1 %2").arg(controlText(*c), TQ(e.pressed() ? "Log.pressed" : "Log.released")));
    else
      logLine(QString("%1 = %2").arg(controlText(*c)).arg(e.value));
    if (g_learn) {
      if (c->type == "button" && !e.pressed()) return;
      g_learn = false;
      g_learnBtn->setText(TQ("UI.learn"));
      g_status->setText(TQ("Status.added"));
      addMapping(*c);
      return;
    }
    for (auto &m : g_maps) if (m.control == c->id && m.layer == c->layer) execute(m, e);
    requestRefresh();
  }, Qt::QueuedConnection);
}

static void connectDevice(const QString &port) {
  g_midi->close();
  g_tbarSynced = false;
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
  saveSettings();
  rebuildTable();
  clearAllLeds();
  refreshFeedback();
}

static void onFrontendEvent(enum obs_frontend_event ev, void *) {
  if (ev == OBS_FRONTEND_EVENT_SCENE_LIST_CHANGED || ev == OBS_FRONTEND_EVENT_FINISHED_LOADING ||
      ev == OBS_FRONTEND_EVENT_TRANSITION_LIST_CHANGED) {
    QMetaObject::invokeMethod(g_dock, []() { rebuildTable(); requestRefresh(); }, Qt::QueuedConnection);
  } else if (ev == OBS_FRONTEND_EVENT_TRANSITION_STOPPED) {
    QMetaObject::invokeMethod(g_dock, []() {
      if (!g_tbarActive && !g_tbarFinishing) {
        restoreTransition();
        endTransition();
        requestRefresh();
      }
    }, Qt::QueuedConnection);
  } else if (ev == OBS_FRONTEND_EVENT_SCENE_CHANGED || ev == OBS_FRONTEND_EVENT_PREVIEW_SCENE_CHANGED ||
             ev == OBS_FRONTEND_EVENT_STUDIO_MODE_ENABLED || ev == OBS_FRONTEND_EVENT_STUDIO_MODE_DISABLED) {
    QMetaObject::invokeMethod(g_dock, []() { requestRefresh(); }, Qt::QueuedConnection);
  }
}

bool obs_module_load(void) {
  std::string dir;
  if (const char *e = getenv("EASYMIDI_DEVICES")) dir = e;
  else if (char *p = obs_module_file("devices")) { dir = p; bfree(p); }
  if (!dir.empty()) try { g_profiles = loadProfiles(dir); } catch (...) {}
  blog(LOG_INFO, "[EasyMIDI] %zu perfiles de dispositivo cargados desde %s", g_profiles.size(), dir.c_str());

  if (char *p = obs_module_config_path("mappings.json")) {
    std::string legacyPath = p;
    bfree(p);
    std::string cfgDir = QFileInfo(QString::fromStdString(legacyPath)).absolutePath().toStdString();
    g_profDir = cfgDir + "/profiles";
    QDir().mkpath(QString::fromUtf8(g_profDir.c_str()));
    g_settingsPath = cfgDir + "/settings.json";
    loadSettings();
    if (QFile::exists(QString::fromUtf8(legacyPath.c_str())) &&
        !QFile::exists(QString::fromUtf8(profilePath("Default").c_str()))) {
      QFile::copy(QString::fromUtf8(legacyPath.c_str()), QString::fromUtf8(profilePath("Default").c_str()));
    }
    g_mapPath = profilePath(g_curProfile);
    if (QFile::exists(QString::fromUtf8(g_mapPath.c_str()))) g_maps = qtLoadMappings(g_mapPath);
    blog(LOG_INFO, "[EasyMIDI] Perfil '%s': %zu mapeos; último dispositivo: '%s'",
         g_curProfile.c_str(), g_maps.size(), g_wantPort.c_str());
  }

  g_midi = new MidiIO();
  g_dock = new QWidget();
  auto *lay = new QVBoxLayout(g_dock);
  g_combo = new QComboBox();
  auto *refresh = new QPushButton(TQ("UI.refresh"));
  g_status = new QLabel(TQ("Status.choose"));
  g_learnBtn = new QPushButton(TQ("UI.learn"));
  auto *del = new QPushButton(TQ("UI.delete"));
  g_table = new QTableWidget(0, 5);
  g_table->setHorizontalHeaderLabels({"", TQ("UI.col.when"), TQ("UI.col.do"), TQ("UI.col.on"), TQ("UI.col.dest")});
  g_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
  g_table->setColumnWidth(0, 28);
  g_table->horizontalHeader()->setStretchLastSection(true);
  g_table->setSelectionBehavior(QAbstractItemView::SelectRows);
  g_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
  g_chkAll = new QCheckBox(g_table->horizontalHeader());
  g_chkAll->move(6, 4);
  QObject::connect(g_chkAll, &QCheckBox::toggled, g_table, [](bool on) {
    for (int r = 0; r < g_table->rowCount(); ++r)
      if (auto *w = g_table->cellWidget(r, 0))
        if (auto *c = w->findChild<QCheckBox *>()) c->setChecked(on);
  });
  g_log = new QListWidget();
  auto *row = new QHBoxLayout();
  row->addWidget(g_learnBtn);
  row->addWidget(del);
  g_profCombo = new QComboBox();
  auto *profNew = new QPushButton(TQ("UI.profile.new"));
  auto *profDel = new QPushButton(TQ("UI.profile.del"));
  auto *profRow = new QHBoxLayout();
  profRow->addWidget(new QLabel(TQ("UI.profile")));
  profRow->addWidget(g_profCombo, 1);
  profRow->addWidget(profNew);
  profRow->addWidget(profDel);

  auto fillProfiles = []() {
    g_profCombo->blockSignals(true);
    g_profCombo->clear();
    QDir d(QString::fromUtf8(g_profDir.c_str()));
    QStringList files = d.entryList({"*.json"}, QDir::Files, QDir::Name);
    if (!files.contains("Default.json")) g_profCombo->addItem("Default");
    for (const QString &f : files) g_profCombo->addItem(QFileInfo(f).baseName());
    int idx = g_profCombo->findText(QString::fromStdString(g_curProfile));
    if (idx >= 0) g_profCombo->setCurrentIndex(idx);
    g_profCombo->blockSignals(false);
  };
  fillProfiles();

  QObject::connect(g_profCombo, &QComboBox::activated, g_dock, [](int) {
    switchProfile(g_profCombo->currentText().toStdString());
  });
  QObject::connect(profNew, &QPushButton::clicked, g_dock, [fillProfiles]() {
    bool ok = false;
    QString name = QInputDialog::getText(g_dock, TQ("UI.profile"), TQ("UI.profile.prompt"),
                                         QLineEdit::Normal, "", &ok).trimmed();
    if (!ok || name.isEmpty()) return;
    g_curProfile = name.toStdString();
    g_mapPath = profilePath(g_curProfile);
    g_maps.clear();
    saveMaps();
    saveSettings();
    fillProfiles();
    rebuildTable();
    refreshFeedback();
  });
  QObject::connect(profDel, &QPushButton::clicked, g_dock, [fillProfiles]() {
    if (g_curProfile == "Default") return;
    QFile::remove(QString::fromUtf8(profilePath(g_curProfile).c_str()));
    switchProfile("Default");
    fillProfiles();
  });

  lay->addWidget(new QLabel(TQ("UI.midi")));
  lay->addWidget(g_combo);
  lay->addWidget(refresh);
  lay->addWidget(g_status);
  lay->addLayout(profRow);
  lay->addLayout(row);
  lay->addWidget(g_table, 2);
  lay->addWidget(new QLabel(TQ("UI.monitor")));
  lay->addWidget(g_log, 1);

  auto fill = []() {
    g_combo->clear();
    g_combo->addItem(TQ("UI.none"));
    for (auto &n : g_midi->inputs()) g_combo->addItem(QString::fromStdString(n));
    if (!g_wantPort.empty()) {
      int idx = g_combo->findText(QString::fromStdString(g_wantPort));
      if (idx > 0) {
        g_combo->setCurrentIndex(idx);
        if (g_connectedPort != g_wantPort) connectDevice(g_combo->itemText(idx));
      }
    }
  };
  fill();
  rebuildTable();

  QObject::connect(refresh, &QPushButton::clicked, g_dock, fill);
  QObject::connect(g_combo, &QComboBox::activated, g_dock, [](int i) {
    if (i <= 0) {
      g_midi->close();
      g_dev = nullptr;
      g_connectedPort.clear();
      g_wantPort.clear();
      saveSettings();
      g_status->setText(TQ("Status.disconnected"));
      return;
    }
    g_wantPort = g_combo->itemText(i).toStdString();
    connectDevice(g_combo->itemText(i));
  });
  QObject::connect(g_learnBtn, &QPushButton::clicked, g_dock, []() {
    if (!g_dev) { g_status->setText(TQ("Status.pickfirst")); return; }
    g_learn = !g_learn;
    g_learnBtn->setText(g_learn ? TQ("UI.learning") : TQ("UI.learn"));
    g_status->setText(g_learn ? TQ("Status.waiting") : TQ("Status.cancelled"));
  });
  QObject::connect(del, &QPushButton::clicked, g_dock, []() {
    bool removed = false;
    for (int r = g_table->rowCount() - 1; r >= 0; --r) {
      if (auto *w = g_table->cellWidget(r, 0)) {
        if (auto *c = w->findChild<QCheckBox *>()) {
          if (c->isChecked() && r < (int)g_maps.size()) {
            g_maps.erase(g_maps.begin() + r);
            removed = true;
          }
        }
      }
    }
    if (!removed) return;
    saveMaps();
    rebuildTable();
  });

  g_transTimer = new QTimer(g_dock);
  g_transTimer->setSingleShot(true);
  QObject::connect(g_transTimer, &QTimer::timeout, g_dock, []() {
    g_tbarActive = false;
    g_tbarFinishing = false;
    g_transitioning = false;
    g_tbarOldProg.clear();
    g_tbarNewProg.clear();
    restoreTransition();
    endTransition();
    requestRefresh();
  });

  g_fbFast = new QTimer(g_dock);
  g_fbFast->setSingleShot(true);
  g_fbSlow = new QTimer(g_dock);
  g_fbSlow->setSingleShot(true);
  QObject::connect(g_fbFast, &QTimer::timeout, g_dock, []() { refreshFeedback(); });
  QObject::connect(g_fbSlow, &QTimer::timeout, g_dock, []() { refreshFeedback(); });

  auto *timer = new QTimer(g_dock);
  QObject::connect(timer, &QTimer::timeout, g_dock, []() {
    static int tick = 0;
    ++tick;
    if (!g_connectedPort.empty() && tick % 5 == 0) {
      // Verificar cada ~1.5 s si el dispositivo USB sigue presente
      bool alive = false;
      for (auto &n : g_midi->inputs()) if (n == g_connectedPort) { alive = true; break; }
      if (!alive) {
        g_midi->close(true);
        g_connectedPort.clear();
        if (g_status) g_status->setText(TQ("Status.disconnected"));
        return;
      }
    }
    if (!g_connectedPort.empty()) refreshFeedback();
    if (g_connectedPort.empty() && !g_wantPort.empty() && tick % 10 == 0) {
      auto ins = g_midi->inputs();
      for (auto &n : ins) {
        if (n == g_wantPort) {
          g_combo->blockSignals(true);
          g_combo->clear();
          g_combo->addItem(TQ("UI.none"));
          for (auto &x : ins) g_combo->addItem(QString::fromStdString(x));
          g_combo->setCurrentText(QString::fromStdString(n));
          g_combo->blockSignals(false);
          connectDevice(QString::fromStdString(n));
          break;
        }
      }
    }
  });
  timer->start(300);

  obs_frontend_add_dock_by_id("easymidi", obs_module_text("UI.dock"), g_dock);
  obs_frontend_add_event_callback(onFrontendEvent, nullptr);
  return true;
}

void obs_module_unload(void) {
  obs_frontend_remove_event_callback(onFrontendEvent, nullptr);
  delete g_midi;
  g_midi = nullptr;
}
