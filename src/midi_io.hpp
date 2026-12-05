#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

class RtMidiIn;
class RtMidiOut;

namespace easymidi {

/** Decoded MIDI message (raw bytes are not exposed above MidiIO). */
struct MidiEvent {
  std::string msg;   ///< "note" | "cc"
  int number = 0, value = 0, channel = 1;  ///< 1-based MIDI channel (1..16)
  bool pressed() const { return msg == "note" && value > 0; }
};

/** Exception-safe wrapper around RtMidiIn / RtMidiOut. */
class MidiIO {
public:
  MidiIO();
  ~MidiIO();

  /** Lists available MIDI input port names. */
  std::vector<std::string> inputs() const;

  /** Lists available MIDI output port names. */
  std::vector<std::string> outputs() const;

  /** Opens MIDI input port `idx` and registers `cb` for incoming events. */
  bool openInput(int idx, std::function<void(const MidiEvent &)> cb);

  /** Opens MIDI output port `idx`. */
  bool openOutput(int idx);

  /** Closes MIDI ports. Set `deviceLost` if the USB device was unplugged. */
  void close(bool deviceLost = false);

  /** Sends a Note On/Off message (velocity 0 = off). */
  void sendNote(int channel, int note, int velocity);

  /** Sends a Control Change (CC) message. */
  void sendCC(int channel, int cc, int value);

private:
  std::unique_ptr<RtMidiIn> in_;
  std::unique_ptr<RtMidiOut> out_;
  std::function<void(const MidiEvent &)> cb_;
  static void thunk(double, std::vector<unsigned char> *, void *);
};

}  // namespace easymidi
