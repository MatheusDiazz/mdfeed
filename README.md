# mdfeed

mdfeed is a C++20 market data feed handler for x86-64 Linux. It parses
[MiniITCH](docs/PROTOCOL.md) packets from files or UDP and maintains price-time
priority order books by symbol. The UDP path batches receives with `recvmmsg`
and reports missing ranges, duplicates, and late packets.

```mermaid
flowchart LR
  Gen[mdgen] --> Feed[MiniITCH feed file]
  Feed --> Replay[mdreplay]
  Replay --> UDP[UDP receive and sequence tracking]
  UDP --> Decode[Packet decoder]
  Feed --> Reader[Feed file reader]
  Reader --> Decode
  Decode --> Books[Book manager and per-symbol books]
  Books --> Report[mdhandler report or snapshot]
```

## Quick start

Build with CMake 3.20 or later and Ninja. Use GCC 11 or Clang 14 or later.
CMake uses an installed GoogleTest when available.

```sh
cmake --preset release
cmake --build --preset release
build/release/apps/mdgen/mdgen --output build/feed.bin --symbols 8 --messages 50000 --seed 123
build/release/apps/mdhandler/mdhandler --file build/feed.bin
```

Start the handler in one terminal, then run the replay in another.

```sh
build/release/apps/mdhandler/mdhandler --udp 127.0.0.1:9000
```

```sh
build/release/apps/mdreplay/mdreplay --file build/feed.bin --port 9000 --rate 100000 \
  --drop-rate 0.01 --reorder 0.005 --seed 262 --drop-log build/drops.log
```

The generator writes `build/feed.bin.json` with message counts. `--messages` controls
the size of the order flow. The session also includes its opening, directory,
and closing messages. The handler writes a JSON report to standard output.
Use `--snapshot PATH` to save the final order contents and queue order.

The UDP handler accepts a single session per invocation. It exits after an end
event and the final heartbeat, or when no packets arrive before the idle timeout.
Loss or reordering can affect book state because updates are applied in arrival
order. The report includes outstanding gaps and book rejections.

## Tests

```sh
ctest --preset release
cmake --preset asan
cmake --build --preset asan
ctest --preset asan
```

The suite covers malformed packets, randomized packet mutations, deterministic
generation, order book state, file reports, and real UDP loopback with both
lossy and lossless replay. See [design decisions](docs/DESIGN.md) and
[measurements](docs/BENCHMARKS.md).
