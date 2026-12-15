# 3DS network and crossplay checks, 2026-12-14

## Three-hour crowd replay

The offline replay drives the production `Client::update` through an in-memory
transport with all 48 remote Toon slots occupied. Each moving Toon sends five
poses per second and two animation changes and one Laff change every ten
seconds. The test drains events, checks positions and timestamps, and reads
all 48 badges every tick. The idle case keeps the same nameplates visible.

At both 30 and 60 Hz a moving run received 2,747,520 messages, including
2,592,000 poses, 103,680 animation updates and 51,840 Laff updates. No events
were dropped. Each run spans three hours of simulated time. The clock crosses
the 16-bit timestamp boundary repeatedly. Idle runs sent no requests.

These numbers are median CPU nanoseconds per simulated tick on the host,
from three alternating runs of each version after a warm-up. They include
test packet creation. The baseline used the same fixture with the original
network sources from `4232e5f`. Measurements exclude sockets, rendering,
emulation and physical hardware. They cannot establish a console frame rate.

| Display rate | Activity | Baseline | Updated |
| --- | --- | ---: | ---: |
| 30 Hz | Idle | 769 | 150 |
| 60 Hz | Idle | 762 | 150 |
| 30 Hz | Moving | 4,856 | 800 |
| 60 Hz | Moving | 2,824 | 506 |

The ARM11 compiler passed `-O2 -Wall -Wextra -Werror`. Combined object text
for `client.cpp`, `client_platform.cpp` and `platform_badge.cpp` measured
124,200 bytes before and 124,173 after. Final linked size depends on the
rest of the build.

Reproduce on the host from the repository root in Bash.

```bash
mkdir -p sdmc-out/perf
clang++ -std=c++17 -O2 -fno-rtti -fno-exceptions -Wall -Wextra -Werror -Isource \
  tools/perf_test/crowd_pump.cpp source/net/*.cpp source/game/*_logic.cpp \
  source/game/name_tables.cpp source/quest/quest_{data,text}.cpp \
  source/world/{toon_dna,suit_path,level_spec}.cpp tools/nettest/log_host.cpp \
  -lpthread -o sdmc-out/perf/crowd_pump
sdmc-out/perf/crowd_pump
```

## Regression checks

- The server tracks 256 platform watches per viewer. One stationary Toon
  with 255 successive visitors used to lose its subscription on the next
  arrival. The new request renews visible subscriptions before adding new
  IDs. A refused write preserves existing watches, and retries respect the
  250 ms throttle. A separate test covers colliding badge slots and reentry.
- After a 327.68 second pause, a new emote could look older than the previous
  one. The test covers a signed clock boundary, a full-cycle repeat, an
  ordinary duplicate, delayed arrivals and playback before clock sync.
- A partial position or Laff update used to change live state. All 32 pose
  layouts now consume the exact width reported by the DC. Short fields
  preserve the last complete pose, boat parent and Laff values.
- A full remote pool still routes a kart pose to the vehicle and an owner
  Laff update to the local Toon. Mixed remote parent, Laff and animation
  fields preserve event order. The dispatcher never drops a field just
  because it missed the preferred path.
- Host Clang with AddressSanitizer and UndefinedBehaviorSanitizer passed
  `crowd_pump`, `remote_net`, `owner`, `safe_zone`, `street_interest`,
  `extensions` and `interop`. These include interrupted travel, reconnects,
  Groups and whispers. The platform suite passed 170 checks and the DC
  numbering checks. Groups passed 68 Python tests and the C++ fixture.
  The stock DC files, handshake hash and manager messages are unchanged.
