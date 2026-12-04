# Firmware design reference — ECNG 3006

## Hybrid execution model
The application uses a pre-emptive fixed-priority FreeRTOS scheduler and a
session FSM. The SAMD21 TC3 timer generates ADC sampling at precisely the
configured count rate without software polling. UART and ADC use interrupts.
The Arduino core supplies startup, clock configuration and an SD/SPI
interface; user-written application/peripheral code accesses registers
through SAMD21 CMSIS headers. C++ is limited to the minimal framework entry
point and SD bridge (per the course allowance for SD/SPI/Wire). FreeRTOS and
Arduino dependencies are third-party code.

| Task | Priority | Release and deadline objective | Stack (words) | Owned resource |
|---|---:|---|---:|---|
| Signal processing | 4 | ADC pair arrival; process before next 5 ms pair; result every 1 s | 384 | Filter, beat detector, HRV history |
| Session manager | 3 | 20 ms periodic; button debounce 40 ms | 512 | FSM, config, UTC baseline, record sequence |
| Alarm manager | 3 | 50 ms periodic; consumes new 1 s measurement only | 256 | LED outputs, piezo, mute/persistence |
| UART task | 2 | 5 ms periodic, interrupt-backed RX/TX; bounded output | 448 | UART command parser and local access gate |
| Storage | 1 | Event-driven, one owner; finish average write < storage interval | 768 | SPI1/SD/FAT/config |
| Kernel idle | 0 | When no tasks runnable | 150 | WFI through idle hook |

The ISR posts a complete 16-byte sample pair (generation, sequence, RTC tick,
AC and DC) to a 256-entry queue. The processing task blocks on that queue.
A timeout prevents indefinite waits when stopped. Session, measurement and
alarm snapshots are copied inside brief critical sections; no lengthy file,
formatting or UART operations are performed in a shared-data critical section.
Session does not make SD calls; it queues RECORD, OPEN, SAVE, LIST, DUMP and
receives acknowledgements. Storage is exclusively responsible for SD access.
The alarm task owns physical output state independently of UART/SD. UART
owns the physical TX stream. Bounded queues report overflow; no silent
sample overwrite. DIAG reports heap, stack low water marks and drop counters.
No application software timer is needed. Tick = 1 ms, RTC = 1024 Hz (external
32.768 kHz oscillator as configured by board core, divided by 32).
The FreeRTOS_SAMD21 release 2.3.0 includes kernel 10.2.1, a distinct version
number from the library package and from the supplied reference manual.

### State / precedence diagram
```text
RESET → IDLE (sensor off, card mount/config recovery, UART)
IDLE --CONFIG [authenticated, storage idle]--> CONFIGURATION
CONFIGURATION --SET/SAVE--> CONFIGURATION
CONFIGURATION --EXIT [storage idle]--> IDLE
IDLE --START/D6 [auth, time, card ready, storage idle]--> OPEN pending
OPEN success [still authorized] --> ACTIVE
OPEN failure / cancellation --> IDLE
ACTIVE --STOP/D6--> IDLE (stop optical sampling; drain queued writes)
IDLE busy --last storage acknowledgment--> IDLE ready for next command
```
OPEN and drain are interlocks, not additional operating states. On write
failure, stop logging and mark FAULT, keep live acquisition until STOP; new
session requires reset/recovery of the card. The requested storage count
terminates logging, not live measurement. When an SD operation or startup
allocation fails, do not display a fabricated valid reading. Allocation/stack
failure hooks stop optical drive and piezo, show solid red and halt.

### Acquisition calculations
- TC3 count frequency = 48 MHz / 64 = 750 kHz. CC0 = 750000/200 - 1 =
  3749; sampling period 5 ms and A5 = 100 Hz square wave.
- ADC uses INTVCC1 (VDDANA/2), gain DIV2, 12 bits, GCLK0 / 32 =
  1.5 MHz. SAMPCTRL = 15. On each pair: select A1, discard conversion, retain
  A1, select A3, discard conversion, retain A3. A6 high during the chain.
  Discarding reduces carryover with relatively high source impedance. Actual
  settling and conversion latency must be measured.
- PWM TC4 match PWM, prescaler 16, 3 MHz timer clock:
  CC0=749, CC1=375 at 4 kHz (nominal 50%).
- UART SERCOM5 internal clock 48 MHz, 16× fractional arithmetic baud value
  round(65536 * (1 - 16 * 115200/48000000)) = 63019. 115200 8N1.
- DIP identity is read at START and remains constant until next session.

### Signal calculations
The single IR channel uses the analogue bandpass/gain plus ADC, a five-sample
moving average (25 ms), baseline tracking and an adaptive half-envelope peak
detector. The polarity and quality thresholds are configurable. Baseline and
envelope update continuously; initial three seconds are excluded. A3 DC
gates contact; rail margins, amplitude, sequence gaps, overlong/short IBI,
stale beats and interval outlier rejection prevent many bad estimates.
The 250 ms refractory interval prevents most duplicate peaks. Valid IBI
range 270–2005 ms (covers approximately 30–220 BPM); compare successive
IBIs with median up to 7 intervals and reject >30% outliers. Do not bridge
a rejected/gapped sequence.

Moving-average-filtered maxima are timestamped. The pulse rate is
`BPM = 60000 / mean(last up to 5 accepted IBI_ms)`, only after at least
3 intervals. pNN50 proxy uses accepted intervals within rolling 60 seconds
and counts only adjacent valid pairs within the same uninterrupted chain where
abs(IBI[i] - IBI[i-1]) > 50 ms:
`pNN50 = 100 * qualifying_pairs / number_of_accepted_intervals`.
The denominator is the total accepted NN-proxy interval count (N), not N-1;
for example 56 qualifying differences / 57 intervals = 98.2%. A 50 ms
difference is not counted. Minimum history 20 accepted intervals, >=80% temporal coverage.
Use of pulse intervals instead of ECG NN intervals is a limitation. Motion
artefacts and ectopy cannot be reliably discriminated; not clinical HRV.
Values stored as integer tenths, formatted in decimal, NA/null if invalid.

