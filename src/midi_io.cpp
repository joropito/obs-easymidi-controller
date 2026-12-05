#include "midi_io.hpp"
#include <RtMidi.h>
namespace easymidi {
MidiIO::MidiIO() : in_(new RtMidiIn()), out_(new RtMidiOut()) {}
MidiIO::~MidiIO() { close(); }

std::vector<std::string> MidiIO::inputs() const {
  std::vector<std::string> v;
  try {
    RtMidiIn *p = in_.get(); RtMidiIn tmp; if (!p) p = &tmp;
    unsigned n = p->getPortCount();
    for (unsigned i = 0; i < n; ++i) v.push_back(p->getPortName(i));
  } catch (...) {}
  return v;
}

std::vector<std::string> MidiIO::outputs() const {
  std::vector<std::string> v;
  try {
    RtMidiOut *p = out_.get(); RtMidiOut tmp; if (!p) p = &tmp;
    unsigned n = p->getPortCount();
    for (unsigned i = 0; i < n; ++i) v.push_back(p->getPortName(i));
  } catch (...) {}
  return v;
}

void MidiIO::thunk(double, std::vector<unsigned char> *m, void *u) {
  try {
    auto *self = static_cast<MidiIO *>(u);
    if (!self || !m || m->size() < 3 || !self->cb_) return;
    unsigned char s = (*m)[0] & 0xF0;
    MidiEvent e;
    e.channel = ((*m)[0] & 0x0F) + 1;
    e.number = (*m)[1];
    e.value = (*m)[2];
    if (s == 0x90) e.msg = "note";
    else if (s == 0x80) { e.msg = "note"; e.value = 0; }
    else if (s == 0xB0) e.msg = "cc";
    else return;
    self->cb_(e);
  } catch (...) {}
}

bool MidiIO::openInput(int idx, std::function<void(const MidiEvent &)> cb) {
  try {
    if (!in_) in_.reset(new RtMidiIn());
    if (in_->isPortOpen()) { in_->cancelCallback(); in_->closePort(); }
    cb_ = std::move(cb);
    in_->openPort(idx);
    in_->setCallback(&MidiIO::thunk, this);
    return true;
  } catch (...) { return false; }
}

bool MidiIO::openOutput(int idx) {
  try {
    if (!out_) out_.reset(new RtMidiOut());
    if (out_->isPortOpen()) out_->closePort();
    out_->openPort(idx);
    return true;
  } catch (...) { return false; }
}

void MidiIO::close(bool deviceLost) {
  try {
    if (in_) {
      if (deviceLost) {
        in_->cancelCallback();
        in_.release();  // avoid midiInClose on a USB handle already invalidated by Windows
      } else {
        if (in_->isPortOpen()) { in_->cancelCallback(); in_->closePort(); }
        in_.reset();
      }
    }
  } catch (...) { in_.release(); }
  try {
    if (out_) {
      if (deviceLost) {
        out_.release();
      } else {
        if (out_->isPortOpen()) out_->closePort();
        out_.reset();
      }
    }
  } catch (...) { out_.release(); }
}

void MidiIO::sendNote(int ch, int n, int v) {
  try {
    if (!out_ || !out_->isPortOpen()) return;
    std::vector<unsigned char> m{(unsigned char)(0x90 | ((ch - 1) & 0x0F)), (unsigned char)n, (unsigned char)v};
    out_->sendMessage(&m);
  } catch (...) {}
}

void MidiIO::sendCC(int ch, int c, int v) {
  try {
    if (!out_ || !out_->isPortOpen()) return;
    std::vector<unsigned char> m{(unsigned char)(0xB0 | ((ch - 1) & 0x0F)), (unsigned char)c, (unsigned char)v};
    out_->sendMessage(&m);
  } catch (...) {}
}
}
