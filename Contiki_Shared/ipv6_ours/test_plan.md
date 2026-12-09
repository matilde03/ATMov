# Test Plan — Monitoring and Alarm System (Contiki / Cooja)

Use this checklist in Cooja (`simple-udp-rpl_ours/project_2_sim1.csc`) to verify every requirement and update the **Tested** column in `info_readme.md`.

### Setup Before Testing
* **Motes:**
  * `ID:1` — `sink-node` (`unicast-receiver_our.c`)
  * `ID:2`, `ID:3`, `ID:4` — `room-node` (`unicast-sender_our.c`) inside `ID:1`'s radio range
  * `ID:5` — `room-node` (`unicast-sender_our.c`) placed **outside** `ID:1`'s direct range, but **inside** `ID:4`'s range (tests multi-hop RPL: `5 -> 4 -> 1`)
* **Windows to keep open:**
  * **Network** (with **View $\rightarrow$ LEDs** and **Radio traffic** enabled)
  * **Serial port** for `ID:1` (`sink-node`) and at least one room (`ID:2` or `ID:5`)
  * **TimeLine** (shows LEDs over time)

---

## Test Cases

### [ X ] Test 1 — Boot & Activity LEDs (Green LED)
* **What to do:**
  1. Recompile both mote types and click **Start** in Simulation control.
  2. Observe the **Network** window (LEDs) and **TimeLine** for 5–10 seconds.
  3. Check the **Serial port** of `ID:1` and `ID:2`.
* **Expected result:**
  * **Green LED** toggles every **1 second** on `ID:1` (`sink-node`) and on every `room-node` (`ID:2..5`).
  * `ID:1` prints `Sink console ready. Type 'help' for commands.`
  * `ID:2..5` print `Room console ready. Type 'help' for commands.`


---

### [ X ] Test 2 — Faster Initial `PING`, Room Registry, Multi-Hop RPL & `DEBUG:` Filter
* **What to do:**
  1. Wait ~15–20 seconds after boot for all rooms to discover `SERVICE_ID 190` and send their first `PING`.
  2. On `ID:1`'s Serial port, run `help`, `rooms`, and `status *`.
  3. Toggle the **Hide DEBUG:** checkbox in `ID:1`'s Serial port.
* **Expected result:**
  * All 4 rooms (`2, 3, 4, 5`) appear in `rooms` and `status *`—including multi-hop `ID:5` (with a red RPL arrow `5 -> 4 -> 1` in Network view).
  * Each room shows `thresh=25 C, alarms=ON, lost=0`.
  * Checking **Hide DEBUG:** hides `DEBUG: PING from room ...` lines while keeping `rooms` and `status *` outputs visible.

---

