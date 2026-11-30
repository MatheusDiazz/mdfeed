# Benchmarks

No handler throughput measurements have been taken.

## Generator acceptance

The GCC 13.3.0 release generator wrote 10,000,000 messages (including the
session and directory messages) to a 276,498,254-byte feed in 1.12 seconds
of wall-clock time. GNU time measured the command below from the protocol
worktree. The machine was pookie, with an Intel Core i5-1135G7, 4 physical
cores, 8 logical CPUs, 7,765,788 kB MemTotal, and Linux 6.17.0-22-generic
on x86-64.

```sh
/usr/bin/time -f 'elapsed_seconds=%e' build/release/apps/mdgen/mdgen --symbols 8 --messages 9999990 --seed 1 --output ../../build/m2/ten-million.bin --summary ../../build/m2/ten-million.json
```
