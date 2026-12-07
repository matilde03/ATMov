# Design Decisions

## 1. Protocol Abstraction (`protocol.h` & `protocol.c`)
To keep the application logic decoupled from the wire format, both the sink and room nodes will share a common protocol module:

* **`protocol.h`** — Defines the message types (`MSG_PING`, `MSG_ALARM`, `MSG_CFG`), the in-memory `struct wsn_msg`, and the encode/decode API:
  * `int protocol_encode(const struct wsn_msg *msg, uint8_t *buf, size_t buf_size);`
  * `int protocol_decode(const uint8_t *buf, size_t len, struct wsn_msg *msg);`
* **`protocol.c`** — Implements `protocol_encode()` and `protocol_decode()`.
  * **Current choice:** **Option A (Delimited ASCII Text)** for human-readable debugging in Cooja's Log Listener and Radio Messages view.
  * **Future switch to Option B (Binary Struct):** Only the encode/decode functions inside `protocol.c` need to change; `unicast-receiver_our.c` and `unicast-sender_our.c` stay untouched.
* **`Makefile`** — Will include `PROJECT_SOURCEFILES += protocol.c` so Contiki automatically compiles and links `protocol.c` for both motes.

---

## 2. Message Types & Current Packet Format (Option A — Text)

Every packet includes a monotonically increasing **sequence number (`seq`)** per sender. Putting `seq` in *all* room-to-sink packets (both `PING` and `ALARM`) allows the sink to track exact packet loss per room (`expected_seq = last_seq + 1`) rather than only guessing from periodic pings. Including `seq` on `CFG` also allows room nodes to ignore out-of-order or duplicate config updates if retransmissions are added later.

| Direction | Type | Wire Format (ASCII) | Example | Purpose |
| :--- | :--- | :--- | :--- | :--- |
| Room $\rightarrow$ Sink | `PING` | `PING:<room_id>:<seq>` | `PING:2:1` | Registers room IPv6 address at sink & acts as a heartbeat / packet-loss probe. |
| Room $\rightarrow$ Sink | `ALARM` | `ALARM:<room_id>:<seq>:<temp>:<high_temp>:<presence>` | `ALARM:2:2:29:1:1` | Reports high-temperature (`0`/`1`) and/or people presence (`0`/`1`) along with current temperature. |
| Sink $\rightarrow$ Room | `CFG` | `CFG:<seq>:<threshold>:<alarms_enabled>` | `CFG:1:25:1` | Pushes both the temperature threshold and alarm-notification enable state (`0`/`1`) in one stateless packet. |

---

## 3. Project Files (`simple-udp-rpl_ours/`)

* `unicast-receiver_our.c` — Sink node (`sink-node`): RPL DAG root, room registry, 5-notification buffer, per-room packet-loss tracking, allowlist filtering, late-joiner config sync, and serial console.
* `unicast-sender_our.c` — Room nodes (`room-node-1..N`): LEDs (green activity, red temp, yellow presence), room serial console, edge-triggered `ALARM` queue, `PING` sender, and `CFG` listener with sink-address verification.
* `sensors_emulated.h` / `sensors_emulated.c` — Standalone sensor emulator (manual, constant, and fixed-point sine-wave temperature without `libm`, plus people presence).
* `protocol.h` / `protocol.c` — Shared message struct and encode/decode layer (currently ASCII, swappable to binary).
* `Makefile` — Build configuration pointing to `/home/user/Desktop/contiki` with `PROJECT_SOURCEFILES += protocol.c sensors_emulated.c`.
* `project_2_sim1.csc` — Cooja simulation setup.

---

## 4. Sink Node LEDs (`sink-node`)

* **Green LED (`LEDS_GREEN`):** Toggles every **1 second** via an `etimer` to indicate the sink node is active.
* **Red LED (`LEDS_RED`):** **Latched packet-loss indicator** — turns **ON** whenever a sequence gap (`seq > last_seq + 1`) is detected from any room node, and turns **OFF** when cleared/acknowledged via the serial console.
* **Yellow LED (`LEDS_YELLOW`):** **Unread alarm indicator** — turns **ON** when a new `ALARM` notification arrives, and turns **OFF** when the user consults the notifications on the serial console.

---

## 5. Sink Serial Console & 5-Notification Buffer (`sink-node`)

### Serial Commands
`thresh`, `alarm`, and `status` require a mandatory `<room|*>` target argument (`*` applies to all registered rooms):

| Command | Example | Action |
| :--- | :--- | :--- |
| `help` | `help` | Prints all available commands. |
| `alarms` | `alarms` | Prints the **last 5 alarm notifications** (oldest $\rightarrow$ newest) and turns **`LEDS_YELLOW` OFF**. |
| `rooms` | `rooms` | Lists all registered rooms (`room_id`, IPv6 address, `last_seq`, `lost_packets`) and total packet loss. |
| `thresh <room\|*> <val>` | `thresh 2 28` / `thresh * 28` | Sets the temperature threshold (°C) for one room or all rooms (`*`), increments `cfg_seq`, and sends `MSG_CFG`. |
| `alarm <room\|*> <on\|off>` | `alarm 2 off` / `alarm * on` | Enables (`on`/`1`) or disables (`off`/`0`) alarm notifications for one room or all rooms (`*`), increments `cfg_seq`, and sends `MSG_CFG`. |
| `status <room\|*>` | `status 2` / `status *` | Shows current `threshold`, `alarms_enabled`, and packet-loss stats for one room or all rooms (`*`). |
| `clear` | `clear` | Resets packet-loss counters and turns **`LEDS_RED` OFF**. |

