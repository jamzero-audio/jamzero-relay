# jamzero-server

The meeting point for [JamZero](https://github.com/jamzero-audio/jamzero) jam sessions over the Internet, built on
[AoO (Audio over OSC)](https://git.iem.at/cm/aoo).

## What it does

JamZero musicians send their audio to each other directly, peer to peer, over UDP. To do that over the Internet they first
need to find each other and to open a path through their home routers (NAT). This server does exactly that, and nothing
more:

- **Rooms** (over TCP): a musician's JamZero connects, joins a room by name and learns who else is in it.
- **Public addresses** (over UDP): each JamZero asks "what is my address seen from the Internet?" and the server answers.
  Members exchange these addresses through the room, then open a direct path to each other (UDP hole punching).

**The audio never goes through this server.** There is no relay: musicians whose routers block hole punching cannot play
together through it. In exchange the server costs almost nothing in bandwidth (a few short messages per musician per
session) and cannot be used to send traffic at someone else.

## How it works

It runs AoO's own server, with its built-in audio relay switched off. JamZero uses AoO's client, so both sides speak the
same protocol by construction.

- **TCP** is served by AoO itself: logins, rooms, members.
- **UDP** goes through a socket of this server, which only lets two kinds of messages reach AoO: the public-address query
  and pings. Everything else, including relay requests, is dropped without an answer.

UDP senders can lie about their address, so the UDP side is guarded:

- it only ever replies to an address that wrote to it in the last 2 seconds, so a forged query cannot aim replies at a
  third party;
- each address may send at most 10 packets per second;
- all replies together are capped at 2000 packets and 256 KB per second;
- at most 4096 addresses are tracked at once.

AoO sets no limit on TCP connections, so that limit comes from the hosting: `fly.toml` caps connections, and the
systemd unit caps open files.

## AoO

AoO is not copied into this repository: the build downloads it from upstream, pinned to the exact commit the JamZero
client uses (`cmake/Aoo.cmake`; the client vendors the same commit in
[jamzero](https://github.com/jamzero-audio/jamzero) `third_party/aoo`). Both sides must speak the same protocol, so
that commit is updated in both repositories together. To build without network access, point the build to a local copy:

```sh
cmake -S . -B build -DJAMZERO_RELAY_AOO_SOURCE_DIR=../jamzero/third_party/aoo
```

AoO is under the BSD license (copyright Winfried Ritsch, Christof Ressi and others). Its license text ships in the Docker
image (`/usr/share/doc/jamzero-server/AOO-LICENSE`) and has to accompany any other binary you distribute.

## Build and test

Needs CMake 3.20+, a C++17 compiler and git (Linux or macOS).

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build
```

The tests check the UDP rules, then run the server on the local machine with two real AoO clients: they join the same
room and meet each other, while relay requests and other datagrams get no answer and are forwarded nowhere.

## Run

```sh
build/jamzero-server --port 7078
```

Open port **7078 in TCP and UDP**. Every minute the server prints a line of counters: clients connected, UDP messages
received, answered and dropped (and why).

| Option | Default | Meaning |
|---|---|---|
| `--bind HOST` | all IPv4 addresses | UDP address to listen on (`fly-global-services` on Fly.io; also `JAMZERO_SERVER_BIND`) |
| `--port PORT` | 7078 | TCP and UDP port (AoO's default server port) |
| `--source-pps N` | 10 | UDP packets per second from one address |
| `--reply-pps N` | 2000 | UDP replies per second, all together |
| `--reply-bps N` | 256000 | UDP reply bytes per second, all together |
| `--max-sources N` | 4096 | UDP addresses tracked at once |
| `--stats-every S` | 60 | seconds between counter lines (0: never) |

## Deploy

- **Fly.io**: `fly.toml` (at the root, where `fly` looks for it). Allocate a dedicated IPv4 first (`fly ips allocate-v4`): Fly only carries UDP on one.
  The file binds UDP to `fly-global-services`, declares the TCP and UDP services, caps TCP connections and keeps a single
  machine always running (rooms live in its memory).
- **A VPS**: `deploy/jamzero-server.service` is a systemd unit.
- **Docker**: `docker build -t jamzero-server .` builds, runs the tests, then makes a small image running as `nobody`.

## Status

- Built and tested on macOS (also under the address and undefined-behavior sanitizers). Not yet verified: the Linux build,
  the Docker image, any deployment (Fly.io untested: check that the clients' UDP ports reach the server unchanged, NAT
  traversal relies on them), and the JamZero client using it (the client does not build AoO's network part yet).
- No authentication: anyone can create or join a room by name. Room passwords exist in AoO and can be used by the client.
- IPv4 only. No relay: by design, see above.
- This repository has no license yet.

`AGENTS.md` describes the code for contributors.
