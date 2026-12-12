# ITE

Firmware pro Raspberry Pi Pico 2 W, který čte DS18B20 (teplota), DHT11 (vlhkost a
teplota) a BH1750 (osvětlení). Jednou za periodu vytiskne jednu JSON zprávu a stejný
řetězec pošle na MQTT broker; mezi tím drží funkční Wi-Fi a hodiny nastavené z NTP.

*(English: [README_en.md](README_en.md))*

## Jak to běží

```mermaid
flowchart TD
    A["start"] --> B["wifi_connect()<br/>skan → připojení → adresa z DHCP"]
    B --> C["sntp_init()"]
    C --> D{"hodiny nastaveny?<br/>čeká se max NTP_FIRST_SYNC_WAIT_MS"}
    D -->|"ne (bez timestampu)"| E["kolo měření"]
    D -->|ano| E
    E --> F["start všech tří sensorů<br/>DHT11 ~25 ms, BH1750 ~120 ms, DS18B20 750 ms"]
    F --> G["čekání DS18B20_CONVERT_MS<br/>přes wifi_poll(), ne sleep"]
    G --> H["sebrat naměřené hodnoty<br/>není čteno → klíč ve zprávě chybí"]
    H --> I["telemetry_format() → jeden JSON"]
    I --> J["puts() na konzoli"]
    J --> K["mqtt_out_publish()"]
    K --> L{"spojení s brokerem?"}
    L -->|ano| M["publish, QoS 0, bez retainu"]
    L -->|ne| N["zahájit připojení<br/>a podržet tu nejnovější zprávu"]
    N -.->|"až dorazí CONNACK při pollu"| M
    M --> O["bliknutí LED"]
    N --> O
    O --> P["čekat do wakeup + REPORT_PERIOD_MS"]
    P --> E
```

## Složení

```
CMakeLists.txt      spustitelný soubor, nastavení pro celou aplikaci, jedna řádka na komponentu
main.c              start, kolo měření, zpráva, perioda
app_config.h        piny, časování, broker, jméno týmu
wifi_credentials.h  SSID, hesla, přihlášení k brokeru - jen lokálně, v .gitignore
wifi_credentials.example.h
                    ... sledovaná šablona, ze které se kopíruje
onewire/            master 1-Wire sběrnice, tvar signálu z PIO stavového automatu
ds18b20/            jeho příkazy, scratchpad, CRC-8
dht11/              měření šířky impulsů, vlastní PIO program
bh1750/             osvětlení na I2C
wifi/               CYW43 start, skan, připojení, hodiny, lwipopts.h
telemetry/          všechna měření jako jedna JSON zpráva
mqtt/               ... a na broker (lwIP vlastní klient)
tools/piotrace.py   spustí .pio soubor na malém interpretu, aby šlo zkontrolovat časování
```

Každá složka si spravuje své zdroje vlastním `CMakeLists.txt` a ke spustitelnému souboru
se přidá jedním `add_subdirectory()`. Nový sensor: zkopírovat `ds18b20/`, přejmenovat a
přidat tu jednu řádku.

## Sestavení

```sh
cp wifi_credentials.example.h wifi_credentials.h   # jednou, pak vyplnit
cmake -S . -B build -DPICO_BOARD=pico2_w
cmake --build build
```

Na desku se kopíruje `build/pico2w_sensors_blue.uf2`. Bez toho souboru se nesestaví
nic, což je záměr: tajemství je ta část konfigurace, kterou musí dodat každý, kdo tu
repozitáři klonuje.

## Jedna zpráva za periodu

```json
{"team_name":"blue","timestamp":"2026-11-16T18:04:22.118374","temperature":21.73,"humidity":43.2,"illumination":602}
```

`main.c` sbírá, `telemetry/` formátuje, `mqtt/` posílá; na konzoli i na broker jde
týž řetězec. QoS 0, bez retainu. Pravidla, která jsou záměrná:

- **Hodnota bez měření se vyšle jako chybějící klíč, ne jako `0`** - takže absence
  klíče vždycky znamená „nezměřeno". Rozpadlé měření se zase zahodí, aby zpráva
  neposlala teplotu sensoru, který byl před minutou vytáhnutý.
- **Teplota je z DS18B20, záloha je DHT11** - BH1750FVI je fotodioda se stavovým
  automatem a teplotu nemá, ani registr, ani příkaz, jak ji zjistit. DHT11 má
  přesnost +-2 °C proti +-0.5 °C u DS18B20, takže pokud na tom záleží, označte si v
  tom, co ty zprávy čte, že jde o záložní cestu.
- **Dvě desetinná místa u teploty, jedno u vlhkosti, luxy celá čísla** - všechno žije v
  `telemetry/telemetry.c` a nikde jinde.
