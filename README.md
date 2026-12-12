# ITE

Firmware pro Raspberry Pi Pico 2 W. Čte DS18B20 (teplota), DHT11 (vlhkost, teplota)
a BH1750 (osvětlení), jednou za periodu vypíše jednu JSON zprávu a stejný řetězec
pošle do MQTT brokera; mezi měřeními přitom udržuje Wi-Fi a hodiny synchronizované
přes NTP.

*(Anglicky: [README.en.md](README.en.md))*

Druhá část systému (web application and Aimtec API calls) je v odděleném github repozitáři: [Oggy000/ITE_WebMonitor](https://github.com/Oggy000/ITE_WebMonitor)

## Jak to funguje

```mermaid
flowchart TD
    A["start"] --> B["wifi_connect()<br/>sken → připojení"]
    B --> C["sntp_init()"]
    C --> D{"hodiny nastaveny?<br/>max. čekání NTP_FIRST_SYNC_WAIT_MS"}
    D -->|"ne (žádný timestamp)"| E["měřicí kolo"]
    D -->|ano| E
    E --> F["spuštění senzorů<br/>DHT11 ~25 ms, BH1750 ~120 ms, DS18B20 ~750 ms"]
    F --> G["čekání DS18B20_CONVERT_MS<br/>přes wifi_poll()"]
    G --> H["sběr naměřených hodnot<br/>nic nepřečteno → klíč se vynechá"]
    H --> J["telemetry_format() → JSON"]
    J --> K["mqtt_out_publish()"]
    K --> L{"připojeno k brokerovi?"}
    L -->|ano| M["publikace, QoS 0, bez retain"]
    L -->|ne| N["zahájení připojování<br/>a podržení nejnovější zprávy"]
    N -.->|"CONNACK"| M
    M --> O["bliknutí LED"]
    N --> O
    O --> P["čekání na probuzení<br/>přes wifi_poll()"]
    P --> E
```

## Struktura projektu

```
CMakeLists.txt      spustitelný soubor, nastavení celé aplikace, jeden řádek na komponentu
main.c              inicializace, měřicí kolo, zpráva, perioda
app_config.h        piny, časovací parametry, broker, jméno týmu
wifi_credentials.h  SSID, hesla, přihlášení k brokerovi – jen lokálně, v .gitignore
wifi_credentials.example.h
                    ... sledovaná šablona, ze které se kopíruje
onewire/            1-Wire master, průběhy signálu z PIO stavového automatu
ds18b20/            příkazy senzoru, scratchpad, CRC-8
dht11/              měření pulsů, vlastní PIO program
bh1750/             okolní světlo po I2C
wifi/               inicializace CYW43, sken, připojení, hodiny, lwipopts.h
telemetry/          všechna měření jako jedna JSON zpráva
mqtt/               ... a cesta k brokerovi (klient z lwIP)
tools/piotrace.py   spustí .pio soubor na malém interpretu a ověří časování
```

Každá složka si své zdroje spravuje vlastním `CMakeLists.txt` a do spustitelného souboru
se zapojuje jediným řádkem `add_subdirectory()`. Chceš-li přidat senzor, zkopíruj
`ds18b20/`, přejmenuj složku a přidej `add_subdirectory()` do hlavního `CMakeLists.txt`.

## Sestavení

```sh
cp wifi_credentials.example.h wifi_credentials.h   # jednou, pak ho vyplň
cmake -S . -B build -DPICO_BOARD=pico2_w
cmake --build build
```

Na desku se kopíruje image `build/pico2w_sensors_blue.uf2`.

## Jedna zpráva za periodu

```json
{"team_name":"blue","timestamp":"2026-11-16T18:04:22.118374","temperature":21.73,"humidity":43.2,"illumination":602}
```

`main.c` sbírá, `telemetry/` formátuje, `mqtt/` odesílá; stejný řetězec jde do konzole
i brokerovi. QoS 0, bez retain. Pár pravidel, která jsou záměrná:

- **Hodnota, ke které nemáme měření, se vynechá, místo aby se odeslala jako `0`** –
  chybějící klíč tedy vždy znamená „žádné měření“. Když měření přestane platit, znovu se
  zahodí, takže zpráva nemůže nést teplotu senzoru, který je už minutu odpojený.
- **Teploměrem je DS18B20, DHT11 slouží jako záloha** – DHT11 měří s přesností
  ±2 °C, DS18B20 ±0,5 °C.
- **Dvě desetinná místa u teploty, jedno u vlhkosti, luxy celé** – a to výhradně
  v `telemetry/telemetry.c`, nikde jinde.
- **Timestamp je UTC s mikrosekundami a bez offsetu.** Volání `setenv("TZ", ...)` v `main.c`
  je zakomentované; odkomentuj ho, chceš-li místní čas.
- **Perioda je skutečný čas mezi zprávami**: zhruba 0,8 s, které kolo samo zabere, se
  z čekání odečte, ne přičte, a další termín se počítá od začátku tohoto kola, takže občas
  pomalejší kolo rozvrh nerozjede. Časovačem je termín kontrolovaný ve smyčce, nikoli
  callback `add_repeat_alarm()` – alarmy běží v kontextu přerušení, sestavení zprávy
  znamená tři sběrnice, mutex a socket (trvá příliš dlouho na to aby běželo v přerušení).

## Na co jsme narazili

- **lwIP tu neběží ve vlastním vlákně.** `pico_cyw43_arch_lwip_poll` posouvá stack i driver
  rádia jen po dobu, kdy se volá `cyw43_arch_poll()`, takže každé čekání je smyčka
  `cyw43_arch_wait_for_work_until()` s pollováním – `sleep_ms()` tam, kde se čeká na sken,
  ten sken rovnou zastaví. 1-Wire driver polluje přes `onewire_set_idle_hook()` mezi sloty.
- **Průběhy generuje PIO, ne bit-banging.** CYW43 drží své SDIO přenosy i desítky
  mikrosekund s vypnutými přerušeními, což stačí na to, aby se 1-Wire slot nebo měření pulsu
  DHT11 protáhly. Wi-Fi na této desce rozchodily `CYW43_PIO_CLOCK_DIV_INT=3`
  a `wifi/include/lwipopts.h`; nesahej na ně.
- **`MEMP_NUM_SYS_TIMEOUT` musí počítat i s aplikacemi.** Vzorec v lwIP zahrnuje jen
  časovače samotného stacku, jenže SNTP si bere jeden a MQTT jeden na každého klienta. Když
  se pool vyčerpá, lwIP místo vrácení chyby spadne na assert – a právě proto deska
  panikařila při prvním publishi.
- **Dvě pasti ve skenu.** SSID má 32 bajtů, zvlášť uloženou délku a žádnou ukončovací nulu,
  takže ho před `printf` nebo `strcmp` musíš zkopírovat (sken v pico-examples to nedělá).
  Dual-band access point se objeví dvakrát, jednou za pásmo – rozhoduje první shoda, takže
  preferenci určuje prostě pořadí sítí v `wifi_credentials.h`.
- **BH1750.** Každé čtení se vyžaduje one-shot příkazem – což je zároveň režim
  s nejnižším průměrným odběrem. `0x0000` a `0xFFFF` v registru znamenají „žádné měření“,
  takže senzor v opravdové tmě nehlásí nic, místo aby sebevědomě hlásil nulu. Přepočet je
  `lux = raw / 1.2` a platí pro dobu měření 69, se kterou čip startuje.
- **100 kHz na I2C je záměr.** Když na sběrnici zůstanou jen interní ~50k pull-upy Pica,
  každá jednička od senzoru se při 400 kHz změní v nulu: modul potvrzuje zápisy a odpovídá
  `0x0000`, k nerozeznání od senzoru, který nikdy nic nezměřil.
- **Na některá čekání se pollovat nedá.** DS18B20 napájený z VDD během převodu na sběrnici
  nic nedělá (signalizace dokončení podle datasheetu funguje jen při parazitním napájení)
  a BH1750 nemá stavový registr, na který by se dalo zeptat. Všechny tři senzory se spouštějí
  současně, takže kolo trvá tak dlouho jako ten nejpomalejší.
- **DHT11, který nedokáže vytáhnout linku nahoru, pošle čtyřicet nul** a jejich checksum je
  platný – právě proto existuje `DHT11_OUT_OF_RANGE`. Čti ho nanejvýš jednou za sekundu
  a nech ho předtím sekundu ustálit.
- **MQTT nikdy nečeká.** Bez připojení se nejnovější zpráva podrží do příchodu CONNACKu
  a o další pokus se postará až zpráva následující. Client id obsahuje sériové číslo RP2350,
  protože broker při opakovaném id zahodí staršího klienta – dvě desky by si session navzájem
  přebíraly. Celý paket se musí vejít do 256bajtového ring bufferu lwIP (dnes 206 bajtů), což
  hlídá `_Static_assert`.
- **Senzory chtějí pull-up a 3,3 V.** Moduly mají 4,7k..10k; interních ~50k Pica stačí na
  krátký drátek, na kabel ne. Pin 1-Wire nesmí nikdy být na sběrnici napájené víc než 3,3 V.

## Detekce chybějícího senzoru

`onewire_init()` odmítne nastartovat, pokud linka v klidu není v logické jedničce (chybí
pull-up nebo je zkratovaná); následně chybí presence pulse, u vratkého kontaktu přijde chyba
CRC a zástupné hodnoty +85 °C / -85 °C se vykazují jako chybějící měření, nikoli jako
teploty. DHT11 buď pošle pět bajtů, nebo sdělí, proč ne. Nejjednodušeji se to pozná
u BH1750: nepotvrzená adresa, a protože každé měření začíná probuzením čipu, po zapojení se
vzpamatuje sám. `main.c` vypíše důvod, kdykoli se změní – odpojený senzor stojí jeden řádek
na konzoli a jeden další, když se vrátí.

## Ověření změny časování

`tools/piotrace.py` sestaví `.pio` soubor pomocí pioasm a spustí ho na malém interpretu,
takže hodnoty čítačů v `onewire/onewire_pio.c` se dají znovu ověřit, místo aby se znovu
hádaly – každé zpoždění je tam `jmp x--` provedené (counter + 1)× a přepnutí směru stojí
jeden cyklus.

```sh
./tools/piotrace.py onewire/onewire.pio --slot 480,70,410 --slot 3,4,53
```

Vypíše i sestavený program s cenou každé instrukce; tak se kontrolovaly komentáře
v `dht11/dht11.pio`. Model slave chybí, takže program čekající na vnější hranu se zastaví
hned na prvním `jmp pin`.

## Asistence AI

Většinu kódu v tomto repozitáři napsal AI asistent (Qwen 3.8 flash next & Deepseek 4.1,
hostovaný na serverech e-Infra.cz v Česku). Vygenerovaný kód se četl a revidoval průběžně,
jak vznikal; chování se ověřovalo na skutečném hardwaru (logování ze senzorů, zprávy přijaté
z brokera) a technická tvrzení v komentářích i v tomto souboru se kontrolovala proti
datasheetům i proti zdrojákům pico-sdk a lwIP, které se četly ručně.

Rešerši si autor dělal sám: četl datasheety, zjišťoval, co senzory doopravdy dělají, měřil
na desce a sestavu si nejdřív ověřil funkčním Python klientem proti brokerovi. AI naopak ten
výsledek rychle převedla do C, prohrabala SDK a systematicky hledala okrajové případy.
Co naopak od AI není: návrh práce s časem (SNTP a `aon_timer`) a celá konfigurace
v `app_config.h`.

Autor nese plnou odpovědnost za to, jestli tento kód funguje, i za případné chyby v něm.

## Co není naše

`dht11/dht11.pio` je program z [vmilea/pico_dht](https://github.com/vmilea/pico_dht)
(2021, MIT, Valentin Milea), komentáře jsou přeformulované; C část je přepsaná tak, aby
oddělovala start a sběr, zbavila se DMA a přidala enum stavů.
Wi-Fi sken se svou strukturou opírá o [sken z pico-examples](https://github.com/raspberrypi/pico-examples/tree/master/pico_w/wifi/wifi_scan)
(BSD-3-Clause).
[flrrth/pico-bh1750](https://github.com/flrrth/pico-bh1750) posloužil k orientaci, nic z něj
převzato není.
[Knihovna PIO 1-Wire z pico-examples](https://github.com/raspberrypi/pico-examples/tree/master/pio/onewire/onewire_library)
(BSD-3-Clause, mjcross) byla proti té naší prokontrolována cyklus po cyklu a posloužila jako
inspirace.