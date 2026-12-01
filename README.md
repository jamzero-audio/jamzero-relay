# jamzero-relay

UDP relay for [JamZero](../jamzero) rooms on the Internet: when two musicians cannot reach each other directly (NAT that
resists hole punching), their AoO packets go through this relay. It only relays: no signaling, no address discovery.

```sh
cmake -S . -B build && cmake --build build && ctest --test-dir build   # fetches the pinned AoO commit
build/jamzero-relay --port 7078
```

Expose UDP 7078 only. See `AGENTS.md` for how it works, its limits and deployment (`deploy/`, `Dockerfile`).
