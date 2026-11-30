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

## Codec and synthetic feed

The codec uses explicit big-endian operations and spans. It verifies lengths
before reading fields and uses fixed packet storage for decoded messages.
The feed reader and writer add record boundaries to the UDP payload bytes so
the replayer can send each record directly.

The generator uses a seeded random engine, per-symbol live-order vectors, and
ordered price indexes. Random walk updates move the reference price. New orders
usually use the current best price on that side with a small offset. Selecting
existing IDs from the live vector prevents references to filled or deleted
orders. The reference book is separate from generation so the integration test
can detect inconsistencies between the two implementations.

## Reference order book

Each side uses an ordered map of price levels. Each level keeps a FIFO list,
and a hash index maps live order IDs to price-level and queue positions. This
makes specific cancellations and fills independent of queue length. Aggregated
level queries walk their queues, which keeps the mutation logic simple. A
replacement moves the order to the back of its new level, even at the same price.
A snapshot visits levels in best-to-worst order and retains queue membership.

The reference book reserves hash buckets at startup and draws list, map, and
hash nodes from a shared recyclable pool. The handler's defaults reserve
256 symbol slots, up to 4,096 orders in a single symbol, and up to 65,536
live orders overall. Exhausting a configured limit produces a counted
capacity rejection. The reference implementation assumes libstdc++ node
sizes fit the pool's blocks on the supported Linux platform. Preallocation
bounds memory and avoids system allocation during updates at the cost of
reserving space for inactive books.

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