- **Timestamp je UTC s mikrosekundami a bez offsetu.** `setenv("TZ", ...)` je v
  `main.c` zakomentované; když ho odkomentujete, dostanete místní čas a řekněte to
  těm, kdo zprávy čtou.
- **Perioda je reálný čas mezi dvěma zprávami:** ~0,8 s, které kolo samo zabere, se od
  čekání odečítá, místo aby se k němu přidalo, a další deadline se počítá od začátku
  kola - takže kolo, které je občas pomalejší, nenastěhuje celý rozvrh dopředu.
  Časovač je deadline kontrolovaný ve smyčce, ne `add_repeat_alarm()` - alarmy běží v
  kontextu přerušení a sestavit zprávu znamená obsluhovat tři sběrnice, mutex a socket.

## Na co jsme narazili

- **`pico_cyw43_arch_lwip_poll` nemá vlastní vlákno.** V lwIP ani v CYW43 ovladači se
  nic nehne, dokud někdo nevolá `cyw43_arch_poll()`, proto je každé čekání v tomhle
  projektu smyčka `cyw43_arch_wait_for_work_until()` + poll - obyčejné `sleep_ms()`
  místo čekání na skan zabíjí právě ten skan. 1-Wire ovladač dostává poll přes
  `onewire_set_idle_hook(wifi_poll)`, který běží vždycky jen mezi sloty.
- **Bit-bang řízení těchle sensorů prohrává s Wi-Fi ovladačem.** CYW43 drží svá SDIO
  přenosy s vypnutými přerušeními desítky mikrosekund v kuse - dost dlouho na to, aby
  se protáhl 1-Wire slot nebo měření impulsů u DHT11 - takže oba tvary signálu jsou v
  PIO. `CYW43_PIO_CLOCK_DIV_INT=3` a `wifi/include/lwipopts.h` jsou to, co na téhle
  desce zprovoznilo Wi-Fi, a obojí musí vidět i zdroje ze SDK, které se kompilují do
  spustitelného souboru. Ze 64 slov ve dvou PIO blocích: CYW43 7, 1-Wire 12, DHT11 17.
- **`MEMP_NUM_SYS_TIMEOUT` musí počítat i aplikace.** Vzorec v lwIP počítá jen časovače
  samotného stacku; SNTP si bere jeden a MQTT jeden na klienta, který se nastraží ve
  chvíli, kdy se otevře TCP spojení - a když dojdou, lwIP asertuje místo vrácení chyby,
  což desku zastavilo při prvním publishi. Viz `wifi/include/lwipopts.h`.
- **Callback ze skanu si SSID nejdřív zkopíruje.** Je to 32bajtové pole se samostatnou
  délkou a bez závazku, že končí nulou, takže se nedá dat ani do `printf`, ani do
  `strcmp` tak, jak je; skan z pico-examples, podle kterého to je, přesně to dělá a
  vypadá to dobře jen dokud jsou názvy krátké.
- **Dvapásmový access point se ve skanu objeví dvakrát**, jednou pro každé pásmo.
  Vyhrává první shoda, takže pořadí preferencí je pořadí, v jakém jsou sítě napsané v
  `wifi_credentials.h`.
- **Ten BH1750, co mám před sebou, nedělá continuous mód.** Příkaz byl potvrzený,
  objevil se jeden výsledek a ten se opakoval do dalšího resetu, ať na sensor svítila
  baterka, nebo ne - přitom Power on i Reset odpovídaly správně. Jedna one-shot
  konverze na měření tedy není preference, je to také mód s nejnižším průměrným odběrem.
- **`0x0000` a `0xFFFF` znamenají „žádné měření", ne 0 lx a 54612 lx** - to je to, co v
  registru zůstává, dokud tam konverze něco napíše. Sensor v opravdové tmě tedy hlásí
  žádné měření; poctivá daň za to, že nevytiskneme sebevědomou nulu. Přepočet je
  `lux = raw / 1.2` a platí pro measurement time 69, se kterým chip vstává a který
  driver nechává být.
- **I2C záměrně na 100 kHz.** Když jsou na sběrnici jen interní pull-upy Pika (~50k),
  400 kHz stáhne každou jedničku, kterou sensor posílá, na nulu: chip pak odpoví na
  každý zápis a na každé čtení vrátí `0x0000`, což k nerozeznání připomíná sensor, který
  vůbec nekonvertuje.
- **Těch 750 ms u DS18B20 a 120 ms u BH1750 se čeká, nedá se to sledovat.** DS18B20 napájený
  z VDD na sběrnici během konverze nedělá nic - signalizace konce v datasheetu existuje
  jen pro parasite-powered bus - a BH1750 nemá stavový registr, na který by se dal zeptat.
  DHT11 se během práce ozývá, takže `dht11_read()` výsledek rovnou čte. Všechny tři se spouštějí
  najednou, takže kolo stojí to nejpomalejší, ne jejich součet.
