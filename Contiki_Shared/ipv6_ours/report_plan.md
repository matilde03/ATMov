# LaTeX Report Structure Plan (ATMov Lab Project Part 2)

> **Constraints (Lab Specification)**
> - **Length:** Strictly **3 or 4 pages** (target: **4.0 full pages**).
> - **Format:** LaTeX (`IEEEtran` 2-column conference layout).
> - **Required Metadata:** Project title, course (`ATMov 2026/2027`), **group number**, and **student names & IST IDs** on all delivered elements.
> - **Writing Style:** **Direct, concrete, project-first, zero boilerplate.** No generic filler ("In today's world of IoT...") or long textbook summaries. Every theoretical concept is introduced in 1–2 sentences *strictly to justify or explain a concrete design choice in our implementation*.
> - **No Citations / No References:** Do **not** include any `\cite{...}` commands, bibliography, or References section in the LaTeX report.
> - **Required Topics (Lab Handout Section 4):**
>   1. Application description (characteristics / requirements)
>   2. Node Architecture and Network Architecture (both hardware and software)
>   3. [Operating] System Support and Special Requirements
>   4. Network Communications
>   5. Sensors and Actuators
>   6. Energy Management

---

## 1. Recommended LaTeX Setup

- **Document class:** `\documentclass[conference,a4paper]{IEEEtran}` (2-column, 10 pt)
  - Clean, dense technical layout: fits ~2,800–3,200 words + 1–2 figures + 3 compact tables into **4 full pages** without cramped fonts.
  - *Alternative:* `\documentclass[10pt,a4paper,twocolumn]{article}` with `\usepackage[margin=1.8cm]{geometry}` if Arabic section numbering (`1, 2, 3`) is preferred.
- **Packages:** `graphicx`, `tikz`, `booktabs`, `microtype`, `enumitem` (`nosep`), `hyperref`.
- **Suggested file layout:**
  - `report/main.tex`
  - `report/figures/` (Cooja topology screenshot / TikZ diagram)

---

## 2. Page Budget Overview (Target: 4.0 Pages)

| Section | Budget | Lecture PDFs Mapped | Visuals / Tables |
| :--- | :---: | :--- | :--- |
| **Title + Abstract** | ~0.20 pg | — | — |
| **1. Application Description & Requirements** | ~0.35 pg | `7_NetArch`, `IoT` | — |
| **2. Node & Network Architecture (HW & SW)** | ~0.75 pg | `6_NodeArch`, `7_NetArch`, `DevEmbSys` | **Fig. 1:** Network topology (`5 -> 4 -> 1`) + SW modules |
| **3. OS Support & Protothread Design** | ~0.80 pg | `10_OSSensNode1`, `11_OSSensNode2`, `DevEmbSys` | **Table 1:** All 6 Protothreads (Sink & Room), triggers & roles |
| **4. Network Communications & Security** | ~0.85 pg | `13_SensNetCom`, `IoT`, `7_NetArch` | **Table 2:** Protocol messages (`PING`, `ALARM`, `CFG`) + sizes |
| **5. Sensors and Actuators** | ~0.40 pg | `Sensors & Actuators (1 & 2)`, `6_NodeArch` | *(compact inline LED/CLI summary)* |
| **6. Energy Management & Validation** | ~0.65 pg | `12_EnergMng`, `13_SensNetCom` | **Table 3:** Cooja PowerTracker (ON / TX / RX %) + Payload comparison |
| **Conclusion** | *(tail of Sec. 6)* | — | *(No references/citations)* |

**Total:** ~4.0 pages.

---

## 3. Detailed Section-by-Section Content Plan

### Title Block & Abstract (~0.20 pg)
- **Header:** Project title, Group number, Student names & IST IDs, ATMov 2026/2027.
- **Abstract (3–4 lines):** Direct summary of what we built (5-node Contiki/Cooja room monitoring and alarm WSN over IEEE 802.15.4 / 6LoWPAN / RPL / UDP), its main features (multi-hop routing, 6-protothread event-driven architecture, decoupled protocol, IPv6-pinned security), and validation results.

---

