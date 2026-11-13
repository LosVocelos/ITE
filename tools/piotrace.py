#!/usr/bin/env python3
"""Trace a PIO program cycle by cycle, straight out of pioasm.

Assembles FILE.pio with pioasm (so what is simulated is exactly what is flashed),
runs it on a small interpreter and prints when the pin changes direction, when
the program samples it and what it pushes to the RX FIFO. Point: the timings in
onewire/onewire.pio and onewire/onewire_pio.c are written as arithmetic on
counter values, not as the waveforms that come out, and a `jmp x--` loop runs
counter + 1 times. Every number claimed in those comments was checked with this.

    ./tools/piotrace.py onewire/onewire.pio --slot 480,70,410 --slot 3,4,53
    ./tools/piotrace.py dht11/dht11.pio --list
    ./tools/piotrace.py dht11/dht11.pio --word 0 --y 18000 --cycles 18100

Interpreter covers: pull [block], out <reg>,n, set <reg>|pindirs,n,
mov <reg>,<src>, in <src>,n, push, jmp <cond>[,target] with cond in
{!x,!y,x--,y--,pin,!pin}, plus side-set. An instruction costs 1 + delay cycles,
a `jmp x--` that falls through still costs its full delay, and side-set/pindirs
takes effect in the instruction's first cycle.

There is no slave model: the line is high unless the program drives it, so the
sampled bit *values* mean nothing and only the event times are worth reading.
That also means a program which waits on an external edge - dht11.pio, whose
timing comes from the sensor - stops at the first `jmp pin` and tells you
nothing; for those, --list is what is useful.
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

def find_pioasm(explicit):
    """--pioasm wins, then $PIOASM, then the copy the build produced, then PATH."""
    for candidate in (explicit, os.environ.get("PIOASM"), "build/pioasm/pioasm", "pioasm"):
        if candidate and (os.path.exists(candidate) or shutil.which(candidate)):
            return shutil.which(candidate) or candidate
    sys.exit("pioasm not found; pass --pioasm, or configure the firmware build first")


def assemble(pio_file, pioasm, pio_version=1):
    """FILE.pio -> pioasm's JSON description."""
    exe = find_pioasm(pioasm)

    out = tempfile.NamedTemporaryFile(suffix=".json", delete=False)
    out.close()
    versions = [pio_version, None] if pio_version is not None else [None]
    for version in versions:
        cmd = [exe] + ([f"-v", str(version)] if version is not None else [])
        cmd += ["-o", "json", pio_file, out.name]
        done = subprocess.run(cmd, capture_output=True, text=True)
        if done.returncode == 0:
            with open(out.name) as handle:
                return json.load(handle)["programs"][0]
        if "invalid option" not in done.stderr.lower():
            sys.exit(f"pioasm failed:\n{done.stderr}")
    sys.exit(f"pioasm failed for {pio_file}")


def decode(program):
    """JSON -> [(body, side_set, delay_cycles)] with whitespace normalised."""
    instructions = []
    for entry in program["instructions"]:
        text = entry["instruction"]
        match = re.search(r"\[(\d+)\]", text)
        delay = int(match.group(1)) if match else 0
        body = re.sub(r"\s*\[\d+\]", "", text).strip()
        side = None
        match = re.match(r"^(.*?)\s+side\s+([01])$", body)
        if match:
            body, side = match.group(1).strip(), int(match.group(2))
        instructions.append((" ".join(body.split()), side, delay))
    return instructions


def trace(program, tx_words, bits_per_word=None, start_pc=None, max_cycles=20000,
          preload=None):
    """Run the program. Returns (events, rx_words, cycles_run).

    preload is a {register: value} dict standing in for whatever the C side
    injects with pio_sm_exec() before enabling the state machine.
    """
    ins = decode(program)
    threshold = bits_per_word or 32
    autopull = autopush = bits_per_word is not None

    pc = program["wrapTarget"] if start_pc is None else start_pc
    osr = osr_count = isr = isr_count = x = y = 0
    y = (preload or {}).get("y", 0)
    osr = (preload or {}).get("osr", 0)
    pindirs = (preload or {}).get("pindirs", 0)
    pin = 1 - pindirs           # driven means driven low: both drivers latch 0
    tx = list(tx_words)
    rx = []
    events = []
    t = 0

    def set_pindirs(new, when):
        nonlocal pindirs, pin
        if new != pindirs:
            pindirs, pin = new, 1 - new
            events.append(("falling" if new else "rising", when))

    def wrap(new_pc):
        return program["wrapTarget"] if new_pc > program["wrap"] else new_pc

    while t < max_cycles:
        body, side, delay = ins[pc]
        cycles, start = 1 + delay, t
        if side is not None:
            set_pindirs(side, start)

        if body.startswith("pull"):
            if not tx:
                break                            # starved: waits, bus stays as it is
            osr, osr_count = tx.pop(0), 32
        elif body.startswith("out"):
            match = re.match(r"out\s+(\w+),\s*(\d+)", body)
            reg, count = match.group(1), int(match.group(2))
            if autopull and osr_count < count:
                if not tx:
                    break                        # starved
                osr, osr_count = tx.pop(0), threshold
            value, osr = osr & ((1 << count) - 1), osr >> count
            osr_count = max(0, osr_count - count)
            if reg == "x":
                x = value
            elif reg == "y":
                y = value
        elif body.startswith("set pindirs"):
            set_pindirs(int(body.split(",")[1]), start)
        elif body.startswith("set"):
            match = re.match(r"set\s+(\w+),\s*(\d+)", body)
            if match:
                if match.group(1) == "x":
                    x = int(match.group(2))
                elif match.group(1) == "y":
                    y = int(match.group(2))
        elif body.startswith("mov"):
            match = re.match(r"mov\s+(\w+),\s*(\w+)", body)
            dst, src = match.group(1), match.group(2)
            value = {"pins": pin, "osr": osr, "x": x, "y": y,
                     "isr": isr, "null": 0}.get(src, 0)
            if dst == "x":
                x = value
            elif dst == "y":
                y = value
            elif dst == "isr":
                isr, isr_count = value, 0
        elif body.startswith("in"):
            match = re.match(r"in\s+(\w+),\s*(\d+)", body)
            src, count = match.group(1), int(match.group(2))
            for i in range(count):
                bit = pin if src == "pins" else (x >> i) & 1 if src == "x" else 0
                isr = (isr >> 1) | (bit << 31)
                isr_count += 1
                if src == "pins" and i == 0:
                    events.append(("sample", start, bit))
                if autopush and isr_count >= threshold:
                    rx.append(isr)
                    isr = isr_count = 0
        elif body.startswith("push"):
            rx.append(isr)
            events.append(("push", start, isr))
        elif body.startswith("jmp"):
            match = re.match(r"jmp\s+(?:(\S+),\s*)?(\d+)$", body)
            cond, target = match.group(1), int(match.group(2))
            take = {"!x": x == 0, "!y": y == 0, "x--": x != 0, "y--": y != 0,
                    "pin": pin != 0, "!pin": pin == 0}.get(cond, True)
            if cond == "x--":
                x = (x - 1) & 0xFFFF
            elif cond == "y--":
                y = (y - 1) & 0xFFFF
            pc = wrap(target if take else pc + 1)
            t += cycles
            continue

        t += cycles
        pc = wrap(pc + 1)

    return events, rx, t


