---
title: "os"
description: "Information about the computer and its memory."
tableOfContents:
  maxHeadingLevel: 4
---

The `os` module tells you about the machine the program runs on.

None of them returns a `Result`; `osUser` is `null` when there is no name.

## Reference

Every name needs an import from `"os"`. None returns a `Result`.

### osName

```saqut signature
string osName()
```

The name of the operating system, `"linux"`.

### osArch

```saqut signature
string osArch()
```

The machine type as the kernel names it, such as `"x86_64"`.

### osHostname

```saqut signature
string osHostname()
```

The name of the computer.

### osUser

```saqut signature
opt<string> osUser()
```

The name of the user running the program, or `null`.

### memoryTotal

```saqut signature
long memoryTotal()
```

Memory of the machine in bytes; 0 if unknown.

### memoryAvailable

```saqut signature
long memoryAvailable()
```

Memory a new program could use without swapping, in bytes.

### processMemory

```saqut signature
long processMemory()
```

Memory this program has in RAM, in bytes.

### homeDirectory

```saqut signature
opt<string> homeDirectory()
```

The user's home directory, or `null`.

### tempDirectory

```saqut signature
string tempDirectory()
```

Where temporary files go: `TMPDIR`, else `/tmp`. It is not checked that it exists.

### uptime

```saqut signature
long uptime()
```

Milliseconds since the machine started, sleep included.

### osVersion

```saqut signature
string osVersion()
```

Name of the distribution, such as `"Arch Linux"`; `"Linux"` if unknown.

### kernelVersion

```saqut signature
string kernelVersion()
```

The release of the running kernel.

### loadAverage

```saqut signature
double[] loadAverage()
```

Average number of running or waiting tasks over 1, 5 and 15 minutes; empty if unknown.

### userId

```saqut signature
int userId()
```

The number of the user running the program.

### groupId

```saqut signature
int groupId()
```

The number of that user's group.

### cpuModel

```saqut signature
opt<string> cpuModel()
```

The name of the processor, or `null`.

## First example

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
