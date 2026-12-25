#!/usr/bin/env python3
"""Compares the `time` module with Python's datetime and zoneinfo on random instants.

usage: scripts/time_compare.py <path-to-saqut> [count] [seed]

A saQut program reads one instant per line and writes what the module says; this script works out
the same with Python and reports the lines that differ. Zones are given by name, so the result does
not depend on the zone of the machine.
"""

import calendar
import datetime
import random
import subprocess
import sys
import tempfile
import zoneinfo
from pathlib import Path

ZONES = ["Europe/Istanbul", "America/New_York", "Europe/Dublin", "Australia/Lord_Howe"]
# `TZ` values for the system zone: two names, one rule
LOCAL_ZONES = ["Europe/Istanbul", "America/Santiago", "CET-1CEST,M3.5.0,M10.5.0/3"]

PROGRAM = """
import { fromMillis, newDateTime, parseIsoDate, parseHttpDate, parseDateTime, zoneOffset,
         formatDuration, differenceDays, compare,
         DateTime } from "time";
import { readLine } from "stdin";
import { setEnv } from "sys";

string back(value : Result<DateTime>) {
    let date : DateTime = value catch error {
        return error.message;
    };
    return date.toMillis() as string + "/" + date.offset as string;
}

Result<void> run() {
    while (true) {
        let line : string = readLine()? else {
            break;
        };
        let words : string[] = line.split(" ");
        let millis : long = words[0] as long;
        let offset : int = words[1] as int;
        let months : int = words[2] as int;
        let other : long = words[3] as long;
        let date : DateTime = fromMillis(millis, offset);
        let iso : string = date.toIsoString();
        let http : string = date.toHttpDate();
        let pattern : string = "EEEE, d MMMM yyyy h:mm:ss.SSS a XXX";
        let text : string = date.format(pattern);
        let out : string[] = [iso, http, text,
            date.format("yy MMM EEE dd/M HH H hh s ss m 'o''clock' q"),
            date.toMillis() as string, date.weekday() as int as string,
            date.dayOfYear() as string, date.addMonths(months).toIsoString(),
            date.addYears(months / 7).toIsoString(), date.addDays(months).toIsoString(),
            date.startOfDay().toIsoString(),
            differenceDays(date, fromMillis(other)) as string,
            compare(date, fromMillis(other)) as string,
            back(parseIsoDate(iso)), back(parseHttpDate(http)),
            back(parseDateTime(text, pattern)),
            formatDuration(millis - other)];
        for (const zone : string in ZONE_LIST) {
            out.push(zoneOffset(zone, millis)? as string);
        }
        for (const zone : string in LOCAL_LIST) {
            setEnv("TZ", zone)?;
            out.push(date.toLocal().toIsoString());
            out.push(date.withLocalOffset().toIsoString());
        }
        print(out.join("|"));
    }
    return;
}

int main() {
    run() catch error {
        print(error.message);
        return 1;
    };
    return 0;
}
"""

UTC = datetime.timezone.utc
EPOCH = datetime.datetime(1970, 1, 1, tzinfo=UTC)
MILLISECOND = datetime.timedelta(milliseconds=1)
MONTHS = "January February March April May June July August September October November December"
MONTHS = MONTHS.split()
DAYS = "Monday Tuesday Wednesday Thursday Friday Saturday Sunday".split()
POSIX_ZONE = None


def fixed(offset):
    return datetime.timezone(datetime.timedelta(minutes=offset))


def millis_of(date):
    return (date - EPOCH) // MILLISECOND


def offset_minutes(date):
    seconds = int(date.utcoffset().total_seconds())
    rounded = (abs(seconds) + 30) // 60
    return -rounded if seconds < 0 else rounded


def offset_text(offset):
    if offset == 0:
        return "Z"
    sign = "-" if offset < 0 else "+"
    return f"{sign}{abs(offset) // 60:02}:{abs(offset) % 60:02}"


