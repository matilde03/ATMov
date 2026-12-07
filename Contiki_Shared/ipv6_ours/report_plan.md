# LaTeX Report Structure Plan (ATMov Lab Project Part 2)

> **Constraints (Lab Specification)**
> - **Length:** Strictly **3 or 4 pages** (target: **4.0 full pages**).
> - **Format:** LaTeX (`IEEEtran` 2-column conference layout recommended).
> - **Required Metadata:** Project title, course (`ATMov 2026/2027`), **group number**, and **student names & IST IDs** on all delivered elements.
> - **Required Topics:**
>   1. Application description (characteristics / requirements)
>   2. Node Architecture and Network Architecture (both hardware and software)
>   3. [Operating] System Support and Special Requirements
>   4. Network Communications
>   5. Sensors and Actuators
>   6. Energy Management

---

## 1. Recommended LaTeX Setup

- **Document class:** `\documentclass[conference,a4paper]{IEEEtran}` (2-column, 10 pt)
  - Standard for IST/MEEC engineering reports; fits ~2,800–3,200 words + 2 figures + 2–3 compact tables cleanly into 4 pages without cramping fonts or margins.
  - *Alternative:* `\documentclass[10pt,a4paper,twocolumn]{article}` with `\usepackage[margin=1.8cm]{geometry}` if standard Arabic section numbering (`1, 2, 3`) is preferred over Roman numerals (`I, II, III`).
- **Recommended packages:**
  - `graphicx` (Cooja topology / PowerTracker plots)
  - `tikz` (clean vector architecture/topology diagrams)
  - `booktabs` (clean, compact tables)
  - `microtype` (improves line-breaking and naturally saves space)
  - `enumitem` (`nosep` compact bullet lists)
  - `hyperref` / `cite`
- **Suggested file layout (when creating the LaTeX project):**
  - `report/main.tex`
  - `report/refs.bib`
  - `report/figures/` (Cooja topology screenshot, PowerTracker plot/table data)

---

## 2. Page Budget Overview (Target: 4.0 Pages)

| Section | Budget | Lecture PDFs Mapped | Visuals / Tables |
| :--- | :---: | :--- | :--- |
| **Title + Abstract** | ~0.25 pg | — | — |
| **1. Application Description & Requirements** | ~0.40 pg | `7_NetArch` | — |
| **2. Node & Network Architecture (HW & SW)** | ~0.85 pg | `6_NodeArch`, `7_NetArch` | **Fig. 1:** Network topology + node SW blocks |
| **3. OS Support & Special Requirements** | ~0.65 pg | `10_OSSensNode1`, `11_OSSensNode2` | *(optional mini process diagram or inline list)* |
| **4. Network Communications & Security** | ~0.85 pg | `13_SensNetCom`, `7_NetArch` *(+ upcoming RPL/6LoWPAN PDFs)* | **Table 1:** Application protocol (`PING`, `ALARM`, `CFG`) |
| **5. Sensors and Actuators** | ~0.40 pg | `6_NodeArch` *(+ upcoming Sensors PDF)* | **Table 2:** LED & Serial CLI mapping |
| **6. Energy Management & Validation** | ~0.60 pg | `12_EnergMng`, `13_SensNetCom` | **Table 3 / Fig. 2:** Cooja PowerTracker results |
| **Conclusion & References** | *(included in Sec. 6 tail)* | — | 3–4 compact IEEE references |

**Total:** ~4.0 pages.

---

## 3. Detailed Section-by-Section Content Plan

### Title Block & Abstract (~0.25 pg)
- **Title:** *Wireless Sensor Network Monitoring and Alarm System in Contiki* (or similar).
- **Authors:** Group number, student names, IST numbers, course (`Mobile Applications and Technologies — 2026/2027`).
- **Abstract (4–5 lines):** Concise summary of the building room monitoring and alarm system implemented in Contiki/Cooja over IEEE 802.15.4 / 6LoWPAN / RPL, highlighting its decoupled protocol, multi-hop operation, basic security, and energy-aware event-driven design.

---

### Section 1: Application Description and Requirements (~0.40 pg)
- **Use case & characteristics:** Building room monitoring and alarm system with heterogeneous nodes (multiple room sensor nodes reporting to a central sink).
- **Room-node functional requirements:**
  - Periodic local temperature and people-presence sensing (1 s interval).
  - Local threshold evaluation and immediate visual actuation (Red LED for `temp > threshold`, Yellow LED for `presence == 1`, Green LED 1 s heartbeat).
  - Edge-triggered alarm transmission to the sink when alarms are enabled.
  - Periodic low-rate `PING` heartbeat for liveness and packet-loss monitoring.
  - Remote reconfiguration of temperature threshold and alarm enable/disable state.