### Section 1: Application Description and Requirements (~0.35 pg)
- **System goal:** Building room monitoring and alarm WSN with 1 central sink (`ID:1`) and 4 room nodes (`ID:2–5`).
- **Room-node behavior:** Samples temperature and people presence every 1 s; drives local LEDs (Red = over-threshold, Yellow = presence, Green = 1 s heartbeat); sends edge-triggered `ALARM` packets when alarms are enabled; sends 60 s `PING` heartbeats; accepts remote `MSG_CFG` updates (threshold & alarm enable/disable).
- **Sink-node behavior:** Tracks up to 16 rooms (`rooms[]`), buffers the last 5 alarms in a circular FIFO, detects packet loss via sequence gaps, provides a serial CLI (`alarms`, `rooms`, `thresh <id|*>`, `alarm <id|*>`, `status`, `clear`, `help`), auto-syncs late-joining rooms with current global defaults, and drives latched Red (packet loss) and Yellow (unread alarm) LEDs.
- **IoT gateway boundary (1–2 sentences):** Following the *6LoWPAN Gateway* model (`IoT` slides), the sink acts as the natural integration point to bridge the WSN to external applications (e.g., Part 1 or a CoAP/MQTT-SN proxy).

---

### Section 2: Node Architecture and Network Architecture (~0.75 pg)
*Maps to `6_NodeArch.pdf`, `7_NetArch.pdf`, and `Intro to Dev. of Embedded Systems`.*

- **Hardware Node Model & Target Choice:**
  - Maps the 5-block WSN node (MCU, 802.15.4 RF transceiver, sensors/actuators, Flash/SRAM, power supply) to real motes (e.g., TelosB/Z1/MoteIST++ with MSP430 + CC2420) vs. our **Cooja motes** target.
  - Direct justification: Cooja motes run host-compiled native code inside Cooja's co-simulation (`DevEmbSys` slide 27), giving fast build/debug cycles and full Contiki network-stack fidelity, at the known cost of no cycle-accurate MSP430 CPU/LPM emulation.
- **Network Topology & WSN Principles:**
  - Heterogeneous 5-node topology: Sink `ID:1` (RPL DAG root), direct 1-hop rooms `ID:2, 3, 4`, and **multi-hop** room `ID:5` routed through `ID:4` (`5 -> 4 -> 1`).
  - Applied principles: distributed self-organization (RPL), **in-network processing** (local threshold/LED decisions instead of streaming raw samples), and **adaptive fidelity** (low-rate 60 s `PING`s vs. immediate event-driven `ALARM`s).
- **Software Modularity:**
  - Embedded single-image build (`DevEmbSys` slide 6: application linked directly with Contiki OS components) organized into 4 decoupled units:
    - `unicast-receiver_our.c` (sink logic + CLI)
    - `unicast-sender_our.c` (room logic + CLI)
    - `protocol.h` / `protocol.c` (packet encoding/decoding abstraction)
    - `sensors_emulated.h` / `sensors_emulated.c` (sensor backend abstraction)
- **Figure 1:** Clean Cooja topology screenshot (or TikZ diagram) showing `ID:1`, 1-hop `ID:2–4`, and multi-hop `5 -> 4 -> 1`, paired with the 4-module SW architecture.

---

### Section 3: Operating System Support and Protothread Design (~0.80 pg)
*Maps to `10_OSSensNode1.pdf`, `11_OSSensNode2.pdf`, and `DevEmbSys`.*

- **Why Contiki & Protothreads (brief, direct — 1 short paragraph):**
  - WSN nodes have tiny RAM (2–16 KB) and no MMU, making per-thread stacks too costly while pure event-driven state machines (TinyOS style) fragment control flow. Contiki's **Protothreads** provide sequential, non-blocking code over a single shared stack with only 2 bytes of state (`lc_t`), cooperative scheduling, and `static` locals preserved across yields.
- **Detailed Breakdown of All 6 Protothreads (`AUTOSTART_PROCESSES`) — Table 1 + concise explanation:**
  - **Sink (`unicast-receiver_our.c`):**
    1. `sink_net_process`: Initializes IPv6/RPL DAG root (`aaaa::/64`), registers `servreg-hack` (Service ID 190) and UDP port 1234, and sleeps waiting for events while the `receiver()` callback processes incoming `PING`/`ALARM` packets (security checks, room registry, sequence-gap loss detection, 5-alarm FIFO, late-joiner `MSG_CFG` sync).
    2. `sink_led_process`: Wakes every 1 s via `etimer` to toggle the Green LED (system liveness).
    3. `sink_console_process`: Blocks on `serial_line_event_message`; parses operator commands, updates room/global defaults, clears latched LEDs, and unicasts `MSG_CFG` packets.
  - **Room (`unicast-sender_our.c`):**
    4. `room_net_process`: Looks up sink via `servreg_hack_lookup(190)`; sends jittered initial `PING` (5–14 s) then 60 s `PING`s via `etimer`; wakes immediately on `alarm_event` (or poll) to drain `pending_alarms[8]`; receives sink-verified `MSG_CFG` in `receiver()` (deduplicated via `last_cfg_seq`).
    5. `room_led_process`: Wakes every 1 s via `etimer` to toggle the Green LED.
    6. `room_sensor_process`: Wakes on 1 s `etimer`, `serial_line_event_message`, or `PROCESS_EVENT_POLL`; reads emulated temperature/presence, updates Red & Yellow LEDs, detects rising-edge alarm transitions, queues alarms, and signals `room_net_process`.