### 5-Notification Buffer & Per-Room Config
* **Circular FIFO Buffer (`alarm_buf[5]`):** Stores the last 5 received `MSG_ALARM` notifications (`room_id`, `seq`, `timestamp`, `temp`, `high_temp`, `presence`), overwriting the oldest entry when full.
* **Per-Room State & Late-Joiner Sync:** Each registered `room_entry` tracks its own `threshold` (default `25`) and `alarms_enabled` (default `1`). Running `thresh *` or `alarm *` also updates `default_threshold` / `default_alarms_enabled`; whenever a new room registers (`is_new == 1`), the sink initializes it with those defaults and **always** pushes `MSG_CFG` (making the sink the single source of truth). Manual `thresh`/`alarm` commands also always send `MSG_CFG` so re-running a command acts as a manual retry over unreliable UDP.

---

## 6. Contiki Process (Protothread) Structure

Each node separates independent responsibilities into dedicated stackless Contiki `PROCESS_THREAD`s started via `AUTOSTART_PROCESSES(...)`:

* **`sink-node` (`unicast-receiver_our.c`) — Implemented:**
  1. `sink_net_process` — IPv6 global address, RPL DAG root, `servreg-hack` registration, and `simple_udp_register()`.
  2. `sink_led_process` — 1-second `etimer` toggling `LEDS_GREEN` (activity heartbeat).
  3. `sink_console_process` — Waits on `serial_line_event_message` and dispatches CLI commands.

* **`room-node` (`unicast-sender_our.c`) — Implemented:**
  1. `room_net_process` — `servreg-hack` lookup, faster initial `PING` (`5–14 s` with retry while `addr == NULL`, then 60 s `SEND_INTERVAL`), queued `ALARM` transmission, and `CFG` reception (calls `process_poll(&room_sensor_process)` for immediate re-evaluation).
  2. `room_led_process` — 1-second `etimer` toggling `LEDS_GREEN`.
  3. `room_sensor_process` — 1-second sensor sampling + room serial console, Red/Yellow LED actuation, edge-triggered alarm queueing (`pending_alarms[8]`), and waking `room_net_process` via `process_post()` (with `process_poll()` fallback).

---

## 7. Emulated Sensors, Room Console & Log Filtering

* **Sensor Emulation (`sensors_emulated.h/.c`):** Decoupled from `protocol.h` and networking. Supports `TEMP_MANUAL`, `TEMP_CONSTANT`, and `TEMP_SINE` (using a fixed-point quarter-wave lookup table with linear interpolation—no `libm` dependency) plus binary people presence (`0`/`1`).
* **Room Serial Commands:** `<value>` / `temp <value>`, `constant <value>`, `sin <mean> <amp> <period>`, `presence <0|1>`, `status`, and `help` (with `strtol` range validation).
* **Log Filtering (`DEBUG: `):** Repetitive logs (`PING` TX/RX, `Service 190 not found`, and periodic `sin` status) are prefixed with `"DEBUG: "` so Cooja's **Hide DEBUG:** toggle hides routine chatter while keeping `ALARM`, `CFG`, packet-loss, and command outputs visible.

---

## 8. Basic Security / Access Filtering

* **Sink (`unicast-receiver_our.c`):** `allowed_room_ids[] = {2, 3, 4, 5}` + `is_room_allowed()` rejects `MSG_PING` and `MSG_ALARM` from unauthorized room IDs before registering or buffering. Once a room ID is registered, its IPv6 address is pinned: packets claiming that `room_id` from a different `sender_addr` are rejected with a `SECURITY WARNING` log.
* **Rooms (`unicast-sender_our.c`):** `receiver()` verifies `uip_ipaddr_cmp(sender_addr, sink_addr)` against `servreg_hack_lookup(SERVICE_ID)` before applying `MSG_CFG`.
* **Note for Report (Link-Layer Encryption):** Kept Contiki's default `nullsec_driver` for simplicity and easy packet inspection in Cooja. Without link-layer encryption or DTLS, IPv6/ID filtering provides basic access control against stray nodes rather than full cryptographic authentication; real IEEE 802.15.4 AES-128 CCM\* encryption can be enabled with zero `.c` changes via Contiki's `noncoresec_driver` in a `project-conf.h`.

---

## 9. Platform & Network Stack Choices

* **Mote Platform (`TARGET=cooja`):** Chose **Cooja motes** over hardware-emulated `z1` / `moteist5` motes for faster simulation and no MSP430 RAM/ROM limits. Trade-off for energy evaluation: Cooja's **PowerTracker** radio duty cycle (ON/TX/RX) is accurate, whereas CPU/LPM `energest` timings are not hardware-accurate on native Cooja motes.
* **Base Example (`unicast` + RPL + `servreg-hack` vs. `broadcast`):** Chose `unicast-receiver` + `unicast-sender` over `broadcast-example` (1-hop link-local multicast) to support **multi-hop RPL routing** (`aaaa::/64`), distinct sink/room roles, and automatic sink discovery (`SERVICE_ID 190`).





