---
title: "time"
description: "Clocks, dates, date texts, time zones and durations."
---

The `time` module has two clocks, a date type, text formats and time zones.

## The two clocks

- `long nowMillis()`<br />wall clock time, in milliseconds since the start of 1970 (UTC)
- `long monotonicNanos()`<br />a clock for measuring durations, in nanoseconds

The **wall clock** tells what time it is and can be changed, for example when the computer's clock is corrected. The **monotonic** clock never goes back, so use it to measure how long something takes: read it twice and subtract.

```saqut title="use.sqt"
import { nowMillis, monotonicNanos } from "time";

int main() {
    let start : long = monotonicNanos();
    let total : long = 0;
    for (let i = 0; i < 1000; i += 1) {
        total += i as long;
    }
    let elapsed : long = monotonicNanos() - start;
    print(total.toString());
    print((elapsed >= 0).toString());

    let now : long = nowMillis();
    print((now > 1700000000000).toString());
    return 0;
}
```

```text output
499500
true
true
```

The times themselves differ on every run.

## Dates

A `DateTime` is a date and a time of day. Its fields are `year`, `month`, `day`, `hour`, `minute`, `second`, `millisecond` and `offset`. The **offset** says how far the clock is from UTC, in minutes; east is positive, so `180` means `+03:00`. **UTC** is the common reference time of the world.

- `Result<DateTime> newDate(year, month, day)`<br />midnight UTC; an error for a day that does not exist or a year outside 1 to 9999
- `Result<DateTime> newDateTime(year, month, day, hour, minute, second)`
- `Result<DateTime> newDateTime(..., second, millisecond)`
- `Result<DateTime> newDateTime(..., second, millisecond, offset)`
- `Weekday weekday()`<br />`Monday` to `Sunday`; `Monday as int` is 0
- `int dayOfYear()`<br />1 to 366

```saqut title="date.sqt"
import { newDate, newDateTime, DateTime, Weekday } from "time";

Result<void> work() {
    let day : DateTime = newDate(2026, 12, 25)?;
    print(day.year);
    print(day.month);
    print(day.day);
    print(day.weekday() == Weekday.Friday);
    print(day.dayOfYear());
    let meeting : DateTime = newDateTime(2026, 12, 25, 13, 30, 0)?;
    print(meeting.toString());
    let precise : DateTime = newDateTime(2026, 12, 25, 13, 30, 5, 250)?;
    print(precise.toIsoString());
    let abroad : DateTime = newDateTime(2026, 12, 25, 13, 30, 0, 0, 180)?;
    print(abroad.toIsoString());
    newDate(2026, 2, 30)?;
    return;
}

int main() {
    work() catch e {
        print(e.message);
    };
    return 0;
}
```

```text output
2026
12
25
true
359
2026-12-25T13:30:00.000Z
2026-12-25T13:30:05.250Z
2026-12-25T13:30:00.000+03:00
expected a day from 1 to 28 for month 2 of 2026, found 30
```

`print` of a date, `toString()` and `toIsoString()` give the same text.

## Writing a date as text

- `string format(pattern : string)`
- `string format(pattern : string, names : DateNames)`<br />with other names for months and days
- `DateNames englishDateNames()`
- `string toIsoString()`, `string toString()`<br />the form `2026-12-25T13:04:05.000+03:00` (RFC 3339, ISO 8601)
- `string toHttpDate()`<br />the form used in web headers, always in GMT

In a pattern, a run of one letter stands for a part of the date:

| Letters | Part |
|---|---|
| `yyyy`, `yy` | year, last two digits |
| `M`, `MM`, `MMM`, `MMMM` | month: number, short name, name |
| `d`, `dd` | day of the month |
| `EEE`, `EEEE` | day of the week |
| `H`, `HH` / `h`, `hh` | hour 0 to 23 / 1 to 12 |
| `m`, `mm`, `s`, `ss`, `SSS` | minute, second, millisecond |
| `a` | AM or PM |
| `XXX` | offset such as `+03:00`, or `Z` for UTC |

Text between single quotes is written as it is; `''` is one quote.

```saqut title="format.sqt"
import { newDateTime, englishDateNames, DateTime, DateNames } from "time";

Result<void> work() {
    let when : DateTime = newDateTime(2026, 3, 5, 14, 7, 9)?;
    print(when.format("dd.MM.yyyy HH:mm:ss"));
    print(when.format("d MMMM yyyy, EEEE"));
    print(when.format("EEE d MMM yy"));
    print(when.format("h:mm a 'o''clock' XXX"));

    let names : DateNames = englishDateNames();
    names.months[2] = "Mart";
    print(when.format("d MMMM", names));
    print(when.toHttpDate());
    return;
}

int main() {
    work() catch e {
        print(e.message);
    };
    return 0;
}
```

```text output
05.03.2026 14:07:09
5 March 2026, Thursday
Thu 5 Mar 26
2:07 PM o'clock Z
5 Mart
Thu, 05 Mar 2026 14:07:09 GMT
```

`DateNames` holds `months`, the days from Monday and the two halves of the day, so you can replace them with names of another language.

## Reading a date from text

- `Result<DateTime> parseIsoDate(text : string)`<br />`2026-12-25T13:04:05+03:00`, or a date alone (midnight UTC)
- `Result<DateTime> parseHttpDate(text : string)`<br />the date of a web header
- `Result<DateTime> parseDateTime(text : string, pattern : string)`<br />the pattern is that of `format`; the whole text must match
- `Result<DateTime> parseDateTime(text : string, pattern : string, names : DateNames)`

Parts that the pattern does not have are taken from 1970-01-01 00:00 UTC.

