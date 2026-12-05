#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

class RtMidiIn;
class RtMidiOut;

namespace easymidi {
// Mensaje MIDI ya interpretado (sin bytes crudos hacia arriba)
struct MidiEvent {
  std::string msg;   // "note" | "cc"
  int number = 0, value = 0, channel = 1;  // channel 1..16
  bool pressed() const { return msg == "note" && value > 0; }
};
class MidiIO {
public:
  MidiIO(); ~MidiIO();
  std::vector<std::string> inputs() const, outputs() const;
  bool openInput(int idx, std::function<void(const MidiEvent &)> cb);
  bool openOutput(int idx);
  void close(bool deviceLost = false);
  void sendNote(int channel, int note, int velocity);
  void sendCC(int channel, int cc, int value);
private:
  std::unique_ptr<RtMidiIn> in_; std::unique_ptr<RtMidiOut> out_;
  std::function<void(const MidiEvent &)> cb_;
  static void thunk(double, std::vector<unsigned char> *, void *);
};
}
