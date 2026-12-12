# AGENTS.md

jamzero-server: the Internet meeting point of JamZero (rooms and NAT traversal; the client lives in
[jamzero](https://github.com/jamzero-audio/jamzero)). This file is the only project document.

## What it is

- AoO's server (`AooServer`) with its internal relay off (`setUseInternalRelay(false)`): the musicians' audio never goes
  through it. TCP is AoO's own listener (logins, groups = rooms, members; `runTcp()` runs AoO's loop). UDP goes through a
  socket of ours (`kAooServerExternalUDPSocket`).
- `src/discovery_server.*`: owns the IPv4 UDP socket, hands AoO only the two UDP messages a client sends a server
  (`/aoo/server/query`, the public-address query, and `/aoo/server/ping`; OSC, at most 512 bytes) and filters every UDP
  send through the policy in its send callback. Two threads (TCP loop, UDP loop); the policy is guarded by a mutex.
- `src/udp_policy.*` (pure, unit-tested): a reply only goes to a source heard within 2 s (a forged query cannot aim
  replies at a third party), 10 packets/s per source, all replies capped at 2000 packets/s and 256 KB/s, at most 4096
  sources. Command-line options (`--help`); `JAMZERO_SERVER_BIND` stands for `--bind`.
- `src/address_echo.*`: TCP port 7079 (`--echo-port`, 0 off), IPv4 and IPv6: every connection gets "JZADDR 1 <address>\n",
  the client's IP as seen here, and is closed. A JamZero node learns its public IPv6 address with it (behind NAT66, or a
  firewall that only opens to an address it sent to); Fly.io carries UDP over IPv4 only, TCP over IPv6 too. Behind Fly's
  proxy (`--echo-proxy`, `JAMZERO_ECHO_PROXY=1`, `proxy_proto` handler) the address comes from the PROXY v1 line; a
  connection without one within 2 s is closed unanswered; 64 at once. `tests/test_address_echo.cpp`.
- AoO's server does not use a client's TCP address (only the addresses the client reports at login), so a TCP proxy in
  front of it (Fly.io) is harmless. It has no client limit of its own ("TODO: check max. client count" in AoO): the
  hosting bounds TCP connections (`fly.toml` concurrency, `LimitNOFILE` in the systemd unit).

## Rules

- AoO is pinned to the commit the JamZero client vendors (`cmake/Aoo.cmake`, `61015861…`, develop of 2026-07-04): both
  sides must speak the same protocol. Update both together. Do not patch AoO; filter in front of it.
- `-DJAMZERO_RELAY_AOO_SOURCE_DIR=<path>` builds from a local AoO tree (offline, e.g. `../jamzero/third_party/aoo`).
- No relay. It was built and removed (git history): a public relay carries all the audio of the relayed musicians and
  can be turned against third parties; that cost and that risk were not worth it.
- Code and comments in English, one-line comments. Tests: `tests/test_udp_policy.cpp` (the rules) and
  `tests/test_discovery.cpp` (the server on loopback with two real `AooClient`s joining a room and meeting each other;
  relay requests and other datagrams answered by nothing and forwarded nowhere). Run them under sanitizers before
  committing. CI (`.github/workflows/tests.yml`, Ubuntu): Release tests, GCC ASan+UBSan tests (AoO links clang builds with libc++), the Docker build.
  `tests/ubsan.supp` silences two UBSan checks inside AoO only (`float-cast-overflow`, `object-size`).

## Deployment

- Fly.io (`fly.toml`, at the root): UDP needs a dedicated IPv4 and a socket bound to `fly-global-services` (set through
  `[env]`); TCP listens on all addresses; one machine, never stopped (rooms are in memory, anycast must not split them).
  Not tested on Fly: check that the clients' UDP source ports reach the server unchanged.
- VPS: `deploy/jamzero-server.service` (systemd, dynamic user, IPv4/IPv6 sockets only). `Dockerfile`: build and tests,
  then a small runtime image (TCP and UDP 7078, user nobody, AoO's license notice).

## Status

- Built and tested on macOS (Apple clang, with the local AoO copy; ASan clean, UBSan clean outside AoO). Not verified: the Linux build,
  the Docker image, any deployment, the JamZero client using it (it builds AoO with `AOO_NET OFF` today).
- Not built: authentication (rooms are open by name; AoO group passwords exist), IPv6 for AoO's UDP (Fly has none; the
  address echo covers what the clients need), metrics beyond the stats line. Not verified: the echo behind Fly's proxy.
