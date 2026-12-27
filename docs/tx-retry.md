# Measuring WLAN transmit backpressure on BW16

AmebaD 3.1.9 returns `ERR_BUF` from `low_level_output` when the WLAN send
fails. The unicast path in `bridgeif_input` frees the received packet after
forwarding, including after that error. The experiment checks whether a
brief retry window helps on a real board. A successful retry only means
that the driver accepted the frame. It does not prove delivery over Wi-Fi.

## Build two comparable images

Use the [build prerequisites](build-macos.md) and leave
`BW16_NET_DIAGNOSTICS` unset. Detailed serial traces can distort timing.

```sh
python3 -m unittest discover -s tests -v
BW16_TX_RETRY=0 bash scripts/build.sh
BW16_TX_RETRY=1 bash scripts/build.sh
```

| Setting | Image | Forwarding |
| --- | --- | --- |
| Unset | `bin/bw16_repeater_firmware.bin` | Original, no TXQ counters |
| 0 | `build/BW16-tx-baseline.bin` | Original with TXQ counters |
| 1 | `build/BW16-tx-retry.bin` | Bounded retry with TXQ counters |

Experimental builds leave the standard image untouched. Select the intended
image explicitly with the uploader's `--firmware` option. Keep an unmodified
standard image available for rollback.

## Scope and cost

Only forwarded unicast frames use the experiment. The driver receives
locally originated traffic, broadcast and multicast through its original
path. The hook runs after Realtek's MAC translation, so retries never
repeat translation. Once the relay is active, an `ERR_BUF` on either
destination port can queue a private copy of up to 1518 bytes. New frames
for that port join the FIFO while it has room. A full FIFO drops the new
frame. Each port has two slots, about 6 KiB total for both queues.
The lwIP RX pool keeps no extra references.

One shared lwIP timer retries after 2 ms, subject to scheduler granularity.
Frames aged 12 ms or more are discarded at the next check. The queue also
discards frames on a down link, on a non-buffer error or when the relay
stops. Queue operations are serialized on the TCP/IP thread. No sleep or
busy wait occurs there. A sustained bottleneck can still cause loss or
increase latency. Both Wi-Fi hops share one radio and channel.

## Compare on a local network

1. Use a wired test server on your own LAN and one wireless client. Keep the
   same router channel, placement, power supply and client throughout.
2. Run `iperf3 -s` on the server. On the client run
   `iperf3 -c SERVER_IP -t 30` for upload and
   `iperf3 -c SERVER_IP -t 30 -R` for download. Establish a direct-to-router
   reference first. Compare the baseline and retry images under the same
   conditions, alternating them for at least three runs per direction.
3. Record median throughput, TCP retransmissions and ping latency under
   load. Verify DHCP, HTTPS and fallback to setup mode after upstream loss.
4. Every 10 seconds the Arduino loop reports approximate cumulative
   `[TXQ]` counters per destination port. Use differences across each trial,
   allowing the queue to drain first. Capture only these lines when sharing
   results. Other serial messages may include network names or addresses.

| Counter | Meaning |
| --- | --- |
| frames | Forwarded unicast frames presented to this port |
| busy | Driver ERR_BUF returns, including repeat attempts |
| queued | Frames copied into the FIFO, including followers |
| drained | Queued frames subsequently accepted by the driver |
| dropped | Frames discarded by this forwarding hook |

Compare dropped / frames together with measured throughput and latency.
If busy stays near zero, look elsewhere for the bottleneck. If drained
increases without a repeatable throughput benefit, keep the standard build.
Host tests simulate buffer pressure, timer wraparound, ordering, full queues,
link changes and relay shutdown. They do not measure radio performance.

Save baseline and retry logs separately, one uninterrupted trial per file.
Run `python3 scripts/txq.py baseline.log retry.log` to compute counter
differences. Port 0 is the STA side, port 1 the SoftAP side. Include an
idle sample on each side of the run. Do not infer Mbps from frame counts.