- **DHT11, který odpoví, ale neutáhne linku, pošle čtyřicet nul a jejich checksum
  sedí úplně triviálně.** `DHT11_OUT_OF_RANGE` je to, co z toho dělá chybu místo
  naměřených 0 % a 0 °C. Zároveň se nesmí dotazovat častěji než zhruba jednou za vteřinu
  a chce vteřinu rozehřátí.
- **MQTT nikdy neblokuje smyčku měření.** Bez spojení se podrží nejnovější zpráva a
  pošle, až dorazí CONNACK; o další pokus se stará až další zpráva, ne vlastní smyčka.
  Client id nese sériové číslo RP2350, protože broker na opakované id odpoví odhozením
  toho, kdo ho měl dřív - dvě desky s tenhle firmware by se střídaly v připojení. Celý
  paket se musí vejít do 256bajtového output ring bufferu v lwIP; hlídá to
  `_Static_assert`, takže rozšíření topicu nebo zprávy je chyba kompilace (topic +
  nejdelší zpráva jsou teď 206 B).
- **Sensory potřebují pull-upy a 3,3 V.** Moduly mají 4,7k..10k; interní ~50k Pika stačí
  na krátký drát a ne na kabel. Pin 1-Wire se nikdy nesmí dostat na sběrnici napájenou
  výš než 3,3 V.

## Když sensor nereaguje

`onewire_init()` odmítne začít, když linka neidlí high (chybí pull-up, nebo je zkrat);
pak nepřijde presence impuls; při marginálním kontaktu neprojde CRC; a hodnoty
+85 °C / -85 °C se hlásí jako žádné měření, ne jako teploty. DHT11 buď pošle pět bajtů,
nebo řekne, proč ne. BH1750 je nejelegantnější: nepotvrzená adresa, a protože každé
měření začíná probuzením chipu, strčení zpátky se opraví samo. `main.c` tiskne důvod,
až se změní - vytáhnutý sensor stojí jeden řádek na konzoli a jeden další, když se vrátí.

## Kontrola změny časování

`tools/piotrace.py` sestaví `.pio` soubor pomocí pioasm a pustí ho na malý interpret,
takže se hodnoty counterů v `onewire/onewire_pio.c` dají přezkoumat místo dohadování -
každá prodleva je tam `jmp x--`, která běží counter + 1krát, a přepnutí direction stojí
cyklus.

```sh
./tools/piotrace.py onewire/onewire.pio --slot 480,70,410 --slot 3,4,53
```

Vypíše i sestavený program s cenou jednotlivých instrukcí, čímž se ověřily komentáře v
`dht11/dht11.pio`. Model sensoru tam není, takže program čekající na cizí hranu zastaví
na prvním `jmp pin`.

## Využití AI

Většina kódu v tomto repozitáři byla napsána AI asistentem (Qwen 3.8 flash next & Deepseek 4.1, hostovaní na českých serverech e-Infra.cz).
Vygenerovaný kód byl průběžně čten a kontrolován; chování bylo ověřeno na reálné desce (logování sensorů, příjem na brokeru) a technické závěry v komentářích i v tomto souboru byly podloženy proti datasheetům a proti zdrojovým kódům pico-sdk a lwIP, které byly čteny ručně.

Research podkladů je vlastní: čtení datasheetů, zjišťování, co jednotlivé sensory ve skutečnosti dělají, měření na desce i otestování funkčního klienta proti brokeru v Pythonu.
AI naopak sloužila jako rychlý přepis do C, k rešerši v SDK a k systematickému hledání hranových případů.
Část kódu AI napsaná není - návrh správy času (SNTP a `aon_timer`) pochází od autora, stejně jako veškerá konfigurace v `app_config.h`.

Za funkčnost tohoto kódu i za případné chyby v něm bere autor plnou odpovědnost.

## Co není naše

`dht11/dht11.pio` je program z [vmilea/pico_dht](https://github.com/vmilea/pico_dht)
(2021, MIT, Valentin Milea) s přepsanými komentáři a upraveným C kódem, bez DMA a se stavovým výčtem.
Skan Wi-Fi tvarově vychází z [pico-examples scan](https://github.com/raspberrypi/pico-examples/tree/master/pico_w/wifi/wifi_scan) (BSD-3-Clause).
[flrrth/pico-bh1750](https://github.com/flrrth/pico-bh1750) byl přečten jen pro orientaci a nic z něj převzato nebylo.
[PICO 1-Wire library z pico-examples](https://github.com/raspberrypi/pico-examples/tree/master/pio/onewire/onewire_library) (BSD-3-Clause, mjcross) byl cyklus po cyklu porovnaný s naším a sloužil pro inspiraci.
