# AGENTS.md

jamzero-relay: the UDP relay of JamZero (the client lives in [jamzero](https://github.com/jamzero-audio/jamzero)). This file is the only project document.

## What it is

- AoO's server has an internal relay: a client sends a relay message naming a destination, the server rewrites the header
  with the sender's address and forwards it. A signaling server points clients to a relay with `AooServer::setRelayHost`
  (global or per group). This repository runs only that relay, behind a policy of its own; signaling and address discovery
  (`/aoo/server/query`) are not answered here.
- `src/relay_server.*`: owns an IPv4 UDP socket, gives AoO's `AooServer` an external socket (`kAooServerExternalUDPSocket`),
  hands it AoO relay messages only (binary: first byte `kAooMsgTypeRelay | 0x80`; OSC: `/aoo/relay`), and filters what it
  sends through the policy in its send callback. Single-threaded loop (`pollOnce`).
- `src/relay_policy.*` (pure, unit-tested): AoO's relay forwards to any address it is given, which makes a public server an
  open UDP reflector. The policy only forwards to an endpoint that has itself sent a valid relay message within the timeout
  (10 s), never to private, loopback, link-local, CGNAT or multicast addresses, and bounds packets and bytes per endpoint
  and direction (token buckets, 4000 packets/s and 4 MB/s by default: a relayed 64-frame stream is about 750 packets/s per
  room member) and the number of endpoints (512). Limits are command-line options (`--help`).
- AoO's `setup()` also opens a TCP listener on the same port; it is never served (no `run()`). Keep TCP closed.

## Rules

- AoO is pinned to the commit the JamZero client vendors (`cmake/Aoo.cmake`, `61015861…`, develop of 2026-07-04): both
  sides must speak the same relay format. Update both together. Do not patch AoO; filter in front of it.
- `-DJAMZERO_RELAY_AOO_SOURCE_DIR=<path>` builds from a local AoO tree (offline, e.g. `../jamzero/third_party/aoo`).
- Code and comments in English, one-line comments. Tests: `tests/test_relay_policy.cpp` (policy) and
  `tests/test_relay_forward.cpp` (real sockets on loopback through AoO's relay: no reflection to a stranger, forwarding with
  the source rewritten, non-relay messages unanswered). Run them under sanitizers before committing.

## Deployment

- VPS: `deploy/jamzero-relay.service` (systemd, dynamic user). `Dockerfile`: build and tests, then a small runtime image
  (`EXPOSE 7078/udp`, user nobody).
- Fly.io (`deploy/fly.toml`): UDP needs a dedicated IPv4 and `--bind fly-global-services`; one machine only (the endpoint
  table is in memory and anycast must not split a room). Not tested on Fly: check that relayed packets keep the clients'
  source ports.

## Status

- Built and tested on macOS (Apple clang, CMake, with the local AoO copy and with the fetched commit; ASan and UBSan clean).
  Not verified: the Linux build and the Docker image (the Docker daemon was not running), any deployment, the JamZero client
  using a relay (it builds AoO with `AOO_NET OFF` today; relaying needs AoO's client side).
- Not built: authentication of relay users (AoO relay messages carry none; a spoofed source can make an address "known" for
  10 s, bounded by the per-destination rate), IPv6, metrics export beyond the periodic stats line.
