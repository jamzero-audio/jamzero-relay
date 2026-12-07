# Two stages: build against the pinned AoO commit (fetched), then a small runtime image
FROM debian:bookworm-slim AS build
RUN apt-get update && apt-get install -y --no-install-recommends cmake g++ make git ca-certificates && rm -rf /var/lib/apt/lists/*
WORKDIR /src
COPY . .
RUN cmake -S . -B /build -DCMAKE_BUILD_TYPE=Release && cmake --build /build -j"$(nproc)" && ctest --test-dir /build --output-on-failure

FROM debian:bookworm-slim
COPY --from=build /build/jamzero-server /usr/local/bin/jamzero-server
# AoO's BSD license requires its notice with the binary
COPY --from=build /build/_deps/aoo-src/LICENSE /usr/share/doc/jamzero-server/AOO-LICENSE
USER nobody
EXPOSE 7078/tcp 7078/udp 7079/tcp
ENTRYPOINT ["/usr/local/bin/jamzero-server"]