- **Sink-node functional requirements:**
  - Central collection of room telemetry/alarms and per-room state tracking.
  - 5-notification circular FIFO buffer for recent alarms (`alarms` command clears unread indicator).
  - Interactive serial console (`help`, `alarms`, `rooms`, `thresh`, `alarm`, `status`, `clear`) supporting targeted (`<room_id>`) and broadcast (`*`) commands, including automatic synchronization of late-joining rooms.
  - Visual status indicators (Green heartbeat, latched Red packet-loss alert, latched Yellow unread-alarm alert).
- **Open extension (brief mention):** Sink acts as a natural gateway boundary for future external/Part 1 integration (e.g., forwarding alarms over serial/border router).

---

### Section 2: Node Architecture and Network Architecture (~0.85 pg)
*Maps to `6_NodeArch.pdf` and `7_NetArch.pdf`.*

- **Hardware Node Architecture:**
  - Connect to the standard 5-block WSN node model: **Controller (MCU)**, **Communication Device (RF Transceiver)**, **Sensors/Actuators**, **Memory (Flash/SRAM)**, and **Power Supply**.
  - Compare physical motes studied in class (e.g., TelosB / Z1 / MoteIST++ with TI MSP430 + IEEE 802.15.4 CC2420 transceiver) with our choice of **Cooja motes** (host-compiled virtual motes with emulated 802.15.4 radio, LEDs, and serial UART) — explain the engineering trade-off (fast compilation, ample RAM for debugging/CLI, full network-stack fidelity vs. lack of cycle-accurate MSP430 CPU/LPM modeling).
- **Network Architecture:**
  - **Heterogeneous topology:** 1 Sink (`ID:1`, RPL DAG root) + 4 Room nodes (`ID:2–5`).
  - **Single-hop & Multi-hop:** `ID:2, 3, 4` connect directly (1-hop) to `ID:1`; `ID:5` is placed out of direct radio range of `ID:1` and routes **multi-hop** via `ID:4` (`5 -> 4 -> 1`), illustrating store-and-forward relaying and path-loss constraints.
  - **WSN design principles applied:** Distributed self-organization (RPL), **in-network processing** (local threshold checking instead of raw streaming), **adaptive fidelity** (infrequent `PING` "all is well" messages vs. immediate `ALARM` events), and exploiting node heterogeneity (resource-rich/always-on sink vs. lightweight room nodes).
- **Software Architecture:**
  - Clean modular separation across four components:
    - `unicast-receiver_our.c` (sink logic, room registry, 5-alarm FIFO, serial CLI).
    - `unicast-sender_our.c` (room sensing loop, alarm queue, network TX/RX).
    - `protocol.h` / `protocol.c` (decoupled serialization/deserialization layer).
    - `sensors_emulated.h` / `sensors_emulated.c` (decoupled emulated sensor backend).
- **Figure 1:** Network topology (`ID:1` sink, `ID:2–4` 1-hop, `ID:5` 2-hop via `ID:4`) + high-level SW module block diagram.

---

### Section 3: Operating System Support and Special Requirements (~0.65 pg)
*Maps to `10_OSSensNode1.pdf` and `11_OSSensNode2.pdf`.*

- **WSN OS constraints & comparison:**
  - Severe RAM/ROM limits (1–10 KB RAM, 10–100 KB ROM), no MMU/protected memory, concurrency-intensive I/O bursts, "never poll / never block" discipline.
  - Brief comparison: traditional multi-threading (expensive per-thread stacks) vs. pure event-driven OS like **TinyOS** (single shared stack, split-phase calls, explicit state machines) vs. **Contiki** (event-driven kernel + **Protothreads**).
- **Protothreads in Contiki:**
  - Lightweight stackless threads (2 bytes state `lc_t`, single shared stack, C `switch`-based local continuations) offering sequential control flow (`PROCESS_WAIT_EVENT`, `PROCESS_WAIT_EVENT_UNTIL`) without manual state-machine boilerplate.
  - Cooperative scheduling vs. preemptive interrupts (`process_poll()` safe from interrupt context) and practical constraints (`static` local variables across yields, no `switch` across yields).
