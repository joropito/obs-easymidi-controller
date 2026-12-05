#include "midi_io.hpp"
#include <RtMidi.h>
namespace easymidi {
MidiIO::MidiIO() : in_(new RtMidiIn()), out_(new RtMidiOut()) {}
MidiIO::~MidiIO() { close(); }
std::vector<std::string> MidiIO::inputs() const {
  std::vector<std::string> v; for (unsigned i = 0; i < in_->getPortCount(); ++i) v.push_back(in_->getPortName(i)); return v; }
std::vector<std::string> MidiIO::outputs() const {
  std::vector<std::string> v; for (unsigned i = 0; i < out_->getPortCount(); ++i) v.push_back(out_->getPortName(i)); return v; }
void MidiIO::thunk(double, std::vector<unsigned char> *m, void *u) {
  auto *self = static_cast<MidiIO *>(u);
  if (!m || m->size() < 3 || !self->cb_) return;
  unsigned char s = (*m)[0] & 0xF0; MidiEvent e;
  e.channel = ((*m)[0] & 0x0F) + 1; e.number = (*m)[1]; e.value = (*m)[2];
  if (s == 0x90) e.msg = "note";
  else if (s == 0x80) { e.msg = "note"; e.value = 0; }
  else if (s == 0xB0) e.msg = "cc";
  else return;
  self->cb_(e);
}
bool MidiIO::openInput(int idx, std::function<void(const MidiEvent &)> cb) {
  try { if (in_->isPortOpen()) in_->closePort();
    cb_ = std::move(cb); in_->openPort(idx); in_->setCallback(&MidiIO::thunk, this); return true;
  } catch (RtMidiError &) { return false; } }
bool MidiIO::openOutput(int idx) {
  try { if (out_->isPortOpen()) out_->closePort(); out_->openPort(idx); return true;
  } catch (RtMidiError &) { return false; } }
void MidiIO::close() {
  try { if (in_ && in_->isPortOpen()) { in_->cancelCallback(); in_->closePort(); }
        if (out_ && out_->isPortOpen()) out_->closePort(); } catch (RtMidiError &) {} }
void MidiIO::sendNote(int ch, int n, int v) {
  if (!out_ || !out_->isPortOpen()) return;
  std::vector<unsigned char> m{(unsigned char)(0x90 | ((ch - 1) & 0x0F)), (unsigned char)n, (unsigned char)v};
  try { out_->sendMessage(&m); } catch (RtMidiError &) {} }
void MidiIO::sendCC(int ch, int c, int v) {
  if (!out_ || !out_->isPortOpen()) return;
  std::vector<unsigned char> m{(unsigned char)(0xB0 | ((ch - 1) & 0x0F)), (unsigned char)c, (unsigned char)v};
  try { out_->sendMessage(&m); } catch (RtMidiError &) {} }
}