def slot_word(low, sample, hold):
    """The 1-Wire slot word layout from onewire/onewire.pio."""
    return (low & 0xFFF) | ((sample & 0xFF) << 12) | ((hold & 0xFFF) << 20)


def report(label, events, total):
    """One line per slot: how long the bus is held, and when it is looked at."""
    falling = [e[1] for e in events if e[0] == "falling"]
    rising = [e[1] for e in events if e[0] == "rising"]
    start = falling[0] if falling else 0
    low = next((r for r in rising if r > start), total) - start
    samples = ", ".join(str(e[1] - start) for e in events
                        if e[0] == "sample" and e[1] >= start)
    tail = (f"sampled {samples} us after the edge" if samples
            else "not sampled (write slot or stopped trace)")
    print(f"{label:22s} low={low:4d}us  slot={total:4d}us  {tail}")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("pio_file")
    parser.add_argument("--pioasm", default="pioasm")
    parser.add_argument("--piov", type=int, default=1,
                        help="pioasm PIO version, 0 or 1 (default 1, what rp2350 uses)")
    parser.add_argument("--slot", action="append", default=[], metavar="LOW,SAMPLE,HOLD",
                        help="trace one 1-Wire slot with these timings, repeatable")
    parser.add_argument("--word", action="append", type=lambda s: int(s, 0), default=[],
                        metavar="WORD", help="raw TX word for a single trace")
    parser.add_argument("--bits", type=int,
                        help="enable autopull/autopush with this shift threshold")
    parser.add_argument("--start-pc", type=int)
    parser.add_argument("--y", type=int, default=0, metavar="N",
                        help="preloaded Y counter")
    parser.add_argument("--osr", type=int, default=0, metavar="N",
                        help="preloaded OSR, what `mov y, osr` copies")
    parser.add_argument("--driven", action="store_true",
                        help="start with the pin driving (low): what the C side leaves "
                             "behind before it enables the state machine")
    parser.add_argument("--cycles", type=int, default=20000)
    parser.add_argument("--list", action="store_true",
                        help="only print the instruction table")
    args = parser.parse_args()

    program = assemble(args.pio_file, args.pioasm, args.piov)
    # -1 from pioasm means "wherever there is room"; the offsets below are then
    # relative to the start of the program, which is what the labels mean anyway.
    origin = max(program.get("origin") or 0, 0)
    print(f"{args.pio_file}: {len(program['instructions'])} instructions, "
          f"wrap {program['wrapTarget']}..{program['wrap']}\n")
    for index, (body, side, delay) in enumerate(decode(program)):
        side_set = f" side {side}" if side is not None else ""
        print(f"  {index + origin:2d}  {body:32s}{side_set}"
              f" [{delay}] -> {1 + delay} cycle(s)")
    if args.list:
        return

    print()
    preload = {"y": args.y, "osr": args.osr, "pindirs": 1 if args.driven else 0}
    for slot in args.slot:
        low, sample, hold = (int(v) for v in slot.split(","))
        events, _, total = trace(program, [slot_word(low, sample, hold)],
                                 args.bits, args.start_pc, args.cycles, preload)
        report(f"slot {low}/{sample}/{hold}", events, total)

    if args.word:
        events, rx, total = trace(program, args.word, args.bits,
                                  args.start_pc, args.cycles, preload)
        print(f"words {[hex(w) for w in args.word]}, Y={args.y}, OSR={args.osr}, "
              f"{'driven' if args.driven else 'released'} at the start")
        report("trace", events, total)
        print("(a trace that ends early stopped waiting for an edge nothing drives: "
              "there is no slave model)")
        for event in events:
            detail = f" -> {event[2]}" if len(event) > 2 else ""
            print(f"  t={event[1]:6d}us  {event[0]}{detail}")
        print(f"  RX: {[hex(w) for w in rx]} (no slave modelled, values meaningless)")


if __name__ == "__main__":
    main()
