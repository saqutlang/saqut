---
title: Installation
description: Build saQut 2 from source on Linux x86-64 and run an example.
---

Today you install saQut 2 by building it from source; there is no prebuilt package yet. There are four steps. Only the third one takes long, and you do it once.

You need a Linux x86-64 computer and several GB of free disk space.

## 1. Install the tools

On Ubuntu:

```sh
sudo apt-get install git cmake ninja-build python3 g++ zlib1g-dev libzstd-dev libxml2-dev
```

On another distribution, install the same tools with its package manager: Git, CMake (3.16 or newer), Ninja, Python 3, a C++20 compiler, and the development files of zlib, zstd and libxml2.

## 2. Download the code

```sh
git clone -b v2 https://github.com/saqutlang/saqut.git
cd saqut
```

Run all the following commands in this folder.

## 3. Build LLVM (once)

```sh
scripts/ci/build-llvm.sh
```

saQut produces machine code with LLVM. This script downloads LLVM, compiles it and puts it into `llvm-install-shared/`. It can take a long time, depending on your computer.

## 4. Build saQut

```sh
./build.sh
```

The program is ready as `build/saqut`. To update saQut, run `git pull` and then `./build.sh` again; only what changed is compiled.

## Check the result

From the repository directory, run one of the examples:

```sh
./build/saqut run examples/threads.sqt
```

It prints:

```text
204
```

The other pages write `saqut` for this `build/saqut` program. To type it the same
way, define an alias in the repository directory:

```sh
alias saqut="$PWD/build/saqut"
```

## VS Code

Install the extension once (this step needs `npm` and a network connection):

```sh
editors/vscode/build.sh --install
```

Then open the repository folder in VS Code, trust it, and open any `.sqt` file. The ▷ button at the top right runs the file. **F5** debugs it: click left of a line number to set a breakpoint, then step with F10 and F11. [Editor setup](/editor-setup/) lists the rest.

For the LLVM settings and for sanitizer builds, see
[docs/BUILD.md](https://github.com/saqutlang/saqut/blob/v2/docs/BUILD.md)
(in Turkish).

Next: [your first program](/hello-world/).
