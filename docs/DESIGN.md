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

## UDP transport and sequence policy

The receiver allocates packet buffers at startup and returns views into them,
which callers consume before receiving again. `recvmmsg` waits for one packet
and then drains queued packets up to the batch capacity. This avoids a syscall
per datagram during bursts without waiting for a whole batch when the feed is
quiet. Receive timeouts are configured on the socket during startup.

A packet covers the half-open sequence interval beginning at its header
sequence and spanning its message count. The tracker starts at a known
session sequence (one by default). It advances the expected sequence to the
furthest observed end. A packet ahead of this point records the skipped
range. A heartbeat advertises the sender's next sequence, so it can expose a
loss at the tail, and adjacent missing ranges are coalesced.

A data packet completely inside a recorded gap is accepted late. It shrinks,
splits, or removes that gap. A packet entirely inside seen sequence space is a
duplicate. A packet mixing seen and unseen sequence space is rejected as an
overlap to avoid applying any message twice. When a late packet fills the end
of a gap exposed by a heartbeat, it may also advance the high-water mark.
Late and duplicate counters count data packets. The missed counter counts
messages still absent. Sorted gap storage makes reports deterministic. The
tracker reserves this storage at startup and reports capacity exhaustion
without changing state. Splitting or removing a gap can shift subsequent entries.

Replay can pace the offered feed by elapsed steady-clock time or send at full
speed. Seeded loss and reordering apply to order-flow packets. Packets carrying
session events or symbol directories are sent in order so replay experiments
preserve setup and shutdown. A selected packet is held and sent after the next
undropped order-flow packet. The replayer flushes a held packet before metadata
and at EOF. A heartbeat during a pause never advertises a sequence past a held
packet. The last heartbeat advertises the next sequence after the final input
packet. The drop log stores sorted and coalesced ranges, one `start length` pair
per line.

## File and UDP handler

The file reader distinguishes a malformed record from a malformed packet. An
invalid record ends input because the reader cannot safely find the next
boundary. A malformed packet inside a complete record is counted and skipped.
Both handler modes count decoded messages before applying them and separately
count the book's rejection reasons. The report ranks symbols by successful order
updates and breaks ties by locate. Snapshots sort symbols by locate and preserve
price and queue order within each book.

The UDP handler uses one MiniITCH session per invocation. It sequences the
datagram using its bounded header, then decodes the packet body. A malformed body
is a decode rejection and its announced sequence range was already observed.
Duplicates and partial overlaps never reach the book. Accepted late packets
fill missing intervals and reach the book in arrival order. Reordering can
therefore produce book rejections or different state even after a gap closes.
This handler has no retransmission or state rebuild.

Replay sends a trailing heartbeat after its closing event. The handler recognizes
session completion after both are observed. A receive idle timeout bounds the wait
for an inactive sender. A complete end event is sufficient for a successful
timeout exit if the trailing heartbeat was lost. With no closing event, timeout
prints the partial report and returns a failure status.