- **IPC, Timers & Embedded Debugging:**
  - Async IPC via `process_alloc_event()` + `process_post()` (`sensor -> net`, with `process_poll()` fallback if queue full) and `process_poll(&room_sensor_process)` from UDP `receiver()` on `MSG_CFG` for instant LED/threshold re-evaluation.
  - Directly addresses embedded debugging challenges (`DevEmbSys` slide 18: hard to observe/control/generate inputs) via room/sink serial CLIs and `"DEBUG: "` prefixes on repetitive logs for Cooja's *Hide DEBUG:* filter.

---

### Section 4: Network Communications and Security (~0.85 pg)
*Maps to `13_SensNetCom.pdf`, `IoT`, and `7_NetArch.pdf`.*

- **Protocol Stack:**
  - **IEEE 802.15.4 PHY/MAC:** 2.4 GHz ISM, 250 kbps, 127 B max frame, CSMA-CA, link-layer ACKs.
  - **6LoWPAN (RFC 4944/6282) + uIPv6 + RPL:** Compresses IPv6/UDP headers for 802.15.4 frames and builds a DODAG rooted at `ID:1` so `ID:5` routes through `ID:4` transparently.
  - **UDP (`simple_udp`, port 1234) + `servreg-hack` (ID 190):** Chosen over TCP (`IoT` slide 20) for minimal header/code/energy overhead; because UDP provides no built-in loss recovery, our application layer adds sequence tracking (`tx_seq`) and `CFG` deduplication (`last_cfg_seq`).
- **Decoupled Application Protocol (`protocol.h/.c`) — Table 2:**
  - Summarizes `MSG_PING`, `MSG_ALARM`, and `MSG_CFG` (direction, trigger, ASCII format, exact byte lengths for **Option A ASCII** vs. **Option B packed binary**).
  - Highlights the clean abstraction (`protocol_encode` / `protocol_decode`) allowing a drop-in swap from Option A to Option B with zero changes to sender/receiver logic.
- **Security Design:**
  - **Implemented (application layer):** Room-ID allowlist (`{2, 3, 4, 5}`), **IPv6 address pinning** per room (rejects spoofed `room_id` packets from a different IPv6 source with `SECURITY WARNING`), and room-side sender verification (`uip_ipaddr_cmp` against sink address from `servreg-hack`) before applying `MSG_CFG`.
  - **Link-layer option analyzed:** Contiki's `noncoresec_driver` (IEEE 802.15.4 AES-128 CCM\* via `project-conf.h`) for full confidentiality, integrity, and replay protection in a production deployment.

---

### Section 5: Sensors and Actuators (~0.40 pg)
*Maps to `Sensors & Actuators (Parts 1 & 2)` and `6_NodeArch.pdf`.*

- **Sensors (Emulated vs. Real Hardware Mapping):**
  - **Temperature:** Emulates a contact/digital temperature sensor system (e.g., NTC thermistor or I²C digital PN-junction IC like TMP100/LM75 that integrates transducer + ADC + serial interface).
  - **People Presence:** Emulates a binary proximity/presence sensor (`0`/`1` output, e.g., PIR or photoelectric detector).
  - **Decoupled Implementation (`sensors_emulated.h/.c`):** Supports `TEMP_MANUAL`, `TEMP_CONSTANT`, and `TEMP_SINE` (fixed-point quarter-wave LUT + linear interpolation — no floating-point or `libm` overhead), providing deterministic repeatability for testing and 1 s response resolution. Real drivers can replace `sensors_emulated.c` without touching `unicast-sender_our.c`.
- **Actuators:**
  - **Optical actuators (LEDs):** Convert electrical signals to visual output via Contiki's `dev/leds.h`:
    - *Room:* Green (1 s heartbeat), Red (`temp > threshold`), Yellow (`presence == 1`).
    - *Sink:* Green (1 s heartbeat), Red (latched packet loss, cleared by `clear`), Yellow (latched unread alarm, cleared by `alarms`).

---

### Section 6: Energy Management and Validation (~0.65 pg)
*Maps to `12_EnergMng.pdf` and `13_SensNetCom.pdf`.*

- **Computation vs. Communication Trade-off:**
  - Transmitting 1 bit costs hundreds–thousands of MCU instructions; our room nodes perform local 1 s threshold checks, LED actuation, and fixed-point sine math locally, transmitting only on **alarm state edges** plus sparse 60 s `PING`s.
