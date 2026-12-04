# Transistor Titans — ECNG 3006
## IR pulse rate and pulse-interval variability monitor · Firmware v1.0.0

Ryan, Messiah and Joel | Arduino MKR Zero (ATSAMD21G18A) | PlatformIO |
FreeRTOS_SAMD21 **library release 2.3.0** (kernel V10.2.1)

This is a research/teaching prototype for the selected athlete scenario. It measures
peripheral pulse rate and estimates pNN50 from optical pulse intervals; it does not
measure SpO₂ or provide a clinically validated HRV measurement. Motion, poor
contact, illumination and pulse-transit differences can affect readings. Do not use
it to make exercise safety or medical decisions.

## 1. Open and build (Windows / VS Code)

1. Extract the ZIP. In VS Code, choose **File > Open Folder** and select
   `Transistor_Titans` (the folder directly containing `platformio.ini`).
2. Install the PlatformIO IDE extension if not installed. Let it download the
   pinned Arduino SAMD platform and libraries on first build. Internet access is
   needed for dependency installation. Use the PlatformIO terminal.
3. Build the normal application: `pio run -e app` (or Project Tasks → app → Build).
   The pre-build Python script configures the pinned FreeRTOS package in the
   automatically generated `.pio/libdeps` directory. Do not edit vendor sources
   manually. It sets 20 KiB RTOS heap, 2 implemented priority bits, disables
   unused software timers/runtime statistics, and allows local fault hooks.
4. To upload a diagnostic, select its named environment in Project Tasks and
   click **Upload**, or use `pio run -e test_uart -t upload`.
   For the full programme use `pio run -e app -t upload`.
5. For programming via the MKR USB connector, disconnect the battery/VIN
   supply, sensor input and any externally driven pins first. Use the USB only
   for programming; disconnect it afterward. If upload cannot find the board,
   double-press RESET to enter its bootloader, check Device Manager/the new
   COM port, and retry. Do not use the Arduino IDE Serial Monitor for runtime
   measurements.

## 2. Rev C hardware pin contract — verify before powering up

Use the agreed LM317T independent supply and QED223, QSD124, TL084IN single IR
analogue front end. Match the circuit diagram, not the old C++ repository.

| MKR Zero pin | Function | Firmware peripheral |
|---|---|---|
| VIN, GND | Regulated LM317T TP2, common GND | External 5.0–5.5 V under load |
| A1 / PB02 | TP6 AC pulse | ADC AIN10 |
| A3 / PA04 | TP4 detector DC | ADC AIN4 |
| D2 / PA10 | IR emitter via 330 Ω | Active-high GPIO |
| D4 / PB10 | Detector collector supply | Active-high GPIO |
| D0 / PA22 | Yellow LED | Active-high GPIO |
| D1 / PA23 | Passive piezo via series resistor | TC4 WO1, default 4 kHz |
| D3 / PA11 | Red LED | Active-high GPIO |
| D5 / PB11 | Green LED | Active-high GPIO |
| D6 / PA20 | Start/stop switch to GND | Internal pull-up, active LOW |
| D7 / PA21 | Silence switch to GND | Internal pull-up, active LOW |
| D8,D9,D10,D11 | Device ID bit 0,1,2,3 switches to GND | Internal pull-ups; closed=1 |
| D13 / PB23 | Receive from adapter TX | SERCOM5 PAD3 |
| D14 / PB22 | Transmit to adapter RX | SERCOM5 PAD2 |
| A5 / PA06 | Sample trigger scope point | 100 Hz square wave (200 edges/s) |
| A6 / PA07 | ADC pair-busy scope point | High during conversion sequence |
| A0 / PA02 | DAC for diagnostic only | Normally disconnected |
| Onboard microSD | FAT16/FAT32 storage (FAT32 recommended) | SPI1, SERCOM4 |

### Electrical safety and commissioning
- With the MCU disconnected, verify TP1 (battery after 1N4007 forward drop), TP2 5.0–5.5 V under load, ground continuity, TP3 approximately
  TP1/2, and polarity of each supply/capacitor. Use a fresh 9 V battery. LM317
  regulation depends on dropout headroom and actual current.
- Verify TP4, TP6 across all expected lighting/contact conditions. **No MKR
  input above 3.3 V or below GND; aim for TP6 <= 2.4 V**. The TL084 is not
  rail-to-rail. Check it actually operates within its supply/common-mode range.
  Do not increase gain blindly. Confirm IR and detector GPIO current <=7 mA
  per pin and valid total port current.
- Use the function generator, multimeter, oscilloscope and DAC tests with
  **no person connected**. Never connect powered analogue output to an
  unpowered MKR input. Disconnect TP6 before applying a generator or DAC to A1.
- For ordinary operation, unplug the MKR USB connector. CH340/other UART
  adapter must use **3.3 V logic** (verify TX idle voltage), D14 TX → adapter
  RX, D13 RX ← adapter TX, GND ↔ GND, **VCC unconnected**. Some adapter
  jumpers change only the power pin, not the TX logic voltage; measure first.
  Power the MKR before connecting UART TX, disconnect UART before power-off.
