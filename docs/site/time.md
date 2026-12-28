---
title: "time"
description: "Clocks, dates, date texts, time zones and durations."
tableOfContents:
  maxHeadingLevel: 4
---

The `time` module has two clocks, a date type, text formats and time zones.

## Quick answers

| I want to… | Use |
|---|---|
| know the date and time now | [`now`](/time/#now), [`utcNow`](/time/#utcnow) |
| measure how long something takes | [`monotonicNanos`](/time/#monotonicnanos) |
| make a date | [`newDate`](/time/#newdate) |
| write a date as text | [`DateTime.format`](/time/#datetimeformat) |
| read a date from text | [`parseIsoDate`](/time/#parseisodate), [`parseDateTime`](/time/#parsedatetime) |
| add days | [`DateTime.addDays`](/time/#datetimeadddays) |

## Dates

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

## Reference

Every name needs an import from `"time"`; methods need none. The calendar is the Gregorian one and there are no leap seconds.

**Error types**: an entry names the `type` of its [error](/errors/).

### now

```saqut signature
DateTime now()
```

This moment in the computer's time zone.

### utcNow

```saqut signature
DateTime utcNow()
```

This moment in UTC.

### newDate

```saqut signature
Result<DateTime> newDate(
    year : int,
    month : int,
    day : int
)
```

Midnight UTC of a day.

**Parameters**

- **year** (`int`): 1 to 9999
- **month** (`int`): 1 to 12
- **day** (`int`): a day that exists in that month

**Errors**: The day does not exist, or a number is out of range.

**Error type**: `InvalidArgument`.

### newDateTime

```saqut signature
Result<DateTime> newDateTime(
    year : int,
    month : int,
    day : int,
    hour : int,
    minute : int,
    second : int
)
Result<DateTime> newDateTime(
    year : int,
    month : int,
    day : int,
    hour : int,
    minute : int,
    second : int,
    millisecond : int
)
Result<DateTime> newDateTime(
    year : int,
    month : int,
    day : int,
    hour : int,
    minute : int,
    second : int,
    millisecond : int,
    offset : int
)
```

A date and a time of day.

**Parameters**

- **year** (`int`): 1 to 9999
- **month** (`int`): 1 to 12
- **day** (`int`): a day that exists in that month
- **hour** (`int`): 0 to 23
- **minute** (`int`): 0 to 59
- **second** (`int`): 0 to 59
- **millisecond** (`int`): 0 to 999; the default is 0
- **offset** (`int`): minutes east of UTC, at most 23:59 either way; the default is 0

**Errors**: The day does not exist, or a number is out of range.

**Error type**: `InvalidArgument`.

### DateTime

```saqut signature
struct DateTime {
    year : int;
    month : int;
    day : int;
    hour : int;
    minute : int;
    second : int;
    millisecond : int;
    offset : int;
}
```

A date and a time of day, as a clock at a fixed `offset` from UTC shows it. In a value you build or change by hand, a number outside its range counts into the next larger unit (month 13 is January of the next year).

**Fields**

- **year** (`int`): the year
- **month** (`int`): 1 to 12
- **day** (`int`): day of the month
- **hour** (`int`): 0 to 23
- **minute** (`int`): 0 to 59
- **second** (`int`): 0 to 59
- **millisecond** (`int`): 0 to 999
- **offset** (`int`): minutes east of UTC; `+03:00` is 180

#### DateTime.toMillis

```saqut signature
long toMillis()
```

The moment as milliseconds since 1970 UTC.

#### DateTime.weekday

```saqut signature
Weekday weekday()
```

The day of the week, a [`Weekday`](/time/#weekday).

#### DateTime.dayOfYear

```saqut signature
int dayOfYear()
```

The number of the day in its year, 1 to 366.

#### DateTime.addMillis

```saqut signature
DateTime addMillis(millis : long)
```

A new value that many milliseconds later; negative goes back. Like all the `add` methods it keeps the offset.

**Parameters**

- **millis** (`long`): milliseconds to add

#### DateTime.addDays

```saqut signature
DateTime addDays(days : int)
```

Later by days of 24 hours.

**Parameters**

- **days** (`int`): days to add

#### DateTime.addMonths

```saqut signature
DateTime addMonths(months : int)
```

The same day and time `months` later. A day the new month does not have becomes its last one: January 31 plus one month is February 28 or 29.

**Parameters**

- **months** (`int`): months to add

#### DateTime.addYears

```saqut signature
DateTime addYears(years : int)
```

The same day and time years later; February 29 plus one year is February 28.

**Parameters**

- **years** (`int`): years to add

#### DateTime.startOfDay

```saqut signature
DateTime startOfDay()
```

00:00 of the same day, at the same offset.

#### DateTime.format

```saqut signature
string format(pattern : string)
string format(
    pattern : string,
    names : DateNames
)
```

Writes the value as text following a pattern; the letters are listed under [Writing a date as text](/time/#writing-a-date-as-text).

**Parameters**

- **pattern** (`string`): for example `yyyy-MM-dd`
- **names** (`DateNames`): other names for months and days; the default is English

#### DateTime.toIsoString

```saqut signature
string toIsoString()
```

The form `2026-12-25T13:04:05.000+03:00` (RFC 3339), `Z` for UTC.

#### DateTime.toString

```saqut signature
string toString()
```

The same text as [`DateTime.toIsoString`](/time/#datetimetoisostring); `print(date)` writes it.

#### DateTime.toHttpDate

```saqut signature
string toHttpDate()
```

The form of web headers, always in GMT: `Sun, 06 Nov 1994 08:49:37 GMT`.

#### DateTime.toLocal

```saqut signature
DateTime toLocal()
```

The same moment as the computer's zone shows it.

#### DateTime.toUtc

```saqut signature
DateTime toUtc()
```

The same moment in UTC.

#### DateTime.withLocalOffset

```saqut signature
DateTime withLocalOffset()
```

Keeps the date and clock reading and treats them as local time. A time the clock skips moves forward by the gap; of a time shown twice the earlier one is taken.

### parseIsoDate

```saqut signature
Result<DateTime> parseIsoDate(text : string)
```

Reads `2026-12-25T13:04:05.5+03:00`, or a date alone (midnight UTC). A time needs its seconds and its offset.

**Parameters**

- **text** (`string`): the text to read

**Errors**: The text has another form or names a date that does not exist. The message says where.

**Error type**: `InvalidData`.

### nowMillis

```saqut signature
long nowMillis()
```

Wall clock time: milliseconds since 1970-01-01 UTC. It can jump when the clock is set.

### monotonicNanos

```saqut signature
long monotonicNanos()
```

A clock for measuring durations, in nanoseconds. It never goes back.

### Weekday

```saqut signature
enum Weekday {
    Monday,
    Tuesday,
    Wednesday,
    Thursday,
    Friday,
    Saturday,
    Sunday
}
```

The days of the week; `Monday as int` is 0.

**Values**

- **Monday**: first day
- **Tuesday**: second day
- **Wednesday**: third day
- **Thursday**: fourth day
- **Friday**: fifth day
- **Saturday**: sixth day
- **Sunday**: seventh day

### fromMillis

```saqut signature
DateTime fromMillis(millis : long)
DateTime fromMillis(
    millis : long,
    offset : int
)
```

The moment `millis` milliseconds after 1970, in UTC or as a clock `offset` minutes east shows it.

**Parameters**

- **millis** (`long`): milliseconds since 1970
- **offset** (`int`): minutes east of UTC; the default is 0

### isLeapYear

```saqut signature
bool isLeapYear(year : int)
```

Says whether the year has a February 29.

**Parameters**

- **year** (`int`): the year

### daysInMonth

```saqut signature
int daysInMonth(year : int, month : int)
```

The number of days of a month, 28 to 31.

**Parameters**

- **year** (`int`): the year
- **month** (`int`): the month

### differenceMillis

```saqut signature
long differenceMillis(
    a : DateTime,
    b : DateTime
)
```

`a - b` in milliseconds; positive when `a` is later.

**Parameters**

- **a** (`DateTime`): the first moment
- **b** (`DateTime`): the second moment

### differenceDays

```saqut signature
long differenceDays(
    a : DateTime,
    b : DateTime
)
```

The whole periods of 24 hours in `a - b`, rounded toward 0. For calendar days compare the [`DateTime.startOfDay`](/time/#datetimestartofday) of both.

**Parameters**

- **a** (`DateTime`): the first moment
- **b** (`DateTime`): the second moment

### compare

```saqut signature
int compare(a : DateTime, b : DateTime)
```

-1, 0 or 1: `a` is earlier than, the same moment as, or later than `b`. Offsets do not matter.

**Parameters**

- **a** (`DateTime`): the first moment
- **b** (`DateTime`): the second moment

### DateNames

```saqut signature
struct DateNames {
    months : string[];
    shortMonths : string[];
    weekdays : string[];
    shortWeekdays : string[];
    dayPeriods : string[];
}
```

The names a pattern writes and reads.

**Fields**

- **months** (`string[]`): 12 month names (`MMMM`)
- **shortMonths** (`string[]`): 12 short names (`MMM`)
- **weekdays** (`string[]`): 7 day names from Monday (`EEEE`)
- **shortWeekdays** (`string[]`): 7 short names (`EEE`)
- **dayPeriods** (`string[]`): the two halves of the day (`a`)

**Errors**: A list that is too short panics when the missing name is needed.

### englishDateNames

```saqut signature
DateNames englishDateNames()
```

The English names, to use or to change.

### parseHttpDate

```saqut signature
Result<DateTime> parseHttpDate(
    text : string
)
```

Reads the date of a web header, including the two old forms.

**Parameters**

- **text** (`string`): the text to read

**Errors**: The text is not such a date, or the day of the week does not fit the date.

**Error type**: `InvalidData`.

### parseDateTime

```saqut signature
Result<DateTime> parseDateTime(
    text : string,
    pattern : string
)
Result<DateTime> parseDateTime(
    text : string,
    pattern : string,
    names : DateNames
)
```

Reads a text written with a pattern of [`DateTime.format`](/time/#datetimeformat); the whole text must match. Parts the pattern does not have come from 1970-01-01 00:00 UTC.

**Parameters**

- **text** (`string`): the text to read
- **pattern** (`string`): the form of the text
- **names** (`DateNames`): other names; the default is English

**Errors**: The text does not match, the date does not exist, the parts contradict each other, a quote in the pattern is not closed, or `h` is used without `a`.

**Error type**: `InvalidArgument` for a pattern with an open quote, or with `h` and no `a`; `InvalidData` when the text is wrong.

### localOffset

```saqut signature
int localOffset(millis : long)
```

The offset of the computer's zone at that moment, in minutes.

**Parameters**

- **millis** (`long`): milliseconds since 1970

### zoneOffset

```saqut signature
Result<int> zoneOffset(
    name : string,
    millis : long
)
```

The offset of a named zone at that moment, in minutes.

**Parameters**

- **name** (`string`): a zone such as `Europe/Istanbul`
- **millis** (`long`): milliseconds since 1970

**Errors**: There is no such zone, or the name has `..` or starts with `/`.

**Error type**: `NotFound` for an unknown zone, `InvalidArgument` for a name with `..` or a leading `/`, `InvalidData` for a damaged zone file.

### formatDuration

```saqut signature
string formatDuration(millis : long)
```

A length of time for people: `345ms`, `2m 03s`, `1h 02m 03s`. From one minute on milliseconds are left out.

**Parameters**

- **millis** (`long`): the duration in milliseconds

## The two clocks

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

## Writing a date as text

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

## Reading a date from text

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
zoneOffset "Mars/Base": unknown time zone
```

For the computer's own zone:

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