### Alarm and user output
Default bench example limits 40–180 BPM, 10–80% pNN50; error margins
3 BPM, 5 percentage points; three consecutive new valid reports, hysteresis
2 BPM/2 pp and 3 reports to clear. The example profile is disabled on a
clean install; enable explicitly with SET PROFILE DEMO for synthetic bench
testing; save only if appropriate. Yellow steady = waiting/invalid,
yellow flashing = uncertainty/HRV settling, green = valid pulse (yellow may
indicate HRV warmup), red = limit, flashing red = fault. High/low pulse
alarm 2 beeps/s; pNN limit 3 beeps/s; storage fault one 500 ms burst every
3 s. Mute 60 s; new limit cancels mute. The output is not a medical alert.

### Integrity and format
CSV and JSON Lines use the same nine canonical fields:

`device,session,sequence,utc,elapsed_ms,bpm,pnn50,flags,alarm`

CRC-16/CCITT-FALSE: polynomial 0x1021, initial 0xFFFF, no reflection/final XOR.
CRC computed over comma-separated canonical ASCII with 1 decimal place and
NA for invalid readings (JSON null maps to NA); appended in uppercase hex.
Example 123456789 CRC = 29B1. Source traceability is device DIP ID/session/
sequence/time, not cryptographic identity. Raw file contents are plaintext.
Sequence increments per second report; intentional log gaps occur with
storage interval >1 s. Output CRC verifies accidental corruption, not
authenticity.

Quality bits:
| Hex | Meaning |
|---|---|
| 0001 | Settling/acquiring |
| 0002 | DC detector level invalid |
| 0004 | Weak AC amplitude |
| 0008 | AC clipping/out of calibrated bounds |
| 0010 | Sample/report gap |
| 0020 | Stale pulse |
| 0040 | pNN50 insufficient history |
| 0080 | Time unset (reserved; START requires time) |
| 0100 | SD failure |
| 0200 | Artifact rejection |
| 0400 | Requested log count reached |
Alarm bits: 01 low BPM, 02 high BPM, 04 low pNN50, 08 high pNN50,
10 near margin, 20 system fault. Codes are bitwise OR (CSV integers).

### Power and fault tolerance
Optical transmitter and detector supply are switched off, TC3 and ADC
disabled and piezo disabled when inactive. Kernel idle calls WFI.
RTC, UART, board regulator, TL084 analogue power and SD remain powered.
Measure current separately in ACTIVE and IDLE; no claim of full power gating
or 24-hour endurance. An append is flushed/closed then read back. A CRC
is checked independently on retrieval; two configuration generations
provide fallback if one corrupt. Both record formats can be partially
committed if power is removed mid-write. FAT metadata/controller cache
is outside firmware control: sudden-power loss immunity is NOT guaranteed.
Never remove power in BUSY during normal operation; power-failure testing on
a spare backed-up card is required to quantify Q6.

### Performance analysis methods for wiki
1. Utilisation estimate: measure WCET (scope or temporary instrumentation)
   per periodic task and use U=sum(C_i/T_i) for periodic tasks; include
   sample-trigger/ADC interrupt and a separate SD/UART workload bound.
   Reserve margin for a worst-case SD stall. Do not treat average CPU
   load or the utilisation approximation as a complete schedulability
   guarantee. Priorities follow deadline urgency, not strict rate monotonic.
2. Precedence/timing: measure A5 edge -> A6 low (sample acquisition),
   processing completion vs next edge, measurement publication -> alarm ->
   record queue -> SD acknowledgement. Plot a 1 s timeline with 200 sample
   triggers, 50 session polls, 20 alarm polls, UART service and SD writes.
   Check missed sequences, queue depth and HIGH WATER in DIAG under load.
   A5/A6 expose hardware acquisition timing, not total processing WCET.

## File map and separation
- include/app_config.h and board_config.h: central constants and pin map.
- include/app_types.h: shared typed values and flags; runtime.h: RTOS messages.
- src/drivers: gpio.c, clock.c (RTC and IRQ routing), acquisition.c
  (TC3 and ADC), pwm.c (TC4 and DAC), uart.c (SERCOM5).
- src/app: signal_processing.c, metrics.c, alarm.c, settings.c, auth.c,
  crc16.c, records.c are pure C logic; session_policy.c pure C FSM guards;
  rtos_app.c creates tasks and coordinates snapshots; session.c owns FSM;
  communications.c owns parser and authentication; storage.c owns card
  requests; diagnostics.c provides six independent build environments.
- src/app_entry.cpp (bootstrap) and interfaces/sd_bridge.cpp (permitted
  SD/SPI C++ wrapper) isolate the Arduino API.
- test/test_native/test_main.c: deterministic C tests for algorithm and
  guards. tools/configure_rtos.py: reproducible exact-version port config.
- tools/run_native_tests.py, verify_crc.py, set_password.py: independent
  host tests/retrieval checks/credential provisioning.

Coding style: fixed-width types, scoped file-static ownership, explicit
units and suffixes, named configuration defines, braced control flow,
4-space Allman formatting, no Arduino GPIO, ADC, Serial or delay API in
project-owned application logic. Barr C:2018 is the reference; a full
formal rule-by-rule compliance audit (including third-party code) has not
been performed.
