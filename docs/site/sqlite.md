---
title: "sqlite"
description: "A database in one file, through the SQLite library."
---

The `sqlite` module stores data in a database file, or in memory with the name `":memory:"`. It needs the C library SQLite 3 (`libsqlite3.so.0`) on the machine that runs the program. The release package brings a copy for `saqut run`.

```saqut title="people.sqt"
import { openDatabase, value, Database, Rows } from "sqlite";

Result<void> work() {
    let db : Database = openDatabase(":memory:")?;
    db.execute("create table person (name text, age int)", [])?;
    db.execute("insert into person values (?, ?)", [value("Ada"), value(36)])?;
    let rows : Rows = db.query("select name, age from person", [])?;
    while (rows.next()?) {
        print(rows.getText(0)? + " " + (rows.getInt(1)? as string));
    }
    db.close();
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
Ada 36
```

Never build SQL text from data. Write `?` where a value goes and give the values in the list.

## The database

- `Result<Database> openDatabase(path : string)`<br />opens the file, or creates it
- `Result<int> execute(sql : string, values : Value[])`<br />runs one statement, gives the number of changed rows
- `Result<Rows> query(sql : string, values : Value[])`<br />runs one statement, gives its rows
- `Result<void> transaction(work : Result<void>())`<br />keeps everything `work` did, or nothing when it fails
- `Result<long> lastInsertId()`<br />the number of the last inserted row
- `void close()`

## Values

- `Value value(x)`<br />for an `int`, `long`, `double`, `string` or `byte[]`
- `Value nullValue()`<br />SQL `NULL`

## Rows

- `Result<bool> next()`<br />goes to the next row; `false` after the last
- `Result<int> getInt(column : int)`, and `getLong`, `getDouble`, `getText`, `getBytes`
- `Result<bool> isNull(column : int)`
- `Result<ColumnType> columnType(column : int)`
- `Result<int> columnCount()`, `Result<string> columnName(column : int)`
- `void close()`

A failure carries SQLite's message, and its result code in `Error.code`. A database stays in the thread that opened it.
