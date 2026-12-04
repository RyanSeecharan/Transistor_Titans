# ECNG 3006 — firmware build and commissioning evidence

## A. What has actually been verified
Version 1.0.0; built on 30 November 2026. Compiler checks and deterministic
host tests were executed. No physical MKR Zero, sensor, scope, battery,
external UART or SD card was attached to the build environment. Do not
substitute compile or synthetic test evidence for bench verification.

### Target cross-compilation
PlatformIO Atmel SAM 9.0.0, Arduino MKR Zero, ATSAMD21G18A 48 MHz,
ARM GCC 7.2.1, FreeRTOS_SAMD21 2.3.0 and SD 1.3.0. All built and linked.

| Environment | Status | Flash bytes | Static SRAM bytes (includes RTOS heap) |
|---|---|---:|---:|
| app | SUCCESS | 48,368 | 29,004 |
| test_gpio | SUCCESS | 25,316 | 28,636 |
| test_adc | SUCCESS | 26,384 | 28,636 |
| test_sampling | SUCCESS | 26,404 | 28,636 |
| test_uart | SUCCESS | 25,096 | 28,636 |
| test_sd | SUCCESS | 31,204 | 25,676 |
| test_signal | SUCCESS | 30,508 | 29,004 |

The app uses 18.5% of the 256 KiB flash and 88.5% of the 32 KiB SRAM.
The linker leaves approximately 3.5 KiB between the end of BSS and the top
of SRAM, after alignment, for main/ISR stack and any non-RTOS library
allocations. Static SRAM includes the 20 KiB FreeRTOS heap, so it is not
additional memory. Application task/queue allocations occur at startup;
only running on the target can establish heap and task stack headroom.
DIAG reports this. Vendor CMSIS and linker alignment warnings are expected
from this build; the application compiles without errors. No formal Barr
C compliance or target timing/safety certification has been conducted.

### Native algorithm tests
- Standalone strict C11 GCC tests: **96 assertions passed**.
- PlatformIO native/Unity: **7 of 7 test groups passed**.
- CRC-16 known vector `123456789 → 29B1`.
- Example two-format record CRC 888F verified using both C and
  independent Python library implementation. Corrupting 120.0 to 121.0
  produced CRC mismatch (expected 8BFA). Cross-format comparison passed.
- UTC, leap year, invalid data, configuration bounds, polarity/calibration
  settings, alarms including both low/high branches, lockout and FSM guards.

Results below are **software-injected ideal 200 Hz synthetic samples**,
not analogue board readings. The expected constant pNN50 is zero.
Each test ran 70 s simulated time; observations are final values.

| Reference BPM | Measured BPM | Absolute error BPM | pNN50 |
|---:|---:|---:|---:|
| 30 | 30.0 | 0.0 | 0.0% |
| 40 | 40.0 | 0.0 | 0.0% |
| 60 | 60.0 | 0.0 | 0.0% |
| 120 | 120.0 | 0.0 | 0.0% |
| 180 | 180.2 | 0.2 | 0.0% |
| 220 | 219.8 | 0.2 | 0.0% |

Alternating synthetic pulse intervals of 1000/1060 ms produced 58.6 BPM
and 98.2% pNN50 (56 qualifying differences / 57 accepted intervals).
The 50 ms equality case produced zero qualifying differences. Invalid DC
and rejected/gapped intervals were also tested. Native accuracy is not
wearable accuracy: the synthetic timing, signal shape, sample stream and
contact conditions are controlled. These tests do not calibrate the ADC,
estimate athlete-specific error or validate medical applicability.

Raw evidence: host_test_output.txt, platformio_native_output.txt,
platformio_build_output.txt.

## B. Q1–Q8 acceptance test plan and traceability

All target tests below are **PENDING** until Ryan/Messiah/Joel record
real observations. Engineering screening targets may be revised using
actual instrument uncertainty and requirements. Use synthetic inputs
for alarm and rapid-rate tests, never induce those conditions in a person.

