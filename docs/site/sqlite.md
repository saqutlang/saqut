---
title: "sqlite"
description: "A database in one file, through the SQLite library."
tableOfContents:
  maxHeadingLevel: 4
---

A **database** keeps data in tables, and you ask for it with the SQL language. SQLite is a database in a single file: there is no server to start. The `sqlite` module opens such a file, or a database in memory with the name `":memory:"`.

## Reference

Every name needs an import from `"sqlite"`; methods need none.

**Error types**: a failure carries SQLite's message, and SQLite's result code as text in `e.code`. The type follows the code:

| What happened | `type` |
|---|---|
| wrong SQL, wrong position | `InvalidArgument` |
| a primary key or unique value exists | `AlreadyExists` |
| another constraint, a damaged file | `InvalidData` |
| the database stayed locked | `TimedOut` |
| no permission, read only | `PermissionDenied` |
| the file cannot be opened | `NotFound` |
| anything else | `Other` |

A database stays in the thread that opened it.

### openDatabase

```saqut signature
Result<Database> openDatabase(path : string)
```

Opens the file, or creates it. A locked database is waited for up to 5 seconds.

**Parameters**

- **path** (`string`): the file, or `":memory:"`

**Returns**: a [`Database`](/sqlite/#database).

**Errors**: The file cannot be opened.

**Error type**: The library's reason decides it; see the table above.

### Database

```saqut signature
class Database {}
```

An open database. Made by `openDatabase`.

#### Database.execute

```saqut signature
Result<int> execute(
    sql : string,
    values : Value[]
)
```

Runs one statement to its end and gives the number of changed rows. Rows that it produces are dropped.

**Parameters**

- **sql** (`string`): exactly one SQL statement
- **values** (`Value[]`): one value for each `?`, in order; `[]` when there is none

**Returns**: the number of changed rows.

**Errors**: The database is closed, the SQL is wrong or holds more than one statement, the number of values does not match the `?` marks, or SQLite refuses.

**Error type**: The library's reason decides it; see the table above.

#### Database.query

```saqut signature
Result<Rows> query(
    sql : string,
    values : Value[]
)
```

Runs one statement and gives its rows.

**Parameters**

- **sql** (`string`): exactly one SQL statement
- **values** (`Value[]`): one value for each `?`, in order; `[]` when there is none

**Returns**: [`Rows`](/sqlite/#rows).

**Errors**: The database is closed, the SQL is wrong or holds more than one statement, the number of values does not match the `?` marks, or SQLite refuses.

**Error type**: The library's reason decides it; see the table above.

#### Database.transaction

```saqut signature
Result<void> transaction(
    work : Result<void>()
)
```

Runs `work` as one unit: everything it did is kept, or, when it returns an error, nothing. A transaction inside another is refused.

**Parameters**

- **work** (`Result<void>()`): the statements to run

**Errors**: The error of `work`, or of starting or finishing the transaction.

**Error type**: The library's reason decides it; see the table above.

#### Database.lastInsertId

```saqut signature
Result<long> lastInsertId()
```

The row number that SQLite gave to the last inserted row.

**Returns**: the number.

**Errors**: The database is closed.

**Error type**: `Closed`.

#### Database.close

```saqut signature
void close()
```

Closes the database and the rows that are still open. A second call does nothing.

### Rows

```saqut signature
class Rows {}
```

The rows of a query. Call `next` before reading the first one.

#### Rows.next

```saqut signature
Result<bool> next()
```

Goes to the next row.

**Returns**: `false` after the last row.

**Errors**: The rows are closed, or SQLite fails.

**Error type**: `Closed` for closed rows, otherwise by the table above.

#### Rows.columnCount

```saqut signature
Result<int> columnCount()
```

The number of columns.

**Returns**: the number.

**Errors**: The rows are closed.

**Error type**: `Closed`.

#### Rows.columnName

```saqut signature
Result<string> columnName(column : int)
```

The name of a column.

**Parameters**

- **column** (`int`): the column, starting at 0

**Returns**: the name.

**Errors**: The rows are closed or there is no such column.

**Error type**: `Closed` or `InvalidArgument`.

#### Rows.columnType

```saqut signature
Result<ColumnType> columnType(column : int)
```

The type of the value in the current row.

**Parameters**

- **column** (`int`): the column, starting at 0

**Returns**: a [`ColumnType`](/sqlite/#columntype).

**Errors**: The rows are closed, there is no current row or no such column.

**Error type**: `Closed` or `InvalidArgument`.

#### Rows.isNull

```saqut signature
Result<bool> isNull(column : int)
```

Whether the value is SQL `NULL`.

**Parameters**

- **column** (`int`): the column, starting at 0

**Returns**: `true` for `NULL`.

**Errors**: As for `columnType`.

**Error type**: `Closed` or `InvalidArgument`.

#### Rows.getInt

```saqut signature
Result<int> getInt(column : int)
```

The value as an `int`. It must be an integer that fits.

**Parameters**

- **column** (`int`): the column, starting at 0

**Returns**: the value.

**Errors**: The rows are closed, there is no current row, there is no such column, or the value is `NULL` or of another type.

**Error type**: `Closed` for closed rows, `InvalidArgument` without a current row or column, `InvalidData` for another type.

#### Rows.getLong

```saqut signature
Result<long> getLong(column : int)
```

The value as a `long`.

**Parameters**

- **column** (`int`): the column, starting at 0

**Returns**: the value.

**Errors**: The rows are closed, there is no current row, there is no such column, or the value is `NULL` or of another type.

**Error type**: `Closed` for closed rows, `InvalidArgument` without a current row or column, `InvalidData` for another type.

#### Rows.getDouble

```saqut signature
Result<double> getDouble(column : int)
```

The value as a `double`. An integer column is accepted too.

**Parameters**

- **column** (`int`): the column, starting at 0

**Returns**: the value.

**Errors**: The rows are closed, there is no current row, there is no such column, or the value is `NULL` or of another type.

**Error type**: `Closed` for closed rows, `InvalidArgument` without a current row or column, `InvalidData` for another type.

#### Rows.getText

```saqut signature
Result<string> getText(column : int)
```

The text value. Zero bytes are kept.

**Parameters**

- **column** (`int`): the column, starting at 0

**Returns**: the value.

**Errors**: The rows are closed, there is no current row, there is no such column, or the value is `NULL` or of another type.

**Error type**: `Closed` for closed rows, `InvalidArgument` without a current row or column, `InvalidData` for another type.

#### Rows.getBytes

```saqut signature
Result<byte[]> getBytes(column : int)
```

The binary value (a blob).

**Parameters**

- **column** (`int`): the column, starting at 0

**Returns**: the value.

**Errors**: The rows are closed, there is no current row, there is no such column, or the value is `NULL` or of another type.

**Error type**: `Closed` for closed rows, `InvalidArgument` without a current row or column, `InvalidData` for another type.

#### Rows.close

```saqut signature
void close()
```

Ends the query before its last row. A second call does nothing.

### value

```saqut signature
Value value(number : int)
Value value(number : long)
Value value(number : double)
Value value(text : string)
Value value(data : byte[])
```

A value for a `?` mark, made from an `int`, `long`, `double`, `string` or `byte[]`.

**Parameters**

- **number** (`int`): a whole number; also `long` and `double`
- **text** (`string`): a text
- **data** (`byte[]`): binary data

**Returns**: a [`Value`](/sqlite/#value-class).

### nullValue

```saqut signature
Value nullValue()
```

The value for SQL `NULL`.

**Returns**: a `Value`.

### Value class

```saqut signature
class Value {}
```

What goes to a `?` mark. Make it with `value` or `nullValue`; the methods read it back.

#### Value.type

```saqut signature
ColumnType type()
```

The kind of the value.

#### Value.integer

```saqut signature
long integer()
```

The integer, or 0 for another kind.

#### Value.real

```saqut signature
double real()
```

The number with a point, or 0.0 for another kind.

#### Value.bytes

```saqut signature
byte[] bytes()
```

The bytes of a text or blob, else empty.

### ColumnType

```saqut signature
enum ColumnType {
    Integer,
    Real,
    Text,
    Blob,
    Null
}
```

The kind of a value in the database.

**Values**

- **Integer**: a whole number
- **Real**: a number with a point
- **Text**: text
- **Blob**: binary data
- **Null**: no value

## First example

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

A statement without `?` marks still takes the list: write an empty one, `db.execute(sql, [])`.

**Never build SQL text from data.** Write `?` where a value goes and give the value in the list. Otherwise a name such as `O'Brien` breaks the statement, and a malicious text can change what it does.

Write [`defer db.close();`](/errors/#cleaning-up-defer) right after opening, and the database is closed however the block ends (new in 2.0.1).

## All or nothing

When several changes belong together, run them in a `transaction`. Here the second insert fails, so the first one is undone too.

```saqut title="pay.sqt"
import { openDatabase, value, Database, Rows } from "sqlite";

Result<void> work() {
    let db : Database = openDatabase(":memory:")?;
    db.execute("create table account (name text unique, money int)", [])?;
    db.transaction(Result<void>() {
        db.execute("insert into account values (?, ?)", [value("Ada"), value(10)])?;
        db.execute("insert into account values (?, ?)", [value("Ada"), value(20)])?;
        return;
    }) catch e {
        print(e.type);
    };
    let rows : Rows = db.query("select count(*) from account", [])?;
    rows.next()?;
    print(rows.getInt(0)?);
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
AlreadyExists
0
```

## If the library is missing

The module looks for `libsqlite3.so.0` when your program starts, and only in programs that import it. The places are, in order:

1. the library places of the system,
2. the folder of your program and its `lib/` folder,
3. the copy that comes inside the saQut package (`saqut run` only).

If none of them has it, the program does not start, and the message names the library and every place that was tried.

`saqut build` does not look into the package. It prints what the program needs, and that library must be installed on the computer that runs the program, or put next to the program or into `lib/` beside it.