- **Our 3-Process Architecture per Node (`AUTOSTART_PROCESSES`):**
  - **Sink (`ID:1`):** `sink_net_process` (RPL root, `servreg-hack`, UDP RX), `sink_led_process` (1 s Green heartbeat), `sink_console_process` (serial CLI).
  - **Room (`ID:2–5`):** `room_net_process` (sink lookup, jittered initial `PING` + 60 s periodic `PING`, draining queued `ALARM`s, UDP RX), `room_led_process` (1 s Green heartbeat), `room_sensor_process` (1 s sampling, local LEDs, edge-triggered alarm queueing, room CLI).
- **IPC & Timers:**
  - Custom asynchronous event (`process_alloc_event()` + `process_post()`) from `room_sensor_process` to `room_net_process` when an alarm is queued (with `process_poll()` fallback if queue is full).
  - `process_poll(&room_sensor_process)` triggered in the UDP `receiver()` callback when `MSG_CFG` arrives, ensuring immediate local LED/threshold re-evaluation.
  - Event timers (`etimer`) for non-blocking periodic tasks (1 s LED/sampling, 5–14 s initial `PING`, 60 s steady-state `PING`).

---

### Section 4: Network Communications and Security (~0.85 pg)
*Maps to `13_SensNetCom.pdf`, `7_NetArch.pdf` (and upcoming Routing/RPL & 6LoWPAN PDFs).*

- **PHY & MAC Layer (IEEE 802.15.4):**
  - 2.4 GHz ISM band (250 kbps, O-QPSK, 16 channels, 127-byte max PSDU), CSMA-CA channel access, link-layer ACKs, and wireless channel impairments (path loss $\gamma > 2$, multipath, interference).
- **Network & Transport Stack (Contiki uIPv6):**
  - **6LoWPAN** header compression/fragmentation over 802.15.4.
  - **RPL** (IPv6 Routing Protocol for Low-Power and Lossy Networks) building a DODAG rooted at the sink (`aaaa::/64`) to support transparent multi-hop forwarding (`5 -> 4 -> 1`).
  - **Service Discovery:** `servreg-hack` (Service ID 190) allows room nodes to discover the sink's IPv6 address dynamically without hardcoding.
  - **UDP (`simple_udp_register`, port 1234):** Lightweight connectionless transport suitable for small periodic/event messages.
- **Custom Application Protocol (`protocol.h/.c`):**
  - Decoupled `struct wsn_msg` + `protocol_encode()` / `protocol_decode()` API isolating packet representation from application logic.
  - Three message types: `MSG_PING` (liveness + seq), `MSG_ALARM` (room, seq, temp, high_temp flag, presence), `MSG_CFG` (seq, threshold, alarms_enabled).
  - **Reliability / Monitoring:** Shared monotonic `tx_seq` across `PING` and `ALARM` lets the sink detect sequence gaps (packet loss) and latch the Red LED; `last_cfg_seq` deduplicates retransmitted `MSG_CFG` packets.
  - **ASCII vs. Binary trade-off:** Currently human-readable ASCII (`Option A`, ~11–26 B) for easy Cooja debugging, with clean drop-in swap to packed binary (`Option B`, ~4–9 B) without modifying sender/receiver code.
- **Basic Security:**
  - **Application-layer defenses implemented:** Sink room-ID allowlist (`{2, 3, 4, 5}`), **IPv6 address pinning** per registered room (rejects spoofed `room_id` packets from a different IPv6 source and logs `SECURITY WARNING`), and room-side sender verification (`uip_ipaddr_cmp` against sink address from `servreg-hack`) before applying `MSG_CFG`.
  - **Link-layer encryption discussion:** IEEE 802.15.4 AES-128 CCM\* security (Contiki `noncoresec_driver` via `project-conf.h` with pre-shared key) as the production-grade layer for confidentiality, integrity, and replay protection—and why it was analyzed rather than forced on Cooja motes for this prototype.
- **Table 1:** Compact summary of `MSG_PING`, `MSG_ALARM`, `MSG_CFG` (direction, trigger, ASCII format, approximate size vs. binary Option B).

---

### Section 5: Sensors and Actuators (~0.40 pg)
*Maps to `6_NodeArch.pdf` (and any upcoming Sensors/Actuators PDF).*

- **Sensor Classification & Emulation:**
  - Passive omnidirectional sensors (temperature + binary people presence) decoupled behind `sensors_emulated.h/.c` so real hardware drivers (e.g., SHT11/TMP102/PIR) can be swapped in transparently.
  - Three temperature generation modes: `TEMP_MANUAL`, `TEMP_CONSTANT`, and `TEMP_SINE` (implemented with a **fixed-point quarter-wave lookup table + linear interpolation**, avoiding floating-point and `libm` ROM/CPU overhead).
  - Interactive room serial CLI (`temp`, `constant`, `sin`, `presence`, `status`, `help`) for repeatable testing in Cooja, with `"DEBUG: "` prefixes on repetitive logs for Cooja's *Hide DEBUG:* filter.
