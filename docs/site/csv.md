---
title: "csv"
description: "Read and write tables kept as comma separated text."
tableOfContents:
  maxHeadingLevel: 4
---

**CSV** (comma separated values) is a simple text format for tables: one row per line, commas between the values. Spreadsheet programs can save and open it. The `csv` module reads and writes it.

## Reference

Names need an import from `"csv"`; methods need none. Every value is text: no types are guessed.

**Error types**: an entry names the `type` of its [error](/errors/).

### parseCsv

```saqut signature
Result<Csv> parseCsv(text : string)
Result<Csv> parseCsv(
    text : string,
    separator : string
)
```

Reads a table whose first line names the columns. A value in quotes may hold the separator, line breaks and doubled quotes (`""`).

**Parameters**

- **text** (`string`): the CSV text
- **separator** (`string`): one ASCII character other than `"` and line breaks; the default is `,`

**Errors**: The text is empty or malformed, rows differ in length, or a column name is empty or repeated. The message names the line and column. Another separator than allowed is an error too.

**Error type**: `InvalidData` for a wrong text, `InvalidArgument` for a wrong separator.

### Csv

```saqut signature
struct Csv {
    header : CsvHeader;
    records : CsvRow[];
}
```

A table: column names and rows.

**Fields**

- **header** (`CsvHeader`): used by the module; do not change
- **records** (`CsvRow[]`): used by the module; do not change

#### Csv.names

```saqut signature
string[] names()
```

The column names, in order.

#### Csv.rows

```saqut signature
CsvRow[] rows()
```

The rows, without the line of names.

#### Csv.toString

```saqut signature
string toString()
```

The table as text: `,` between values, CRLF (two invisible characters) after every line. A value is quoted only when it has to be.

### CsvRow

```saqut signature
struct CsvRow {
    header : CsvHeader;
    fields : string[];
}
```

One row: a value for every column.

**Fields**

- **header** (`CsvHeader`): used by the module; do not change
- **fields** (`string[]`): used by the module; do not change

#### CsvRow.get

```saqut signature
Result<string> get(name : string)
```

The value in the column of this name.

**Parameters**

- **name** (`string`): column name

**Errors**: There is no such column.

**Error type**: `NotFound`.

#### CsvRow.has

```saqut signature
bool has(name : string)
```

Says whether there is a column with this name.

**Parameters**

- **name** (`string`): column name

#### CsvRow.values

```saqut signature
string[] values()
```

All values of the row, in column order.

### parseCsvRecords

```saqut signature
Result<string[][]> parseCsvRecords(
    text : string
)
Result<string[][]> parseCsvRecords(
    text : string,
    separator : string
)
```

Reads a text without a line of names; every line is a row. All rows must have as many fields as the first.

**Parameters**

- **text** (`string`): the CSV text
- **separator** (`string`): one ASCII character other than `"` and line breaks; the default is `,`

**Errors**: The text is empty or malformed, or rows differ in length.

**Error type**: `InvalidData` for a wrong text, `InvalidArgument` for a wrong separator.

### newCsv

```saqut signature
Result<Csv> newCsv(
    names : string[],
    rows : string[][]
)
```

Makes a table from column names and rows, to be written with [`Csv.toString`](/csv/#csvtostring).

**Parameters**

- **names** (`string[]`): column names
- **rows** (`string[][]`): the rows of values

**Errors**: No column, an empty or repeated name, or a row with another number of values.

**Error type**: `InvalidArgument`.

## First example

```saqut title="first.sqt"
import { parseCsv, Csv, CsvRow } from "csv";

Result<void> work() {
    let table : Csv = parseCsv("name,city\nAda,London\nKim,Izmir\n")?;
    for (const row : CsvRow in table.rows()) {
        print(row.get("name")? + " lives in " + row.get("city")?);
    }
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
Ada lives in London
Kim lives in Izmir
```

The first line holds the column names. `rows` gives the other lines, and `get` finds a value by its column name.

## Reading

```saqut title="row.sqt"
import { parseCsv, Csv, CsvRow } from "csv";

Result<void> work() {
    let table : Csv = parseCsv("name;note\n\"Turing; Alan\";\"said \"\"hi\"\"\"\n", ";")?;
    print(table.names().join(" | "));
    let row : CsvRow = table.rows()[0];
    print(row.values().join(" | "));
    print(row.has("note").toString());
    print(row.has("age").toString());
    print(row.get("age") ?? "no such column");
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
name | note
Turing; Alan | said "hi"
true
false
no such column
```

```saqut title="records.sqt"
import { parseCsvRecords } from "csv";

Result<void> work() {
    let lines : string[][] = parseCsvRecords("1,2\n3,4\n")?;
    print(lines.length);
    print(lines[1][0]);
    let tabbed : string[][] = parseCsvRecords("a\tb\n", "\t")?;
    print(tabbed[0].join(" + "));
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
2
3
a + b
```

## Writing

```saqut title="write.sqt"
import { newCsv, Csv } from "csv";

Result<void> work() {
    let rows : string[][] = [["pen", "2"], ["paper, A4", "5"]];
    let table : Csv = newCsv(["item", "count"], rows)?;
    print(table.toString());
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
item,count
pen,2
"paper, A4",5

```

## When the text is wrong

Reading is strict. The error names the line and the column.

```saqut title="bad.sqt"
import { parseCsv, newCsv, Csv } from "csv";

void show(text : string) {
    let table : Csv = parseCsv(text) catch e {
        print(e.message);
        return;
    };
    print(table.rows().length);
}

int main() {
    show("a,b\n1\n");
    show("a,a\n");
    show("");
    let made : Result<Csv> = newCsv(["a"], [["1", "2"]]);
    let none : Csv = made catch e {
        print(e.message);
        return 0;
    };
    return 0;
}
```

```text output
line 2, column 1: expected 2 fields as in the first line, found 1
line 1, column 3: expected a new column name, found "a" a second time
line 1, column 1: expected a line of column names, found the end of the text
newCsv: row 1 has a length of 2, the number of columns is 1
```

## Exercise

Add up the `count` column of a table.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
import { parseCsv, Csv, CsvRow } from "csv";

Result<int> total(text : string) {
    let table : Csv = parseCsv(text)?;
    let sum : int = 0;
    for (const row : CsvRow in table.rows()) {
        sum += int.parse(row.get("count")?)?;
    }
    return sum;
}

int main() {
    print(total("item,count\npen,2\npaper,5\n") ?? -1);
    return 0;
}
```

```text output
7
```

</details>
