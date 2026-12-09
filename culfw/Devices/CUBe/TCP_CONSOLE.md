# MQTT Cube TCP console hardening

The MQTT-enabled Cube console validates a complete command before dispatch.
First-character matches alone are not sufficient: HTTP/SIP/SMTP headers such as
`From:` and `Accept:` are not FS20/AskSin commands. Known command spellings retain
their real protocol handlers; arbitrary tails, partial hex and unknown forms are
rejected. Exact intentional OFF forms remain available. USB parsing is unchanged.
The intentional `BFF` hang command is not accepted over TCP.

This is a lexical/protocol boundary, not authentication. A client intentionally
sending a valid maintenance or radio command still has that command's authority.
Do not expose an unauthenticated control console to an untrusted network.

## Ownership and limits

- uIP callbacks only copy input and schedule work. Command/keepalive formatters
  run after the RX engine returns, never recursively inside its shared buffer.
- Each existing 128-byte input area is a bounded FIFO. The longest command is
  127 printable ASCII bytes plus newline. CR/LF and fragmentation are supported.
  Pending pipelines must also fit the FIFO; this is not an unlimited command
  queue. Overflow or invalid input discards unexecuted pending work and closes
  the session with a bounded error, rather than executing a truncated suffix.
- The dispatcher owns a copied command while yielding. A closed/reused slot
  cannot receive the former client's remaining reply or close request. Complete
  FIN commands can execute once before reuse; partial tails and stale reused
  work are discarded. No application reply is guaranteed after peer FIN.
- Existing current/last TX buffers remain bounded. In-flight data is retained
  until ACK; new sends respect MSS/window and preserve the unsent tail. A poll
  starts with zero send length; idle clients never inherit another reply.
- Congestion waits share a budget across clients. A still-stalled client is
  disconnected after about 512 ms of a blocked write, with a six-second total
  command congestion budget. Healthy clients continue. Nested output never
  recursively waits. A disconnected/overloaded reply is not silently reported
  as complete. No watchdog feed is introduced in waits.

The packed runtime state reuses the old four-byte client counter; no large
per-connection queue is allocated. The pure validator is built as Thumb while
the network engine and interrupts retain their existing ARM implementation.
Application/Recovery memory assertions must not be weakened to fit a build.

## Verification

Native tests cover supported grammar, fragmented/overlong/binary probes, FIFO
limits, real uIP poll isolation, actual-uIP plus actual-console long replies,
ACK/retransmission/MSS, stalled clients, slot reuse, FIN, keepalive, UDP callback
output and MQTT connection isolation. A private pinned reference Nmap corpus can
be passed with `-include tcp-probes.h`; upstream payload data is not embedded in
the public tests. A reference corpus is not proof of an installed FenPing image.

For live acceptance, record actual FenPing/Nmap/probe versions and target only
the verified Cube. Preserve current evidence and pause active console readers
while using passive capture, then compare uptime/journal/RF state before/after.
An automatic watchdog restart or radio recovery is a failure, even if the device
quickly returns online. No live scan or endurance result follows from host tests.
The non-MQTT legacy transport is unchanged by this separate MQTT console path.
