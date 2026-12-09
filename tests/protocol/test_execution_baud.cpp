#include <ExecutionLink.h>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <iostream>

using namespace smart_mixer::protocol;
#define CHECK(x) do { if (!(x)) { std::cerr << __LINE__ << ": " << #x << '\n'; std::exit(1); } } while (false)

// Full-duplex 8N1 UART, with time spent on every byte and bounded TX storage.
// The panel services the link every 5 ms, independently of the motion loop.
struct SerialWire {
  struct Byte { char value; uint64_t ready; };
  std::deque<Byte> bytes;
  uint64_t now = 0, end = 0;
  size_t sent = 0;
  int available() const { return !bytes.empty() && bytes.front().ready <= now; }
  int read() {
    if (!available()) return -1;
    unsigned char value = bytes.front().value; bytes.pop_front(); return value;
  }
  size_t tryWrite(const char *data, size_t length) {
    if (end < now) end = now;
    size_t count = 0;
    while (count < length && bytes.size() < 128) {
      // Round up: the simulated link is slightly slower than 19200 baud.
      end += (10000000ULL + kLinkBaud - 1) / kLinkBaud;
      bytes.push_back({data[count++], end}); ++sent;
    }
    return count;
  }
};

void recipeAtWireSpeed(unsigned first, bool reverse, bool layered, unsigned mask) {
  ExecutionClient client; ExecutionServer server;
  Transport panel, motion; SerialWire toMotion, toPanel;
  ExecutionCalibration cal;
  cal.rateUlPerSecond[0] = 2000; cal.rateUlPerSecond[1] = 3000; cal.rateUlPerSecond[2] = 4000;
  cal.count = 2; cal.heights[0].ml = 5; cal.heights[0].steps = -200;
  cal.heights[1].ml = 100; cal.heights[1].steps = -30;
  CHECK(server.setCalibration(cal));
  int physical = -50; server.begin(0, false);
  unsigned starts[3] = {}, previousPump = 0;
  bool requested = false, started = false, completed = false;
  uint32_t stableSession = 0;
  for (uint32_t now = 0; now < 22000; ++now) {
    toMotion.now = toPanel.now = static_cast<uint64_t>(now) * 1000;
    if (now % 5 == 0) {
      panel.receive(toPanel, now, [&](const Packet &p, uint32_t at) { client.handle(p, at, panel); });
      client.tick(now, 0xDEADBEEF, panel); panel.transmit(toMotion);
      if (client.ready() && client.calibrationKnown() && !requested) {
        stableSession = client.session();
        CHECK(client.requestMix(mask & 1 ? 10000 : 0, mask & 2 ? 15000 : 0,
                                mask & 4 ? 20000 : 0, first, reverse, layered));
        requested = true;
      }
      if (started && !client.busy()) {
        CHECK(!std::strcmp(client.message(), "OK") || !std::strcmp(client.message(), "code=OK"));
        completed = true;
      }
      if (requested) CHECK(client.ready() && client.session() == stableSession);
    }
    motion.receive(toMotion, now, [&](const Packet &p, uint32_t at) { server.handle(p, at, physical >= 0, motion); });
    physical += server.tick(now, physical >= 0, motion);
    const unsigned pump = server.pump();
    if (pump && pump != previousPump) { ++starts[pump - 1]; started = true; }
    previousPump = pump;
    motion.transmit(toPanel);
  }
  CHECK(requested && started && completed && physical == 0 && !server.busy());
  for (unsigned i = 0; i < 3; ++i) CHECK(starts[i] == ((mask >> i) & 1));
  CHECK(panel.dropped() == 0 && motion.dropped() == 0);
  CHECK(panel.received().timeout == 0 && motion.received().timeout == 0);
  CHECK(panel.received().invalidChecksum == 0 && motion.received().invalidChecksum == 0);
}

int main() {
  for (unsigned first = 1; first <= 3; ++first)
    for (unsigned reverse = 0; reverse < 2; ++reverse)
      for (unsigned layered = 0; layered < 2; ++layered)
        for (unsigned mask = 1; mask < 8; ++mask)
          recipeAtWireSpeed(first, reverse, layered, mask);
  std::cout << "84 recipes at 19200 baud passed\n";
}
