#include "device_profile.hpp"
#include <cassert>
#include <iostream>
using namespace easymidi;
int main(int, char **argv) {
  auto ps = loadProfiles(argv[1]);
  auto *d = detect(ps, "X-TOUCH MINI MIDI 1");
  assert(d && d->id == "behringer-x-touch-mini");
  auto *b1 = d->find("button_1", "A"); assert(b1 && b1->input.number == 8 && b1->led);
  assert(d->find("button_16", "B")->input.number == 47);
  assert(d->find("fader", "B")->input.number == 10);
  assert(d->find("enc8_push", "B")->input.number == 31);
  assert(d->lookupInput("cc", 18)->id == "enc8_turn");
  assert(!detect(ps, "Launchpad"));
  std::cout << "OK " << d->controls.size() << " controles\n";
}