def iso(date):
    return (f"{date.year:04}-{date.month:02}-{date.day:02}T{date.hour:02}:{date.minute:02}:"
            f"{date.second:02}.{date.microsecond // 1000:03}"
            f"{offset_text(offset_minutes(date))}")


def add_months(date, months):
    total = date.year * 12 + date.month - 1 + months
    year, month = total // 12, total % 12 + 1
    day = min(date.day, calendar.monthrange(year, month)[1])
    return date.replace(year=year, month=month, day=day)


def duration(millis):
    sign = "-" if millis < 0 else ""
    seconds, rest = divmod(abs(millis), 1000)
    if seconds == 0:
        return f"{sign}{rest}ms"
    if seconds < 60:
        return f"{sign}{seconds}s" if rest == 0 else f"{sign}{seconds}.{rest:03}s"
    days, seconds = divmod(seconds, 86400)
    hours, seconds = divmod(seconds, 3600)
    minutes, seconds = divmod(seconds, 60)
    if days:
        return f"{sign}{days}d {hours:02}h {minutes:02}m {seconds:02}s"
    if hours:
        return f"{sign}{hours}h {minutes:02}m {seconds:02}s"
    return f"{sign}{minutes}m {seconds:02}s"


def zone_for(name):
    if name.startswith("CET-1CEST"):
        return POSIX_ZONE
    return zoneinfo.ZoneInfo(name)


def rule_zone(rule):
    """A zone made of a POSIX rule alone: a TZif file without transitions."""
    header = b"TZif2" + bytes(15)
    empty = header + b"".join(n.to_bytes(4, "big") for n in (0, 0, 0, 0, 1, 4))
    block = bytes(6) + b"UTC\0"
    data = empty + block + empty + block + b"\n" + rule.encode() + b"\n"
    with tempfile.TemporaryFile() as file:
        file.write(data)
        file.seek(0)
        return zoneinfo.ZoneInfo.from_file(file)


def local_pair(date, name):
    zone = zone_for(name)
    instant = date.astimezone(UTC)
    shown = instant.astimezone(zone)
    offset = offset_minutes(shown)
    first = iso(instant.astimezone(fixed(offset)))
    # the wall clock of `date` read as a time of the zone (fold 0)
    wall = date.replace(tzinfo=zone)
    moved = wall.astimezone(UTC)
    shown = moved.astimezone(zone)
    offset = offset_minutes(shown)
    # old offsets have seconds; the module works in whole minutes
    if shown.utcoffset() != datetime.timedelta(minutes=offset):
        moved = date.replace(tzinfo=UTC) - datetime.timedelta(minutes=offset)
    second = iso(moved.astimezone(fixed(offset_minutes(moved.astimezone(zone)))))
    return [first, second]


def expected(millis, offset, months, other):
    date = (EPOCH + millis * MILLISECOND).astimezone(fixed(offset))
    utc = date.astimezone(UTC)
    milli = date.microsecond // 1000
    weekday = date.weekday()
    hour12 = (date.hour + 11) % 12 + 1
    text = (f"{DAYS[weekday]}, {date.day} {MONTHS[date.month - 1]} {date.year:04} "
            f"{hour12}:{date.minute:02}:{date.second:02}.{milli:03} "
            f"{'AM' if date.hour < 12 else 'PM'} {offset_text(offset)}")
    short = (f"{date.year % 100:02} {MONTHS[date.month - 1][:3]} {DAYS[weekday][:3]} "
             f"{date.day:02}/{date.month} {date.hour:02} {date.hour} {hour12:02} {date.second} "
             f"{date.second:02} {date.minute} o'clock q")
    http = (f"{DAYS[utc.weekday()][:3]}, {utc.day:02} {MONTHS[utc.month - 1][:3]} {utc.year:04} "
            f"{utc.hour:02}:{utc.minute:02}:{utc.second:02} GMT")
    difference = millis - other
    days = abs(difference) // 86400000
    result = [iso(date), http, text, short, str(millis), str(weekday),
              str(date.timetuple().tm_yday), iso(add_months(date, months)),
              iso(add_months(date, int(months / 7) * 12)),
              iso(date + datetime.timedelta(days=months)),
              iso(date.replace(hour=0, minute=0, second=0, microsecond=0)),
              str(-days if difference < 0 else days),
              str((difference > 0) - (difference < 0)),
              f"{millis}/{offset}", f"{millis - millis % 1000}/0", f"{millis}/{offset}",
              duration(difference)]
    for name in ZONES:
        result.append(str(offset_minutes(utc.astimezone(zoneinfo.ZoneInfo(name)))))
    for name in LOCAL_ZONES:
        result += local_pair(date, name)
    return "|".join(result)