```saqut title="parse.sqt"
import { parseIsoDate, parseHttpDate, parseDateTime, englishDateNames, DateTime } from "time";

Result<void> work() {
    let iso : DateTime = parseIsoDate("2026-12-25T13:04:05+03:00")?;
    print(iso.hour);
    print(iso.offset);
    print(parseIsoDate("2026-12-25")?.toString());
    print(parseHttpDate("Sun, 06 Nov 1994 08:49:37 GMT")?.toString());
    print(parseDateTime("05.03.2026 14:07", "dd.MM.yyyy HH:mm")?.toString());
    print(parseDateTime("5 March 2026", "d MMMM yyyy", englishDateNames())?.toString());
    parseIsoDate("25/12/2026")?;
    return;
}

int main() {
    work() catch e {
        print(e.message);
    };
    return 0;
}
```

```text output
13
180
2026-12-25T00:00:00.000Z
1994-11-06T08:49:37.000Z
2026-03-05T14:07:00.000Z
2026-03-05T00:00:00.000Z
parseIsoDate: line 1, column 3: expected a digit, found `/`
```

## Calculating

- `addMillis(n)`, `addDays(n)`, `addMonths(n)`, `addYears(n)`<br />a new `DateTime`; January 31 plus one month is February 28 or 29
- `startOfDay()`<br />00:00 of the same day
- `long toMillis()`<br />the moment as milliseconds since 1970
- `long differenceMillis(a, b)`, `long differenceDays(a, b)`<br />`a - b`
- `int compare(a, b)`<br />-1, 0 or 1; offsets do not matter
- `bool isLeapYear(year)`, `int daysInMonth(year, month)`
- `string formatDuration(millis)`<br />a length of time for people: `345ms`, `2m 03s`, `1h 02m 03s`

```saqut title="math.sqt"
import { newDate, compare, differenceMillis, differenceDays, isLeapYear, daysInMonth, formatDuration, DateTime } from "time";

Result<void> work() {
    let start : DateTime = newDate(2026, 1, 31)?;
    print(start.addMonths(1).toString());
    print(start.addDays(1).toString());
    print(start.addYears(1).toString());
    print(start.addMillis(90000).toString());
    print(start.addMillis(90000).startOfDay().toString());

    let end : DateTime = newDate(2026, 3, 1)?;
    print(differenceDays(end, start).toString());
    print(differenceMillis(end, start).toString());
    print(compare(start, end));
    print(isLeapYear(2028).toString());
    print(daysInMonth(2028, 2));
    print(formatDuration(345));
    print(formatDuration(3723000));
    return;
}

int main() {
    work() catch e {
        print(e.message);
    };
    return 0;
}
```

```text output
2026-02-28T00:00:00.000Z
2026-02-01T00:00:00.000Z
2027-01-31T00:00:00.000Z
2026-01-31T00:01:30.000Z
2026-01-31T00:00:00.000Z
29
2505600000
-1
true
29
345ms
1h 02m 03s
```

## Time zones

- `DateTime fromMillis(millis)`<br />that moment in UTC
- `DateTime fromMillis(millis, offset)`<br />that moment as a clock `offset` minutes east shows it
- `Result<int> zoneOffset(name : string, millis : long)`<br />the offset of a named zone such as `Europe/Istanbul` at that moment
- `int localOffset(millis : long)`<br />the offset of the computer's zone

The zones come from the files in `/usr/share/zoneinfo` and follow the `TZ` variable.

```saqut title="zone.sqt"
import { fromMillis, newDateTime, zoneOffset, DateTime } from "time";

Result<void> work() {
    print(fromMillis(0).toString());
    print(fromMillis(0, 180).toString());
    let noon : DateTime = newDateTime(2026, 7, 1, 12, 0, 0)?;
    print(noon.toMillis().toString());
    let offset : int = zoneOffset("Europe/Istanbul", noon.toMillis())?;
    print(offset);
    print(fromMillis(noon.toMillis(), offset).toString());
    zoneOffset("Mars/Base", 0)?;
    return;
}

int main() {
    work() catch e {
        print(e.message);
    };
    return 0;
}
```

```text output
1970-01-01T00:00:00.000Z
1970-01-01T03:00:00.000+03:00
1782907200000
180
2026-07-01T15:00:00.000+03:00
zoneOffset "Mars/Base": readFile "/usr/share/zoneinfo/Mars/Base": No such file or directory
```

For the computer's own zone:

- `DateTime now()`, `DateTime utcNow()`<br />this moment, local or UTC
- `toLocal()`, `toUtc()`<br />the same moment shown in the other zone
- `withLocalOffset()`<br />keeps the date and clock reading and treats them as local time

`now`, `utcNow` and the other functions are imported; `toLocal`, `toUtc` and `withLocalOffset` are members of `DateTime` and are called on a value.

```saqut title="now.sqt"
import { now, utcNow, localOffset, nowMillis, DateTime } from "time";

int main() {
    let here : DateTime = now();
    let world : DateTime = utcNow();
    print((world.offset == 0).toString());
    print((here.offset == localOffset(nowMillis())).toString());
    print((world.toLocal().offset == here.offset).toString());
    print((here.toUtc().offset == 0).toString());
    print((here.withLocalOffset().hour == here.hour).toString());
    return 0;
}
```

```text output
true
true
true
true
true
```

The repository's `examples/calendar.sqt` writes the calendar of a month.

## Exercise

How many days are there from 25 December 2026 to 1 January 2027?

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
import { newDate, differenceDays, DateTime } from "time";

int main() {
    let start : DateTime = newDate(2026, 12, 25) catch e {
        print(e.message);
        return 1;
    };
    let end : DateTime = newDate(2027, 1, 1) catch e {
        print(e.message);
        return 1;
    };
    print(differenceDays(end, start).toString());
    return 0;
}
```

```text output
7
```

</details>
