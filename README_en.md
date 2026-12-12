# ITE

Firmware for a Raspberry Pi Pico 2 W that reads a DS18B20 (temperature), a DHT11
(humidity, temperature) and a BH1750 (illumination), and once per period prints one
JSON message and publishes the same string to an MQTT broker, keeping Wi-Fi and an
NTP-set clock up in between.

*(Česky: [README.md](README.md))*

The second part of the system (web application and Aimtec API calls) is in a seperate github repository: [Oggy000/ITE_WebMonitor](https://github.com/Oggy000/ITE_WebMonitor)

## How it runs

```mermaid
flowchart TD
    A["start"] --> B["wifi_connect()<br/>scan → join"]
    B --> C["sntp_init()"]
    C --> D{"clock set? waiting max NTP_FIRST_SYNC_WAIT_MS"}
    D -->|"no (no timestamp)"| E["measurement round"]
    D -->|yes| E
    E --> F["start sensors<br/>DHT11 ~25ms, BH1750 ~120ms, DS18B20 ~750ms"]
    F --> G["wait DS18B20_CONVERT_MS<br/>through wifi_poll()"]
    G --> H["collect the readings<br/>nothing read → that key is left out"]
    H --> J["telemetry_format() → JSON"]
    J --> K["mqtt_out_publish()"]
    K --> L{"connected to the broker?"}
    L -->|yes| M["publish, QoS 0, no retain"]
    L -->|no| N["start connecting<br/>and hold the newest message"]
    N -.->|"CONNACK"| M
    M --> O["blink the LEDs"]
    N --> O
    O --> P["wait for wakeup<br/>through wifi_poll()"]
    P --> E
```

## Layout

```
CMakeLists.txt      executable, app-wide settings, one line per component
main.c              bring-up, sampling round, the message, the period
app_config.h        pins, timing knobs, broker, team name
wifi_credentials.h  SSIDs, passwords, broker login - local only, gitignored
wifi_credentials.example.h
                    ... the tracked template to copy it from
onewire/            1-Wire bus master, waveforms from a PIO state machine
ds18b20/            its commands, scratchpad, CRC-8
dht11/              pulse measurement, own PIO program
bh1750/             ambient light on I2C
wifi/               CYW43 bring-up, scan, join, clock, lwipopts.h
telemetry/          all readings as one JSON message
mqtt/               ... to the broker (lwIP's own client)
tools/piotrace.py   runs a .pio file on a tiny interpreter to check timings
```

Each folder owns its sources through its own `CMakeLists.txt` and joins the executable
by one `add_subdirectory()` line. To add a sensor, copy `ds18b20/`, rename, add `add_subdirectory()` to the main `CMakeLists.txt`.

## Build

```sh
cp wifi_credentials.example.h wifi_credentials.h   # once, then fill it in
cmake -S . -B build -DPICO_BOARD=pico2_w
cmake --build build
```

`build/pico2w_sensors_blue.uf2` is the image to copy onto the board.

## One message per period

```json
{"team_name":"blue","timestamp":"2026-11-16T18:04:22.118374","temperature":21.73,"humidity":43.2,"illumination":602}
```

`main.c` collects, `telemetry/` formats, `mqtt/` sends; the same string goes to the
console and the broker. QoS 0, no retain. Rules that are deliberate:

- **A value with no reading behind it is left out rather than sent as `0`**, so a
  missing key always means "no reading". A reading that goes bad is dropped again, so a
  message cannot carry the temperature of a sensor unplugged a minute ago.
- **The DS18B20 is the thermometer, the DHT11 is the fallback** - The DHT11 is good to +-2 °C against the DS18B20's +-0.5 °C.
- **Two decimals of temperature, one of humidity, whole lux**, all in
  `telemetry/telemetry.c` and nowhere else.
- **The timestamp is UTC with microseconds and no offset.** `setenv("TZ", ...)` in
  `main.c` is commented out; uncomment it for local time and expect parsers to be told.
- **The period is wall-clock time between messages**: a round's own ~0.8 s comes off
  the wait instead of being added to it, and the next deadline counts from this round's
  start, so a round that is sometimes slower does not push the schedule along. The
  timer is a deadline checked in the loop, not an `add_repeat_alarm()` callback -
  alarms run in interrupt context and assembling a message means three buses, a mutex
  and a socket (takes too much time to run in an interrupt).

## Things that bit us

- **lwIP has no thread here.** `pico_cyw43_arch_lwip_poll` moves the stack and the radio
  driver only while `cyw43_arch_poll()` is being called, so every wait is a loop of
  `cyw43_arch_wait_for_work_until()` plus polling - a `sleep_ms()` where a scan is waited
  for stops that very scan. The 1-Wire driver polls through `onewire_set_idle_hook()`,
  between slots only.
- **The waveforms are in PIO, not bit-banged.** CYW43 holds its SDIO transfers with
  interrupts disabled for tens of microseconds at a time, which is enough to stretch a
  1-Wire slot or a DHT11 pulse measurement. `CYW43_PIO_CLOCK_DIV_INT=3` and
  `wifi/include/lwipopts.h` are what made Wi-Fi work on this board; leave them alone.
- **`MEMP_NUM_SYS_TIMEOUT` has to count the applications.** lwIP's formula counts only the
  stack's own timers; SNTP takes one and MQTT one per client. When the pool empties lwIP
  asserts instead of returning an error, which is why the board panicked at the first
  publish.
- **Two traps in the scan.** The SSID is 32 bytes with a separate length and no
  terminating zero, so it has to be copied before `printf` or `strcmp` (the
  pico-examples scan does not). A dual-band access point shows up twice, once per band -
  the first match wins, so preference is just the order of the networks in
  `wifi_credentials.h`.
- **BH1750.** Every reading is asked for with the one-shot command - which is also
  the mode with the lowest average current. `0x0000` and `0xFFFF` in the register mean "no
  measurement", so a sensor in real darkness reports nothing rather than a confident zero.
  The conversion is `lux = raw / 1.2`, valid at the measurement time of 69 it boots with.
- **100 kHz on I2C is deliberate.** With only the Pico's internal ~50k pull-ups left on
  the bus, 400 kHz turns every one the sensor sends into a zero: it acknowledges writes
  and answers `0x0000`, indistinguishable from a sensor that never converts.
- **Some waits cannot be polled.** A VDD-powered DS18B20 does nothing on the bus while it
  converts (the completion signalling in the datasheet is parasite-power only) and the
  BH1750 has no status register to ask. All three sensors are started together, so a round
  takes as long as its slowest one.
- **A DHT11 that cannot pull the line up sends forty zeroes** and their checksum is
  valid - that is what `DHT11_OUT_OF_RANGE` is for. Ask it at most once a second, after a
  second of warm-up.
- **MQTT never waits.** With no connection the newest message is held until the CONNACK
  arrives and the next message makes the next attempt. The client id carries the RP2350's
  serial number because a broker drops the older client when an id is repeated - two
  boards would fight over the session. A whole packet has to fit lwIP's 256-byte ring
  buffer (206 bytes today), which a `_Static_assert` guards.
- **Sensors want a pull-up and 3.3 V.** Modules carry 4.7k..10k; the Pico's internal ~50k
  is enough for a short wire, not a cable. The 1-Wire pin must never sit on a bus powered
  above 3.3 V.

## Detecting a missing sensor

`onewire_init()` refuses to start when the line does not idle high (no pull-up, or
shorted); then no presence pulse, then a CRC error for a marginal contact, and the
+85 °C / -85 °C placeholders are reported as no measurement rather than as temperatures.
The DHT11 either sends five bytes or says why not. The BH1750 is tidiest: an
unacknowledged address, and since every measurement starts by waking the chip, plugging
it back in recovers by itself. `main.c` prints the reason when it changes - an unplugged
sensor costs one console line, and one more when it returns.

## Checking a timing change

`tools/piotrace.py` assembles a `.pio` file with pioasm and runs it on a small
interpreter, so the counter values in `onewire/onewire_pio.c` can be re-checked instead
of re-guessed - every delay there is a `jmp x--` that runs counter + 1 times and a
direction flip costs a cycle.

```sh
./tools/piotrace.py onewire/onewire.pio --slot 480,70,410 --slot 3,4,53
```

It also prints the assembled program with the cost of every instruction, which is how the
comments in `dht11/dht11.pio` were checked. No slave model, so a program that waits on an
outside edge stops at its first `jmp pin`.

## AI assistance

Most of the code in this repository was written by an AI assistant (Qwen 3.8 flash next & Deepseek 4.1, hosted on the e-Infra.cz servers in Czechia).
The generated code was read and reviewed as it came; its behaviour was verified on real hardware (sensor logging, messages received from the broker), and the technical claims in the comments and in this file were checked against the datasheets and against the pico-sdk and lwIP sources, which were read by hand.

The research behind it is the author's own: reading the datasheets, finding out what the sensors actually do, measuring on the board, and proving the setup first with a working Python client against the broker.
What the AI did instead was translate that into C quickly, dig through the SDK, and look for edge cases systematically.
Not AI-written: the design of the time handling (SNTP and `aon_timer`) and all of the configuration in `app_config.h`.

The author takes full responsibility for whether this code works and for any bugs in it.

## Not ours

`dht11/dht11.pio` is the program from [vmilea/pico_dht](https://github.com/vmilea/pico_dht)
(2021, MIT, Valentin Milea) with the comments restated; its C side was rewritten to split start and collect, drop DMA and add a status enum.
The Wi-Fi scan follows the [pico-examples scan](https://github.com/raspberrypi/pico-examples/tree/master/pico_w/wifi/wifi_scan)
(BSD-3-Clause) in shape.
[flrrth/pico-bh1750](https://github.com/flrrth/pico-bh1750) was read for orientation and nothing taken from it.
The [pico-examples PIO 1-Wire library](https://github.com/raspberrypi/pico-examples/tree/master/pio/onewire/onewire_library)
(BSD-3-Clause, mjcross) was traced cycle by cycle against ours and used for inspiration.
