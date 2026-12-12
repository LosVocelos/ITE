# ITE

Firmware for a Raspberry Pi Pico 2 W that reads a DS18B20 (temperature), a DHT11
(humidity, temperature) and a BH1750 (illumination), and once per period prints one
JSON message and publishes the same string to an MQTT broker, keeping Wi-Fi and an
NTP-set clock up in between.

*(Česky: [README.md](README.md))*

## How it runs

```mermaid
flowchart TD
    A["start"] --> B["wifi_connect()<br/>scan → join → DHCP address"]
    B --> C["sntp_init()"]
    C --> D{"clock set?<br/>waited for up to NTP_FIRST_SYNC_WAIT_MS"}
    D -->|"no (no timestamp)"| E["measurement round"]
    D -->|yes| E
    E --> F["start all three sensors<br/>DHT11 ~25 ms, BH1750 ~120 ms, DS18B20 750 ms"]
    F --> G["wait DS18B20_CONVERT_MS<br/>through wifi_poll(), not sleep"]
    G --> H["collect the readings<br/>nothing read → that key is left out"]
    H --> I["telemetry_format() → one JSON"]
    I --> J["puts() on the console"]
    J --> K["mqtt_out_publish()"]
    K --> L{"connected to the broker?"}
    L -->|yes| M["publish, QoS 0, no retain"]
    L -->|no| N["start connecting<br/>and hold the newest message"]
    N -.->|"when CONNACK arrives during a poll"| M
    M --> O["blink the LEDs"]
    N --> O
    O --> P["wait for wakeup + REPORT_PERIOD_MS"]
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
by one `add_subdirectory()` line. To add a sensor, copy `ds18b20/`, rename, add that
line.

## Build

```sh
cp wifi_credentials.example.h wifi_credentials.h   # once, then fill it in
cmake -S . -B build -DPICO_BOARD=pico2_w
cmake --build build
```

`build/pico2w_sensors_blue.uf2` is the image to copy onto the board. Nothing compiles
without that credentials file, which is the point: secrets are the part of the
configuration every clone has to supply itself.

## One message per period

```json
{"team_name":"blue","timestamp":"2026-11-16T18:04:22.118374","temperature":21.73,"humidity":43.2,"illumination":602}
```

`main.c` collects, `telemetry/` formats, `mqtt/` sends; the same string goes to the
console and the broker. QoS 0, no retain. Rules that are deliberate:

- **A value with no reading behind it is left out rather than sent as `0`**, so a
  missing key always means "no reading". A reading that goes bad is dropped again, so a
  message cannot carry the temperature of a sensor unplugged a minute ago.
- **The DS18B20 is the thermometer, the DHT11 is the fallback** - the BH1750FVI is a
  photodiode with a state machine on the side and has no temperature to give, no
  register and no command. The DHT11 is good to +-2 °C against the DS18B20's +-0.5 °C,
  so mark the fallback in whatever reads these messages if that difference matters.
- **Two decimals of temperature, one of humidity, whole lux**, all in
  `telemetry/telemetry.c` and nowhere else.
- **The timestamp is UTC with microseconds and no offset.** `setenv("TZ", ...)` in
  `main.c` is commented out; uncomment it for local time and expect parsers to be told.
- **The period is wall-clock time between messages**: a round's own ~0.8 s comes off
  the wait instead of being added to it, and the next deadline counts from this round's
  start, so a round that is sometimes slower does not push the schedule along. The
  timer is a deadline checked in the loop, not an `add_repeat_alarm()` callback -
  alarms run in interrupt context and assembling a message means three buses, a mutex
  and a socket.

## Things that bit us

- **`pico_cyw43_arch_lwip_poll` has no thread.** Nothing in lwIP or the CYW43 driver
  moves unless something calls `cyw43_arch_poll()`, so every wait in this project is a
  loop of `cyw43_arch_wait_for_work_until()` plus polling - a `sleep_ms()` where a scan
  is being waited for stops the scan dead. The 1-Wire driver gets the same treatment via
  `onewire_set_idle_hook(wifi_poll)`, which only ever runs between time slots.
- **Bit-banging these sensors loses to the Wi-Fi driver.** CYW43 runs its SDIO transfers
  with interrupts disabled for tens of microseconds at a time - long enough to stretch a
  1-Wire slot or a DHT11 pulse measurement - so both waveforms are in PIO.
  `CYW43_PIO_CLOCK_DIV_INT=3` and `wifi/include/lwipopts.h` are what got the Wi-Fi side
  running here, and both have to be visible to the SDK sources, which are compiled into
  the executable. Of the two PIO blocks' 64 words: CYW43 7, 1-Wire 12, DHT11 17.
- **`MEMP_NUM_SYS_TIMEOUT` has to count the applications.** lwIP's formula counts only
  the stack's own timers; SNTP takes one and MQTT one per client, armed when the TCP
  connection opens - and running out asserts instead of returning an error, which
  stopped the board at the first publish. See `wifi/include/lwipopts.h`.
- **The scan callback copies the SSID before using it.** It is a bare 32-byte field with
  a separate length and no promise of a terminating zero, so it goes into neither
  `printf` nor `strcmp` as it is; the pico-examples scan this is based on does exactly
  that and only looks fine while the names are short.
- **A dual-band access point appears twice in the scan**, once per band. The first
  matching line wins, so preference is the order the networks are written in
  `wifi_credentials.h`.
- **The BH1750 in front of me does not do continuous mode.** The command was
  acknowledged, one result appeared, and it repeated until the next reset, torch or no
  torch - while Power on and Reset answered as they should. One one-shot conversion per
  reading is therefore not a preference; it is also the mode with the lowest average
  current.
- **`0x0000` and `0xFFFF` mean "no measurement", not 0 lx and 54612 lx** - that is what
  the register holds until a conversion writes something. A sensor in genuine darkness
  therefore reports no measurement, an honest trade against a confident zero. Conversion
  is `lux = raw / 1.2`, valid at the measurement time of 69 the chip comes up with.
- **100 kHz on I2C, on purpose.** With only the Pico's internal ~50k pull-ups on the bus,
  400 kHz rounds every bit the sensor sends as a one down to a zero: it then answers
  every write and returns `0x0000` to every read, which looks exactly like a sensor that
  never converts.
- **The DS18B20's 750 ms and the BH1750's 120 ms are waited out, not polled.** A
  VDD-powered DS18B20 shows nothing on the bus while it converts - the completion
  signalling in the datasheet is parasite-power only - and the BH1750 has no status
  register to ask. The DHT11 does answer while working and its read polls. All three are
  started together, so the round costs the slowest sensor rather than the sum.
- **A DHT11 that answers but cannot drive the line sends forty zeroes, and their
  checksum is trivially correct.** `DHT11_OUT_OF_RANGE` is what stops 0 % and 0 °C from
  looking like a reading. It also must not be asked more often than about once a second,
  and wants a second of warm-up.
- **MQTT never blocks the sample loop.** With no connection the newest message is kept
  and sent when the CONNACK lands; retries come from the next message rather than a loop
  of its own. The client id carries the RP2350's serial number because a broker answers a
  repeated id by dropping whoever had it first - two boards with this firmware would take
  turns being connected. A packet has to fit lwIP's 256-byte output ring whole - 206 bytes
  today - and a `_Static_assert` makes growing the topic or the message a compile error.
- **Sensors need pull-ups and 3.3 V.** Modules carry 4.7k..10k; the Pico's internal
  ~50k is enough for a short wire and not for a cable. The 1-Wire pin must never touch a
  bus powered above 3.3 V.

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

Most of the code in this repository was written by an AI assistant (Qwen 3.8 flash next & Deepseek 4.1, hostovaní na českých serverech e-Infra.cz).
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
