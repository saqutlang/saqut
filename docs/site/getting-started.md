---
title: Installation
description: Download saQut 2 for Linux x86-64, unpack it and run your first program.
---

saQut 2 is one archive: you download it, unpack it and it is ready. You do not need a compiler, a linker or LLVM.

:::caution
This is an alpha version. The language may still change between versions.
:::

You need a Linux x86-64 computer with glibc 2.35 or newer. Ubuntu 22.04, Debian 12 and everything newer have it; `ldd --version` prints yours.

## 1. Download and unpack

```sh
mkdir -p ~/.local/share ~/.local/bin
cd ~/.local/share
curl -LO https://github.com/saqutlang/saqut/releases/download/v2.0.0-alpha.1/saqut-2.0.0-alpha.1-linux-x86_64.tar.gz
tar -xzf saqut-2.0.0-alpha.1-linux-x86_64.tar.gz
```

## 2. Make `saqut` a command

```sh
ln -sfn ~/.local/share/saqut-2.0.0-alpha.1-linux-x86_64/bin/saqut ~/.local/bin/saqut
saqut --version
```

It prints:

```text
saqut 2.0.0-alpha.1
```

If the shell says `saqut: command not found`, `~/.local/bin` is not in your `PATH` yet. Add it and open a new terminal:

```sh
echo 'export PATH="$HOME/.local/bin:$PATH"' >> ~/.profile
```

On most systems `~/.profile` is read when you log in, so log out and in again if a new terminal is not enough.

## 3. VS Code

The archive holds the extension too:

```sh
code --install-extension ~/.local/share/saqut-2.0.0-alpha.1-linux-x86_64/saqut-lang-*.vsix
```

Open any folder and create a `.sqt` file. The ▷ button at the top right runs it, **F5** debugs it. [Editor setup](/editor-setup/) lists the rest.

## Remove saQut

```sh
rm -r ~/.local/share/saqut-2.0.0-alpha.1-linux-x86_64 ~/.local/bin/saqut
```

## Build from source

You need this only to work on the compiler itself. [docs/BUILD.md](https://github.com/saqutlang/saqut/blob/v2/docs/BUILD.md) (in Turkish) explains it; LLVM is compiled too, so it takes long.

Next: [your first program](/hello-world/).