- **Actuators (LEDs):**
  - **Room nodes:** Green (1 s heartbeat), Red (high temperature `temp > threshold`), Yellow (people presence `== 1`).
  - **Sink node:** Green (1 s heartbeat), Red (latched on detected packet loss / sequence gap, cleared via `clear`), Yellow (latched on unread `MSG_ALARM`, cleared via `alarms`).
- **Table 2:** Compact Room vs. Sink LED & Serial CLI reference table.

---

### Section 6: Energy Management & Experimental Validation (~0.60 pg)
*Maps to `12_EnergMng.pdf` and `13_SensNetCom.pdf`.*

- **Computation vs. Communication Trade-off:**
  - Transmitting 1 bit costs hundreds to thousands of CPU instructions; therefore, our design favors **local computation** (1 s sampling, threshold evaluation, LED actuation, fixed-point sine) and **edge-triggered transmission** (sending `ALARM` only on state transitions rather than streaming raw readings every second).
  - **Adaptive fidelity & payload efficiency:** Low-rate 60 s `PING`s keep traffic minimal during normal operation; swapping ASCII for binary `protocol.c` (Option B) further reduces radio TX/RX airtime ($E_{\text{tx}}$ scales with packet length $n/(R \cdot R_{\text{code}})$ plus transceiver startup energy).
- **MAC & Radio Duty Cycling:**
  - Main MAC energy drains: **idle listening**, **overhearing**, **collisions**, and **protocol overhead** (receiving consumes nearly as much power as transmitting).
  - Contrast always-on `nullrdc` (high idle listening, used for simple debugging) with Contiki's preamble-sampling **`contikimac`** (B-MAC / Low-Power Listening principles, periodic CCA checks, mode-switching overhead $E_{\text{saved}} > E_{\text{overhead}}$), and explain why multi-hop relay `ID:4` naturally incurs higher radio activity than leaf `ID:5`.
- **Experimental Validation (Cooja & PowerTracker):**
  - Brief summary of verified test cases from [test_plan.md](file:///c:/Users/MiguelSilva/Documents/Escola-Trabalhos/00_MEEC/3_Sem/01_ATMov/Labs-ATMov/Contiki_Shared/ipv6_ours/test_plan.md) (multi-hop routing `5 -> 4 -> 1`, 5-alarm FIFO, late-joiner sync, packet-loss Red LED, IPv6 spoofing rejection).
  - **Table 3 / Figure 2:** Cooja **PowerTracker** measurements (Radio ON %, TX %, RX %) for Sink (`ID:1`), Direct Leaf (`ID:2`), Relay (`ID:4`), and Multi-hop Leaf (`ID:5`), plus a brief honest note that Cooja motes accurately capture radio duty cycles while real CPU LPM/DVFS/race-to-dark energy profiling requires hardware-emulated targets (e.g., Z1/Sky/MSP430).
- **Conclusion (4–5 lines) & References:**
  - Concise wrap-up of achievements and future work (binary protocol swap, `noncoresec_driver` AES-128, Part 1 gateway integration).
  - 3–4 compact IEEE references (e.g., Dunkels et al. Contiki/Protothreads, Karl & Willig WSN textbook, IEEE 802.15.4, RFC 6550 RPL).

---

## 4. Checklist Before Generating the LaTeX Report

- [ ] **Remaining lecture PDFs:** Integrate concepts from any additional professor PDFs (e.g., Routing/RPL, 6LoWPAN, Sensors/Actuators, Security/Time Sync) into Sections 4–6.
- [ ] **Cooja test run:** Run [test_plan.md](file:///c:/Users/MiguelSilva/Documents/Escola-Trabalhos/00_MEEC/3_Sem/01_ATMov/Labs-ATMov/Contiki_Shared/ipv6_ours/test_plan.md) in the InstantContiki VM and record:
  - [ ] Clean Cooja Network topology screenshot (showing `ID:1` sink, `ID:2–4` 1-hop, `ID:5` 2-hop via `ID:4`).
  - [ ] Cooja **PowerTracker** Radio ON / TX / RX percentages (Test 11) for Sink, Leaf, Relay, and Multi-hop Leaf.
- [ ] **Group metadata:** Confirm Group number, full student names, and IST IDs for the LaTeX title block.
- [ ] **Final page check:** Compile with `pdflatex` and verify the PDF is **exactly 3 or 4 pages** (zero overflow onto page 5).