- During any human demonstration, use a battery-powered, insulated optical
  head; disconnect bench instruments and mains-connected equipment, including
  a laptop charger. Prefer stand-alone battery logging and later retrieval.
  This circuit has not been tested as an electrically isolated medical device.
- Back up the card before testing. Use a FAT32 card (not exFAT). Insert while
  powered off. Do not remove the card until STOP has completed and power is off.

### PuTTY
Select Serial, the **USB-to-UART adapter COM port** (not the MKR USB port),
115200 baud, 8 data bits, 1 stop bit, no parity, flow control **None**.
Do not echo passwords or record a login command in a public log. Device command
input is uppercase and newline-terminated; input characters are not echoed.
Local line editing/echo may be enabled for bench commands only. Opening PuTTY
after startup may miss the banner; type `HELP` or `STATUS`.

## 3. Minimal independent tests (in this order)

| Environment | Procedure | Expected evidence |
|---|---|---|
| `test_uart` | Upload, run on battery, open PuTTY, type `GO`, then `STATUS` | Heartbeat once per second; command response and 0 RX errors |
| `test_gpio` | Type `GO`. Stages 0–5 each last 2 s: red, yellow, green, optical power, piezo, all off. Toggle buttons/DIP switches; `STOP` | Correct outputs; active-low switch statuses; ID 0–15; piezo audible at 4 kHz |
| `test_adc` | `GO`: 1 s batches of AC/DC avg/min/max. For calibration disconnect front end and apply measured safe 0–3.3 V levels to each channel | About 200 retained pairs per second. Record actual measured voltage vs average raw ADC count |
| `test_sampling` | `GO` with scope on A5 and A6, no person | A5 alternating 5 ms intervals/100 Hz square; A6 conversion time far below 5 ms; gaps and drops 0 |
| `test_signal` | With TP6 disconnected, jumper **A0 to A1 only**. `RATE 60`, `GO`. Wait 65 s. Test `RATE 30`, `RATE 120`, `RATE 180`, `RATE 220` and `PATTERN` separately, each followed by GO | Measured pulse near assigned rate; constant pulses give ~0% pNN50; PATTERN (1000/1060 ms) gives ~58 BPM and pNN50 near 100% (N−1 qualifying pairs out of N intervals) when fully settled. A3 quality is synthetic ONLY in this diagnostic |
| `test_sd` | Insert FAT32 card, `GO` | PASS SD round trip, CSV + JSON read back and CRC checked in a new TESTnnn.TXT file |

All diagnostics support GO, STOP, STATUS; test_signal also RATE and PATTERN.
Each environment is a separate firmware image. Build/upload only the test being
run. After testing, power off and remove A0 jumper, reconnect TP6, then build/upload
**app**. Do not run diagnostic mode on a person.

The DAC waveform has a 160 ms triangular negative excursion. If a loopback
test produces invalid readings, verify A0 shape/level and A1 connection on the
oscilloscope before changing firmware. The DAC is not a calibrated reference.
For independent reference timing and error use the OWON generator, measured
with the scope. For real optical PPG, check TP4, TP6 and signal polarity before
claiming measurement validity.

### Calibrate ADC (Q1)
The 12-bit nominal scale is 3,300,000 µV/4095 ≈ 806 µV/count. For each
channel use at least three points e.g. 0.5, 1.5, 2.3 V measured with DMM.
Fit V(µV) = m × count + b; check residuals at all points, record uncertainty and
scope frequency error. Use the common `SET ADC m b` only if one fit is
suitable for both channels; otherwise record channel-specific residuals and
extend settings later. This changes displayed calibration, not raw ADC-based
quality thresholds. Thresholds are raw counts.

## 4. Run the integrated application

With 3.3 V UART, battery power, and card present type each line separately.
Wait for each response (especially SAVE, which runs asynchronously).
The default public demonstration password is intentionally not secure for
personal use. Set a private verifier before actual data collection (below).

```text
HELP
STATUS
LOGIN titans-demo
TIME 2026-11-30T16:00:00Z
CONFIG
SET INTERVAL 1
SET COUNT 90
SET FORMAT BOTH
SET PROFILE DEMO
SHOW CONFIG
SAVE
STATUS
EXIT
START
```

The timestamp above is an EXAMPLE: replace with the current actual UTC when
entering it. Trinidad and Tobago local time + 4 hours = UTC. Time is not
battery-backed; set after every boot. Pre-start, confirm `SD=READY`, `UTC`
valid, `ACCESS=UNLOCKED`, `BUSY=0`. Save only if you want settings to persist.

**DEMO profile: only for a controlled/synthetic demonstration.** It enables the
40–180 BPM and 10–80% pNN50 example limits, with error margins 3 BPM/5 pp;
physiological alert limits are disabled on a clean card/default boot. The
demo limits are not evidence-based training targets. Configure appropriate
individualised limits only after approval and calibration; leave OFF otherwise.
On a previously saved card, check whether profile is ON. Do not use the
prototype as a health or exercise decision aid.