| ID | Implemented firmware | Bench acceptance procedure | Proposed pass criterion / evidence |
|---|---|---|---|
| Q1 | ADC 12-bit, raw stats/calibration; RTC, DAC and timing diagnostics | A1/A3 isolated, three or more DMM-measured DC test voltages. OWON generator/scope at 0.5, 1, 2, 3, 3.67 Hz (30, 60, 120, 180, 220 BPM). Scope A5/A6. | Record slope/residual per channel. Proposed pulse error <=3 BPM for stable known-frequency input; record actual uncertainty. 5 ms trigger period ±1%, no missed pairs, A6 pair duration <5 ms; measure actual resolution separately. |
| Q2 | 1 s live reports, configurable timestamped CSV and JSON Lines, source/device ID and record sequence | Use app SET FORMAT BOTH, interval 1, COUNT 90, verified TIME, START, run >90 s, STOP, BUSY=0, copy SD files | 90 complete records each, matching CRC/canonical payloads, timestamps increase by 1 s. Invalid startup values retained as NA/null rather than false measurements. |
| Q3 | QF_PNN_WARM, 60 s rolling pNN50, strict >50ms and accepted count denominator | test_signal RATE 60 then PATTERN, each GO, capture after 65–70 s. Scope loopback. Confirm with known interval series independently. | Constant pulse pNN50 ~0%; alternating 1.000/1.060 s ~98%; proposed <=5 pp error on controlled good waveform. Confirm insufficient/invalid input does not yield valid number. |
| Q4 | SERCOM5 UART, CRC16, DIP/device/session/sequence, local salted password verifier | Test login rejection, three wrong passwords and 30s lock; login then inspect LIVE; compare session CRC with SD file; change one digit in copied record and verify rejection | No protected output while locked; valid CRC and identity match; corrupted copy fails check. Password and real data are not plaintext-public repository material. Physical access/unencrypted links remain limitations. |
| Q5 | Configurable range ± error margin, persistence, hysteresis, PWM piezo, silence | With synthetic verified input and SET PROFILE DEMO, use 60 BPM (normal), change to >183 BPM (e.g. 190), hold for settled average + 3 reports; change to <=178. After pNN valid, constant-rate ~0% trips lower limit; alternating sequence tests upper limit with known waveform if equipment supports it. Test SILENCE and new alarm. | Audible high/low rate and pNN alarms after three valid outside-margin measurements, correct distinct patterns; clear with hysteresis. Do NOT use these demo limits to advise athletes. Record exact transition times, scope buzzer if needed. |
| Q6 | Independent battery, idle sensor/ADC off, WFI, per-record flush/readback, alternating CRC config | Measure total current at battery in IDLE and ACTIVE; STOP, wait BUSY=0, power-cycle normally. Verify data CRC/config. Optional controlled idle interruption during config SAVE on separate backed-up test card. | Idle consumption lower, no corrupted completed records after clean shutdown; quantify any loss or corruption with controlled power interruption. No arbitrary FAT power-loss immunity claim. |
| Q7 | Authenticated idle LIST/DUMP; CRC-gated retrieval | STOP, wait BUSY=0, LIST, DUMP each file; verify copied record CRC; try retrieval after LOGOUT and invalid filename | Correct names and file contents, valid/invalid count, locked or invalid request rejected. |
| Q8 | CONFIG settings, interval/count/format, versioned saved config | e.g. SET INTERVAL 5, COUNT 3, FORMAT CSV; SAVE, reset and recheck config; START then wait 15+ s; STOP/DUMP. Repeat JSON/BOTH. Invalid interval 0 and backwards ranges rejected. | Three records at sequences 5,10,15; only specified formats generated; live reporting independent of count/interval; saved config restored and invalid entry rejected. |

### How to obtain independent bench input
For analogue injection, disconnect TP6 from A1, and disconnect TP4 from A3
if driving A3 separately. Use common GND and no person attached. Apply a
scope-verified sine/triangle waveform around 1.4 V DC offset, ~0.4 Vpp,
within 0–3.3 V on A1. A3 needs a verified, safe in-range DC level for app
quality (e.g. 1.5 V). Never connect two driven outputs together, and never
drive an unpowered board input; if uncertain use the test_signal DAC
environment first. Diagnostic mode synthesises A3 quality only for the
loopback test. In app it is physically acquired. A generator is an
electrical/timing reference only; it cannot validate performance on
actual moving athletes. For optical readings without reference monitor,
label as feasibility observations, not quantitative validation.

### Q5 explicit bench example
In CONFIG while idle, `SET PROFILE DEMO`, `SET HRLIMIT 40 150`,
`SET HRERROR 3`, `SET PNNLIMIT 10 80`, `SET PNNERROR 5`. EXIT; START.
For a stable 160 BPM synthetic signal (2.6667 Hz), exceed high threshold
150 + 3 = 153 BPM. Allow the rolling BPM mean to settle, then three reports;
two pulses of buzzer per second. Reduction to 145 BPM is below the 148 BPM
clear threshold. A constant-rate valid pNN50 of zero is below 10 - 5 = 5%
and after three valid reports should produce three-beep pattern, unless
the HR alarm takes precedence. Silence mutes the audible output but not
the visual flag or record. Test new limit activation after mute. STOP,
CONFIG, SET PROFILE OFF, SAVE, wait BUSY=0, EXIT when done.

## C. Fill-in bench log for actual result evidence

| Date/time (local) | Tester | Test ID | Input/reference & instrument | Actual value/output | Error / uncertainty | Pass/fail | Photo/capture/file |
|---|---|---|---|---|---|---|---|
| | | | | | | | |

| Measurement | IDLE | ACTIVE | Peak during SD write | Notes |
|---|---:|---:|---:|---|
| Battery voltage (V) | | | | |
| Battery current (mA) | | | | |
| VIN TP2 (V) | | | | |
| Pulse trigger period (ms) | N/A | | | |
| ADC pair busy time (µs) | N/A | | | |
| Sample drops / UART errors | | | | |
| RTOS min free heap (bytes) | | | | |
| Min stack per task (words) | | | | |

Screenshot the actual waveform and serial results with test ID; record
scope probe settings, generator frequency/amplitude and supply voltage.
For ADC use uncertainty of DMM, generator and reference as appropriate;
the nominal 806 µV/count is not the calibrated absolute error.

## D. Remaining wiki requirements (outside firmware compilation)
Use case and justification, power budget spreadsheet with actual measured
state currents/duty cycle, professional/ethical analysis (privacy, exercise
safety, false alarms, no clinical validation, electrical risk), functional
requirements traceability and circuit values, task design/shared-resource
justification, two performance-analysis methods (see ARCHITECTURE), unit
and integration evidence, dated individual log and critical conclusion.
Do not invent individual contributions or verification results.

### Project source references used
- ECNG3006 Group Project — Submission and Feedback, Q1–Q8 and marking rubric.
- ECNG3006 Group Project Description and Group Project Scenario Selection.
- FreeRTOS Library Inclusion (BriscoeTech port), supplied FreeRTOS reference
  manual (older kernel documentation; actual package checked).
- Arduino MKR Zero schematic and pinout; SAM D21/DA1 family datasheet
  DS40001882G (ADC, TC, RTC, SERCOM, PORT, interrupt controller).
- Barr Group Embedded C Coding Standard (2018 edition).
- Project IR-only pulse circuit, bench testing and calibration notes,
  subsystem/unit test document and prior group guides; revised Rev C pin map.
