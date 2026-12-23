---
title: "os"
description: "Information about the computer and its memory."
---

The `os` module tells you about the machine the program runs on.

- `string osName()`<br />name of the operating system
- `string osArch()`<br />processor architecture
- `string osHostname()`<br />name of the computer
- `opt<string> osUser()`<br />user name, or null
- `long memoryTotal()`<br />memory of the machine, in bytes
- `long memoryAvailable()`<br />memory available, in bytes
- `long processMemory()`<br />memory used by this program, in bytes

None of them returns a `Result`; `osUser` is `null` when there is no name.

```saqut title="use.sqt"
import { osName, osArch, memoryTotal, memoryAvailable, processMemory } from "os";

int main() {
    print(osName());
    print(osArch());
    print((memoryAvailable() <= memoryTotal()).toString());
    print((processMemory() > 0).toString());
    return 0;
}
```

```text output
linux
x86_64
true
true
```

The amounts of memory differ from machine to machine and from run to run, so the example only compares them. `print(memoryTotal().toString());` shows the number of bytes. `osHostname()` and `osUser() ?? "unknown"` give the names on your computer.