def random_instant(generator):
    # half of the instants where the clocks change often, half anywhere in the years 200 to 9700
    if generator.random() < 0.5:
        return generator.randrange(-4_000_000_000_000, 5_000_000_000_000)
    return generator.randrange(-55_800_000_000_000, 243_900_000_000_000)


def near_transition(generator):
    """An instant within two days of a change of one of the zones."""
    zone = zoneinfo.ZoneInfo(generator.choice(ZONES + LOCAL_ZONES[:2]))
    start = datetime.datetime(generator.randrange(1970, 2090), generator.randrange(1, 13), 1,
                              tzinfo=UTC)
    low, high = start, start + datetime.timedelta(days=200)
    before = low.astimezone(zone).utcoffset()
    if high.astimezone(zone).utcoffset() == before:
        return millis_of(start)
    while high - low > datetime.timedelta(seconds=1):
        middle = low + (high - low) / 2
        if middle.astimezone(zone).utcoffset() == before:
            low = middle
        else:
            high = middle
    return millis_of(high.replace(microsecond=0)) + generator.randrange(-7_300_000, 7_300_000)


def main():
    global POSIX_ZONE
    saqut = str(Path(sys.argv[1]).resolve())
    count = int(sys.argv[2]) if len(sys.argv) > 2 else 100_000
    seed = int(sys.argv[3]) if len(sys.argv) > 3 else 1
    generator = random.Random(seed)
    POSIX_ZONE = rule_zone(LOCAL_ZONES[2])
    cases = []
    for number in range(count):
        millis = near_transition(generator) if number % 4 == 0 else random_instant(generator)
        cases.append((millis, generator.choice([0, 0, 180, -300, 345, -1439, 1439]),
                      generator.randrange(-1200, 1201), random_instant(generator)))
    program = PROGRAM.replace("ZONE_LIST", "[" + ", ".join(f'"{z}"' for z in ZONES) + "]")
    program = program.replace("LOCAL_LIST", "[" + ", ".join(f'"{z}"' for z in LOCAL_ZONES) + "]")
    with tempfile.TemporaryDirectory() as directory:
        source = Path(directory) / "compare.sqt"
        source.write_text(program)
        lines = "".join(" ".join(str(word) for word in case) + "\n" for case in cases)
        run = subprocess.run([saqut, str(source)], input=lines, capture_output=True, text=True)
    output = run.stdout.splitlines()
    if run.returncode != 0 or len(output) != len(cases):
        print(f"the program stopped: exit {run.returncode}, {len(output)} of {len(cases)} lines")
        print("\n".join(output[-3:]) + run.stderr)
        return 1
    failures = 0
    fields = 0
    for case, line in zip(cases, output):
        wanted = expected(*case).split("|")
        found = line.split("|")
        fields += len(wanted)
        if wanted != found:
            failures += 1
            if failures <= 10:
                print("differs for", case)
                for number, (one, two) in enumerate(zip(wanted, found)):
                    if one != two:
                        print(f"  field {number}: python {one!r} saqut {two!r}")
    print(f"{len(cases)} instants, {fields} values, {failures} instants differ (seed {seed})")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
