---
title: "csv"
description: "Read and write tables kept as comma separated text."
---

**CSV** (comma separated values) is a simple text format for tables: one row per line, commas between the values. Spreadsheet programs can save and open it. The `csv` module reads and writes it.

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

- `Result<Csv> parseCsv(text : string)`<br />a table whose first line names the columns
- `Result<Csv> parseCsv(text : string, separator : string)`<br />the same with another separator: one ASCII character other than `"` and line breaks
- `Result<string[][]> parseCsvRecords(text : string)`<br />a text without a line of names; every line is a row
- `Result<string[][]> parseCsvRecords(text : string, separator : string)`<br />the same with another separator

A value in quotes may hold the separator, line breaks and quotes written twice (`""`). Every value is text; no types are guessed, so convert with [`int.parse`](/errors/) and similar.

A `Csv` has:

- `string[] names()`<br />the column names
- `CsvRow[] rows()`<br />the rows without the line of names

A `CsvRow` has:

- `Result<string> get(name : string)`<br />the value in this column; an error when there is no such column
- `bool has(name : string)`<br />is there a column with this name
- `string[] values()`<br />all values, in column order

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

- `Result<Csv> newCsv(names : string[], rows : string[][])`<br />a table from column names and rows
- `string toString()`<br />the table as text

A value is put in quotes only when it has to be. Every line ends with CR and LF, two invisible characters that the CSV standard uses.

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