- **Payload Comparison — Option A (ASCII) vs. Option B (Binary):**
  - **Direct quantitative comparison:**
    - `MSG_PING`: ~9–11 B (ASCII `PING:2:12`) vs. **4 B** (binary) → ~60% smaller payload.
    - `MSG_ALARM`: ~17–21 B (ASCII `ALARM:2:13:28:1:1`) vs. **7 B** (binary) → ~63% smaller payload.
    - `MSG_CFG`: ~10–13 B (ASCII `CFG:1:25:1`) vs. **5 B** (binary) → ~55% smaller payload.
  - **Engineering takeaway (honest & sharp):** Because $E_{\text{tx}}$ scales with airtime $n/(R \cdot R_{\text{code}})$ plus fixed transceiver startup energy and ~25–35 B of 802.15.4/6LoWPAN/UDP headers, switching to binary Option B reduces total frame airtime by ~15–25% and cuts parsing CPU work. However, in low-traffic WSNs, **reducing transmission frequency** (edge-triggered alarms + 60 s `PING`) and **eliminating idle listening** yield far larger energy gains than payload compression alone.
- **Radio Duty Cycling & MAC Energy (Sleeping Without Missing Signals):**
  - **Current baseline (`nullrdc_driver` on `TARGET=cooja`):** Contiki 3.0 defaults Cooja virtual motes to `nullrdc_driver` (because Cooja motes have a coarse 1 ms tick rather than sub-millisecond hardware `rtimer`s). As a result, PowerTracker shows **Radio ON = 100%** while **TX % and RX % are tiny** — empirically demonstrating that **idle listening** dominates energy consumption when no RDC is active (since RX/idle power $\approx$ TX power).
  - **Proposed low-power solution — Preamble Sampling / LPL (`contikimac_driver`, B-MAC principle):** On real MSP430/CC2420 motes (with 32,768 Hz `rtimer`), switching `NETSTACK_CONF_RDC` to `contikimac_driver` (e.g., 8 Hz periodic CCA wakeups + packet strobing) lets the radio sleep ~95–99% of the time without missing incoming signals or requiring clock synchronization, while balancing wakeup frequency against mode-switching overhead ($E_{\text{saved}} > E_{\text{overhead}}$).
  - **Alternatives briefly noted (not used):**
    - *Synchronized Sleep/Wake Schedules (S-MAC / T-MAC / D-MAC):* Avoids long preambles, but adds time-synchronization overhead, clock-drift sensitivity, and "synchronized islands" complexity in multi-hop topologies.
    - *Wake-Up Radio:* Ultra-low-power secondary receiver waking the main radio on demand — ideal in theory, but requires dedicated extra hardware not present on standard IEEE 802.15.4 motes.
- **Cooja Validation & PowerTracker Results — Table 3:**
  - Concise summary of verified tests from [test_plan.md](file:///c:/Users/MiguelSilva/Documents/Escola-Trabalhos/00_MEEC/3_Sem/01_ATMov/Labs-ATMov/Contiki_Shared/ipv6_ours/test_plan.md) (multi-hop `5 -> 4 -> 1`, 5-alarm FIFO, late-joiner sync, packet-loss Red LED, IPv6 spoofing rejection).
  - **Table 3:** Cooja **PowerTracker** Radio ON / TX / RX % for Sink (`ID:1`), Direct Leaf (`ID:2`), Relay (`ID:4`, higher RX/TX due to forwarding `ID:5`), and Multi-hop Leaf (`ID:5`), noting briefly that Cooja motes accurately measure radio duty cycle while hardware-emulated targets (Z1/Sky) are needed for CPU LPM/DVFS profiling.
- **Conclusion (4–5 lines):** Direct wrap-up of what was built, verified, and possible next steps (binary protocol swap, `noncoresec_driver` AES-128, gateway integration). No citations or bibliography.

---

## 4. Checklist Before Writing the LaTeX Report

- [ ] **Cooja test run:** Execute [test_plan.md](file:///c:/Users/MiguelSilva/Documents/Escola-Trabalhos/00_MEEC/3_Sem/01_ATMov/Labs-ATMov/Contiki_Shared/ipv6_ours/test_plan.md) in InstantContiki and collect:
  - [ ] Cooja Network topology screenshot (`ID:1` sink, `ID:2–4` 1-hop, `ID:5` 2-hop via `ID:4`).
  - [ ] Cooja **PowerTracker** Radio ON / TX / RX % (Test 11) for `ID:1`, `ID:2`, `ID:4`, and `ID:5`.
- [ ] **Group metadata:** Confirm Group number, full student names, and IST IDs.
- [ ] **Final page check:** Compile with `pdflatex` and confirm **exactly 3 or 4 pages** (zero spillover onto page 5).
