# CUBe MAX reception pipeline

Single-radio MQTT builds use bounded polling and a two-packet software queue.
There is no RTOS, heap allocation, radio SPI interrupt handler or EEPROM migration.
Generic AVR and CUBEx4 receive paths remain unchanged.

## Framing and compatibility

`MAX_MORITZ_MSG` remains30 bytes including the length byte: the supported payload
ceiling is29, excluding that byte and the two appended radio status bytes.
The MAX initialization explicitly sets CC1101 PKTLEN to29 after radio reset.
A maximum supported packet therefore occupies32 of the64 hardware FIFO bytes.

The implementation's existing packet construction/decoding tests cover:

| Packet | Payload length, including MAX header but excluding length byte |
| --- | --- |
| Pair ping |23 |
| Week profile fragments |25 and23 |
| Temperature configuration |17 |
| Valve configuration |14 |
| Link/unlink |14 |
| Time information |15 |
| Typical state/measurement |11–16 |

These are supported implementation paths, not a claim about all undocumented
MAX extensions. Previously, oversized packets were silently masked/clamped to29,
potentially leaving unread bytes. They are now rejected rather than truncated.
Hardware-filtered oversized packets never reach software and cannot be counted
by the software rejection counter.

Before reading a frame, stable RXBYTES must contain the length byte, the complete
payload and both status bytes. Malformed/short/incomplete framing flushes the RX
FIFO explicitly; no unparseable tail is retained. The final CRC status is checked.
A full software queue drains/discards the new frame without overwriting older
owned packets or acknowledging an unretained packet.

## Scheduling and ACKs

The fast service only reads bounded SPI bytes, records capture time/RSSI, admits
eligible auto-ACKs and updates counters. No MQTT parsing, formatting or network
wait occurs there. Main-loop boundaries and Ethernet task checkpoints service RX
outside uIP callbacks and existing SPI transactions. TX on-air stages exclude RX.

Deferred processing handles one owned packet per call. Reentrancy is guarded;
its local copy survives a nested service call or slot reuse. Capture timestamps
drive freshness and receive-side observation windows; global ticks are never
rewound. Pending received packets are processed before bridge TX retry scheduling.
Matching value confirmation requires capture at or after successful command TX;
an old buffered value or a bare ACK is not readback.

Auto-ACKs retain their capture-relative minimum three8ms ticks. A due ACK suspends
an unstarted command, including one waiting for credits; it never preempts an
on-air transmission. The owned command resumes after ACKs and normal spacing,
without restarting its original wait timeout. Cancellation/abort preserve owner
notification semantics. Async TX progression is guarded against reentry through
console backpressure/error output. Duty-credit policy is unchanged.

## Memory and observation

Two fixed36-byte receive slots are paid for by reducing this board's console
send/retransmit buffers250->208 bytes. This changes packet chunking, not supported
reply length or128-byte input grammar. Real-uIP tests cover full900-byte responses,
ACKs/retransmits/MSS and MQTT slot isolation with the smaller buffers. There are
still64 device records, fixed Recovery/retention addresses and a3KiB stack floor.
Pure MQTT/diagnostic C modules use Thumb interworking to leave flash margin;
startup, interrupts, low-level SPI and radio control retain ARM code.

With `DIAGNOSTICS=1`, optional `qr` returns read-only `QR1` fields: t, frames, invalid, crc, dropped,
ack_busy, highwater, queued, max_gap and max_wait (all8-digit hexadecimal).
`dropped` includes queue saturation and queued frames discarded on reinit/mode
change. Gap/wait units are8ms ticks. Gap excludes deliberately active TX stages;
it is polling latency, not an interrupt timestamp. Counters wrap naturally.
The lean host collector queries QR only for an advertised RX diagnostic build and
requests details when error counters change. Existing QD1/QL2 schemas are unchanged.

This does not make all other firmware work preemptible. A sufficiently long
non-yielding task, disabled interrupts, an SPI hardware fault or prolonged RF
interference can still cause loss. Host simulations and successful builds are
not physical radio/endurance acceptance. Keep the watchdog and rollback.
