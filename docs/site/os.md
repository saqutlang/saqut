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

## More about the computer

- `opt<string> homeDirectory()`<br />the user's home directory
- `string tempDirectory()`<br />where temporary files go (`TMPDIR` or `/tmp`)
- `long uptime()`<br />milliseconds since the machine started
- `string osVersion()`, `string kernelVersion()`<br />name of the distribution and release of the kernel
- `double[] loadAverage()`<br />how busy the machine was over 1, 5 and 15 minutes; empty if unknown
- `int userId()`, `int groupId()`<br />the numbers of the user and group running the program
- `opt<string> cpuModel()`<br />the name of the processor, or `null`

```saqut title="more.sqt"
import { homeDirectory, tempDirectory, uptime, osVersion, kernelVersion, loadAverage, userId, groupId, cpuModel } from "os";

int main() {
    print((homeDirectory() != null).toString());
    print((tempDirectory() != "").toString());
    print((uptime() > 0).toString());
    print((osVersion() != "").toString());
    print((kernelVersion() != "").toString());
    print(loadAverage().length);
    print((userId() >= 0 && groupId() >= 0).toString());
    let cpu : string = cpuModel() ?? "unknown";
    print((cpu != "").toString());
    return 0;
}
```

```text output
true
true
true
true
true
3
true
true
```
