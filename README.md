# jamzero-relay

A UDP relay for [JamZero](https://github.com/jamzero-audio/jamzero) jam sessions over the Internet, built on
[AoO (Audio over OSC)](https://git.iem.at/cm/aoo).

## Why a relay

JamZero musicians send their audio to each other directly, peer to peer, over UDP. On the Internet most of them sit behind
a home router (NAT), and JamZero opens a direct path through it with hole punching. That works for most routers, but not
all of them: some carrier and corporate networks block it. For those musicians the audio has to go through a public
server in the middle. This is that server.

It does one thing: it forwards audio packets between musicians who cannot reach each other directly. It does not run
rooms, does not help musicians find each other and does not look at the audio. A relayed path is slower than a direct
one (the packets take a detour through the server), so it is only a fallback.

## How it works

The relay is AoO's own relay, the one built into AoO's server, so it speaks exactly the format the JamZero client sends:

1. A musician's AoO client wraps each audio packet in a relay message that names the final destination.
2. The relay checks the message (see below), rewrites the header with the sender's address and forwards it.
3. The receiving client unwraps it and plays it as if it came directly from the sender.

AoO's relay forwards to whatever address a packet names. Left alone, a public server would let anyone bounce traffic at
any machine on the Internet. So this relay filters in front of it:

- it only sends to an address that has itself sent a valid relay message in the last 10 seconds;
- it never sends to private, loopback, link-local, carrier-NAT or multicast addresses;
- it limits each address, in each direction, to 4000 packets/s and 4 MB/s (a relayed musician uses about 750 packets/s
  at 64-frame blocks, so this leaves room for about five);
- it tracks at most 512 addresses at once.

Anything that is not an AoO relay message gets no answer.

## AoO

AoO is not copied into this repository: the build downloads it from upstream, pinned to the exact commit the JamZero
client uses (`cmake/Aoo.cmake`; the client vendors the same commit in
[jamzero](https://github.com/jamzero-audio/jamzero) `third_party/aoo`). Both sides must speak the same relay format, so
that commit is updated in both repositories together. To build without network access, point the build to a local copy, for example the one in the
JamZero repository:

```sh
cmake -S . -B build -DJAMZERO_RELAY_AOO_SOURCE_DIR=../jamzero/third_party/aoo
```

AoO is under the BSD license (copyright Winfried Ritsch, Christof Ressi and others). Its license text ships in the Docker
image (`/usr/share/doc/jamzero-relay/AOO-LICENSE`) and has to accompany any other binary you distribute.

## Build and test

Needs CMake 3.20+, a C++17 compiler and git (Linux or macOS).

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build
```

The tests check the filtering rules, then send real packets through AoO's relay on the local machine: a packet to an
address that never contacted the relay is dropped, forwarded packets carry the sender's address, and anything else gets
no answer.

## Run

```sh
build/jamzero-relay --port 7078
```

Open **UDP port 7078 only**. AoO also opens a TCP listener on the same port; the relay never uses it, so keep TCP closed
in the firewall. Every minute the relay prints a line of counters (packets forwarded, dropped and why).

| Option | Default | Meaning |
|---|---|---|
| `--bind HOST` | all IPv4 addresses | address to listen on (`fly-global-services` on Fly.io) |
| `--port PORT` | 7078 | UDP port (AoO's default server port) |
| `--timeout S` | 10 | a sender is forgotten after this many seconds of silence |
| `--pps N` | 4000 | packets per second, per address and direction |
| `--bps N` | 4000000 | bytes per second, per address and direction |
| `--max-endpoints N` | 512 | addresses tracked at once |
| `--stats-every S` | 60 | seconds between counter lines (0: never) |
| `--allow-private` | off | also relay to private and loopback addresses (tests only) |

## Deploy

- **A VPS** (any host with a public IPv4): `deploy/jamzero-relay.service` is a systemd unit.
- **Docker**: `docker build -t jamzero-relay .` builds, runs the tests, then makes a small image running as `nobody`.
- **Fly.io**: `deploy/fly.toml`. Fly needs a dedicated IPv4 for UDP, the `--bind fly-global-services` option, and a single
  machine (the relay keeps who is talking in memory).

The bandwidth is the real cost: every relayed stream goes in and out of the server, about 1.2 Mbit/s each way per
relayed musician at 48 kHz, 24-bit mono. Put the server close to the musicians, since its distance adds to their latency.

## Status

- Built and tested on macOS. Not yet verified: the Linux build, the Docker image, any deployment (Fly.io untested), and
  the JamZero client using it (the client, in [jamzero](https://github.com/jamzero-audio/jamzero), does not build AoO's
  relay support yet).
- Users are not authenticated: AoO relay messages carry nothing to check. Someone forging a sender's address can make
  it "known" for 10 seconds; the per-address limits bound what that allows.
- IPv4 only.
- This repository has no license yet.

`AGENTS.md` describes the code for contributors.
