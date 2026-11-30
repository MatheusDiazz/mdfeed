# Design

## Development platform

```text
Linux pookie 6.17.0-22-generic #22~24.04.1-Ubuntu SMP PREEMPT_DYNAMIC Thu Mar 26 15:25:54 UTC 2 x86_64 x86_64 x86_64 GNU/Linux
g++ (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0
Ubuntu clang version 18.1.3 (1ubuntu1)
cmake version 3.28.3
1.11.1
```

## Component boundaries

Transport supplies datagrams, protocol decoding turns them into typed messages, and
the book consumes those messages. This keeps sockets out of the book and permits
file and UDP input to share decoding and book application. Packet storage is bounded
by the maximum datagram size. Canonical snapshots retain queue order for comparisons.