### [ X ] Test 3 — Room Local Sensors, LEDs & Serial Console
* **What to do (on `ID:2`'s Serial port):**
  1. Run `help` and `status`.
  2. Run `temp 30` (or `30`), wait 2 s, then run `constant 20`.
  3. Run `presence 1`, wait 2 s, then run `presence 0`.
  4. Run `sin 25 8 20` and watch for ~20 s; toggle **Hide DEBUG:** on `ID:2`.
  5. Test invalid commands: `temp 999`, `presence 2`, `unknown`.
  6. Reset `ID:2` back to `constant 20` and `presence 0`.
* **Expected result:**
  * Initial `status` shows `temp=20 C, mode=constant, threshold=25 C, presence=0, alarms=ON`.
  * `temp 30` turns `ID:2`'s **Red LED ON**; `constant 20` turns it **OFF**.
  * `presence 1` turns `ID:2`'s **Yellow LED ON**; `presence 0` turns it **OFF**.
  * `sin 25 8 20` oscillates temperature between ~17 °C and ~33 °C, automatically toggling the **Red LED** above/below 25 °C; periodic sine prints start with `DEBUG:` and disappear when **Hide DEBUG:** is checked.
  * Invalid commands print `Invalid command. Type 'help'.` without crashing or changing state.

---

### [ X ] Test 4 — Alarm Reporting & Edge Triggering
* **What to do:**
  1. On `ID:2`, run `temp 30` and wait 5 seconds without changing anything.
  2. While `ID:2` is still at 30 °C, run `presence 1`.
  3. Run `constant 20` and `presence 0`.
* **Expected result:**
  * On `temp 30`: `ID:2` prints `Sending ALARM (seq ...)`, `ID:1` prints `ALARM from room 2 (seq ...): temp=30 C, high_temp=1, presence=0`, and `ID:1`'s **Yellow LED turns ON**.
  * During the 5-second wait: **no repeated alarms** are sent (edge-triggered on `0 -> 1` only).
  * On `presence 1`: a new `ALARM` is sent with `temp=30 C, high_temp=1, presence=1`.

---

### [ X ] Test 5 — Last 5 Notifications Buffer (FIFO) & `alarms` Command
* **What to do:**
  1. Trigger **6 or more** distinct alarms (e.g., alternate `temp 30` / `temp 20` or `presence 1` / `presence 0` across `ID:2`, `ID:3`, `ID:4`).
  2. Verify `ID:1`'s **Yellow LED** is ON.
  3. On `ID:1`, run `status *` and then `alarms`.
* **Expected result:**
  * `status *` reports `stored_alarms=5/5`.
  * `alarms` prints exactly the **5 most recent alarms** (`#1` oldest $\rightarrow$ `#5` newest), with the earliest alarm(s) overwritten.
  * Running `alarms` turns `ID:1`'s **Yellow LED OFF**.

---

### [ ] Test 6 — Remote Configuration (`thresh` & `alarm` for Single Room and `*`)
* **What to do:**
  1. On `ID:2`, run `temp 30` (Red LED ON).
  2. On `ID:1`, run `thresh 2 35`.
  3. On `ID:1`, run `status 2` and `status *`.
  4. On `ID:1`, run `alarm * off`.
  5. On `ID:2`, run `temp 40` and `presence 1`.
  6. On `ID:1`, run `alarm 2 on` and `thresh * 25`.
  7. Test invalid inputs on `ID:1`: `thresh 2`, `thresh 99 25`, `alarm * maybe`, `status`.
* **Expected result:**
  * `thresh 2 35`: `ID:1` prints `Sending CFG ...` (without `DEBUG:`), `ID:2` prints `CFG received ...: threshold=35, alarms_enabled=1`, and `ID:2`'s **Red LED turns OFF immediately** (via `process_poll`). Only Room 2 has `thresh=35 C`.
  * `alarm * off`: all registered rooms receive `CFG` with `alarms_enabled=0`.
  * When `ID:2` triggers `temp 40` and `presence 1` while alarms are OFF: `ID:2`'s **Red and Yellow LEDs still turn ON locally**, but **no `ALARM` packet** is sent to `ID:1`.
  * `alarm 2 on` and `thresh * 25`: rooms update and resume reporting alarms.
  * Invalid inputs print clean `Usage: ...` or `Room 99 not registered.` messages.

---

### [ ] Test 7 — Late-Joiner Auto-Sync
* **What to do:**
  1. Click **Reload** in Simulation control, then **Start**.
  2. Immediately (within the first 5 seconds, before any room registers), run on `ID:1`:
     * `thresh * 30`
     * `alarm * off`
  3. Wait ~15 seconds for rooms `2..5` to send their first `PING`.
  4. Run `status *` on `ID:1` and `status` on `ID:2`.
* **Expected result:**
  * Initially `ID:1` prints `Default threshold set to 30 C (no rooms registered yet).` and `Default alarms set OFF (no rooms registered yet).`
  * As each room sends `PING (seq 1)`, `ID:1` automatically sends `Sending CFG ... thresh=30 C, alarms=OFF`.
  * Both `ID:1` (`status *`) and `ID:2` (`status`) show `threshold=30 C` and `alarms=OFF`.

---

### [ ] Test 8 — Packet-Loss Detection, Latched Red LED & `clear`
* **What to do:**
  1. In the **Network** window, drag `ID:2` far outside radio range of all other motes.
  2. On `ID:2`, trigger 2 alarms (`temp 30`, then `presence 1`) so its `tx_seq` increments while disconnected.
  3. Drag `ID:2` back inside `ID:1`'s radio range and trigger another alarm (`temp 20`, then `temp 30`).
  4. Check `ID:1`'s Serial port, LEDs, and run `rooms`.
  5. Run `clear` on `ID:1`, then run `rooms` again.
* **Expected result:**
  * When `ID:2` reconnects and sends the next packet, `ID:1` prints `Packet loss detected from room 2: expected seq ..., got ... (lost ...)`.
  * `ID:1`'s **Red LED latches ON** and stays ON.
  * `rooms` shows `lost > 0` for Room 2 and `Total lost packets: ...`.
  * Running `clear` resets all lost counters to `0` and turns `ID:1`'s **Red LED OFF**.

---

### [ ] Test 9 — Basic Security: Unauthorized Room Rejection (`allowed_room_ids`)
* **What to do:**
  1. Add a temporary mote `ID:6` using the `room-node` mote type (`unicast-sender_our.c`) inside `ID:1`'s radio range.
  2. Wait ~15 s for `ID:6` to send `PING`, and also trigger `temp 30` on `ID:6`.
  3. Run `rooms` and `alarms` on `ID:1`.
  4. Remove `ID:6` after testing (or add `6` to `allowed_room_ids[]` if you want to keep it).
* **Expected result:**
  * `ID:1` prints `PING rejected: unauthorized room 6 [aaaa::206:6:6:6]` and `ALARM rejected: unauthorized room 6 [aaaa::206:6:6:6]`.
  * Room `6` does **not** appear in `rooms`, is **not** added to `alarms`, and does **not** turn on `ID:1`'s Yellow or Red LED.

---

### [ ] Test 10 — Basic Security: IPv6 Binding & Sink-Only `CFG` *(Optional Demo Verification)*
* **Room-ID spoofing check (Sink):** If a mote with a different IPv6 address sends a packet claiming an already-registered `room_id` (e.g. `2`), `ID:1` prints `SECURITY WARNING: ... claiming room 2 rejected from unexpected address [...], expected [...]` and does not overwrite Room 2's address.
* **Sink-only `CFG` check (Room):** If any non-sink IPv6 address sends a `CFG:...` packet to a room, the room prints `CFG rejected: unknown or unauthorized sender` and ignores it.

---

### [ ] Test 11 — Energy Management Data Collection *(for the Report)*
* **What to do:**
  1. Open **Tools $\rightarrow$ PowerTracker** (or **Mote Radio Duty Cycle**).
  2. Wait ~1 minute for RPL to stabilize, then click **Reset**.
  3. Run the simulation for **5–10 minutes** (mostly idle + a few alarm/config tests).
* **Expected result:**
  * Record the per-mote and average **Radio ON (%)**, **Radio TX (%)**, and **Radio RX (%)** for the **Energy Management** section of your report.
