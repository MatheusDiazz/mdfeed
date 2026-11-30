# MiniITCH wire format

Each UDP datagram contains one packet of at most 1,400 bytes. Unsigned integers are big-endian.
Character fields are ASCII. Prices are unsigned integers in units of $0.0001, so $123.45 is
1,234,500. Timestamps are nanoseconds since midnight.

| Header offset | Field | Size |
| --- | --- | --- |
| 0 | Session, space-padded | 10 bytes |
| 10 | Sequence of first message | 8 bytes |
| 18 | Message count | 2 bytes |

The 20-byte header is followed by exactly that many messages, each preceded by a two-byte
payload length. A heartbeat has zero messages and consists of the header alone.
The synthetic session and UDP handler use an initial sequence of one. Each data
packet advances the sender's sequence by its message count. A heartbeat carries
the next sequence and consumes no sequence numbers.

| Type | Bytes including type | Fields after the type byte, in wire order |
| --- | ---: | --- |
| S | 10 | timestamp u64, event code char (O open, C close) |
| R | 11 | locate u16, space-padded symbol char[8] |
| A | 28 | locate u16, timestamp u64, order ID u64, side char (B bid, S ask), shares u32, price u32 |
| E | 31 | locate u16, timestamp u64, order ID u64, executed shares u32, match ID u64 |
| X | 23 | locate u16, timestamp u64, order ID u64, canceled shares u32 |
| D | 19 | locate u16, timestamp u64, order ID u64 |
| U | 35 | locate u16, timestamp u64, original order ID u64, new order ID u64, shares u32, price u32 |

A directory message assigns a symbol its session-local locate. Order IDs are unique across
the session. An execution or cancel reduces remaining shares and removes the order at zero.
A delete removes the order. A replace removes the original and appends a new order on the
same side at its specified price, giving up the original order's queue position.

Truncated packets, invalid message lengths, and unknown types are malformed. Unknown locates
or orders are book-level rejections. Each reason is counted independently. The
codec also rejects trailing bytes and invalid side or event-code values.

## Feed file

The file concatenates records consisting of a two-byte big-endian packet length followed by
exactly that many packet bytes. EOF is valid between records. A partial length or packet is a
truncated file. A record length must be between 20 and 1,400 bytes inclusive.