During ACTIVE the system waits at least 3 s for optical settling, requires
at least 3 accepted intervals for BPM, and needs 60 s valid history (at
least 20 accepted intervals and 80% temporal coverage) for pNN50. Invalid
values appear as NA or null, never an invented BPM/pNN50. Allow ~70 s before
assessing the HRV output.

Expected output structure (illustrative, not captured board data):

```text
SESSION 001 ACTIVE; 3 s settling; pNN50 requires 60 s valid history
BPM=120.0  pNN50=NA%  HRV WARMUP  alarm=NONE | LIVE <CSV record,CRC>
```

Once log count is reached, live reporting continues (LOG COMPLETE).
Use `DIAG` while measuring: look for sample drops=0, uart_errors=0,
output_drops=0, small sample queue, nonzero heap/stack headroom. In routine
bench tests require stack low-water marks >64 words per task and minimum
ever heap >1 KiB; these are engineering screening targets, not proven
measurements. If any threshold fails, STOP, inspect the error, and adjust
stacks/queues deliberately. A solid red LED with no UART may indicate a
fatal RTOS failure. Do not assume it is a physiological alarm.

Finish and retrieve:
```text
STOP
STATUS
LIST
DUMP D03S001.CSV
DUMP D03S001.JSN
```
Wait until BUSY=0 before LIST/DUMP or power-off. Actual DxxSyyy names use
current DIP identity and first unused session number. For D03, close D8 and
D9 and leave D10 and D11 open. The card is FAT 8.3, so .JSN is used for
JSON Lines (each line is a JSON object, not a single JSON array). Set
COUNT 0 for unlimited logging. At most 999 sessions per ID per card.

### Commands
`HELP` prints commands; `STATUS` shows state/SD/time/access/busy.
- `LOGIN <password>`, `LOGOUT`: local access gate. Three failed attempts
  lock login for 30 s; 5 minutes idle timeout (not during ACTIVE or CONFIG).
  STOP and SILENCE remain available even when locked.
- `TIME YYYY-MM-DDTHH:MM:SSZ`: UTC, idle/config only.
- `CONFIG`, `SET ...`, `SHOW CONFIG`, `SAVE`, `EXIT`: update while not
  measuring. SAVE verifies alternate CRC-protected config file.
- `SET INTERVAL 1..60` seconds, `SET COUNT 0..65535`, `SET FORMAT CSV/JSON/BOTH`.
- `SET HRLIMIT low high` 30–220 BPM, `SET PNNLIMIT low high` 0–100%;
  `SET HRERROR n`, `SET PNNERROR n` 0–30 in integer BPM/percentage points.
- `SET PROFILE DEMO/ON/OFF`; `SET DC min max`, `SET AC min max` 0–4095 counts;
  `SET AMP 1..1000`, `SET INVERT 0/1`, `SET ADC m b` µV/count, µV offset,
  `SET BUZZER 500..8000` Hz.
- `START`, `STOP`, D6 toggle (START requires authentication, time, SD ready);
  `SILENCE` or D7 mute 60 s, new alarm overrides mute. `DIAG` for diagnostics.
- `LIST`, `DUMP <filename>` retrieve verified stored records when inactive.
  DUMP omits corrupt lines and reports invalid count. Check card backup too.
  Serial data and card files are plaintext. No encryption, tamper-proofing or
  real patient identity protection.

### Private local access
Before collecting personal data, run `python tools/set_password.py` (8–39
printable ASCII characters with no spaces), rebuild/upload app, and log in with
that private password. Generated `include/private_credentials.h` is ignored
by Git. Do not publish it or real athlete data. The demo SHA-256 salted verifier
is public and only for testing. Physical access to the SD card or firmware,
rebooting the lockout, or sniffing UART defeats this limited local access gate.
CRC detects accidental corruption; it does not authenticate a malicious sender.

## 5. Verify and back up evidence

- `python tools/run_native_tests.py` runs platform-independent C tests with
  GCC or Clang on the host (C11, warnings as errors). Or if a native compiler
  and PlatformIO native platform are installed, `pio test -e native`.
- `python tools/verify_crc.py D03S001.CSV D03S001.JSN` checks every CRC,
  sequence order, and matching canonical payloads across both formats.
- Enable PuTTY session logging for *bench readings*, capture one session,
  then `python tools/verify_crc.py --capture putty.txt`. If the capture
  includes both LIVE and DUMP of the same records, split the capture first to
  avoid duplicate IDs. Live output every second is independent of storage
  interval. Compare like-for-like sequences to prove Q4 traceability.
- Preserve independent bench readings, screenshots of the waveform and
  timing, PuTTY captures, SD file copies, and dated test logs. The software
  build report is NOT physical validation evidence. Do not claim tests you
  have not performed. See `docs/BUILD_AND_TEST_REPORT.md` and
  `docs/ARCHITECTURE.md`.

## 6. GitHub submission

Create the group GitHub repository when ready. Commit the extracted project,
not the generated `.pio` directory, passwords, serial logs with personal data,
or measurement files containing identifiable data. Keep README and evidence
of synthetic tests. Tag v1.0.0 and include the repository URL and commit hash
in the wiki along with the actual bench-results evidence. Review course
requirements for any required disclosure of AI-assisted development.
