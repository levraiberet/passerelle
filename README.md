# passerelle

[![CI](https://github.com/levraiberet/passerelle/actions/workflows/ci.yml/badge.svg)](https://github.com/levraiberet/passerelle/actions/workflows/ci.yml)

Runs Windows programs on Linux as ordinary processes. It is an independent implementation, not based on Wine, and contains no Microsoft file.

```sh
curl -LO https://github.com/levraiberet/passerelle/releases/download/v0.2.0/passerelle-linux-x86_64.tar.gz
tar xzf passerelle-linux-x86_64.tar.gz
./passerelle/passerelle program.exe arguments
```

> Experimental. Most Windows programs still need functions that are missing. If yours works with Wine, use Wine.

## In GitHub Actions

Test the Windows build of your project on a Linux runner:

```yaml
- uses: levraiberet/passerelle@v0.2.0
- run: GOOS=windows go build -o app.exe . && ./app.exe --version
```

The action checks the archive's SHA-256, lets the runner start `.exe` files directly, and allows unprivileged user namespaces, which the sandbox needs and Ubuntu blocks by default. Set `sandbox: false` or `binfmt: false` to leave the runner as it is.

## In a container

```sh
docker run --rm -v "$PWD:/work" ghcr.io/levraiberet/passerelle program.exe arguments
```

The image holds passerelle, its fonts and the certificate authorities, nothing else. Docker does not allow nested namespaces by default, so the container itself is the isolation and passerelle says so on start.

## Why another one

- **Small and self-contained.** Two static binaries of about 4 MB each (64-bit and 32-bit), no installation, no prefix to create, no server process. It runs on any x86-64 Linux, glibc or musl.
- **Sandboxed by default.** A program sees its own folder, its `C:` drive and the files you pass to it. Your home directory, SSH keys and other processes are hidden with namespaces, and dangerous system calls are blocked with seccomp. No root needed.
- **Checked against Windows.** On every commit, CI runs the same test programs, in 32 and 64 bits, on a real Windows and here, then compares the output line by line.

The program's machine code runs directly on the CPU. The Windows functions it calls are written in C on top of Linux system calls.

## What works

| Tried | Result |
|---|---|
| 7-Zip, SQLite, ripgrep, jq, curl | work |
| Go programs, 64-bit and 32-bit | files, processes, HTTP and HTTPS work; MX, TXT and SRV lookups do not |
| C++ programs built with Visual Studio | the runtime, exceptions and threads work |
| PuTTY | settings window and raw connections; SSH not tried |
| NSIS 3.11 and Inno Setup 6.4 installers | install and uninstall |
| WPF, WinForms on .NET 5+, Direct3D 12, drivers, anti-cheat | not supported |

Windows need a Wayland session. They have only been tried on the [BeretOS](https://github.com/levraiberet/BeretOS) desktop so far, not on GNOME or KDE. OpenGL and Direct3D 9 to 11 are in the source but not in this build, because they need Mesa. The full list of tests is in [COMPATIBILITE.md](COMPATIBILITE.md) (in French).

The ANSI code page is UTF-8, as with the Windows option of the same name. A program that hard-codes text in an older code page, such as 1252, shows wrong accents.

`passerelle --inspect program.exe` (`--analyse` in version 0.2.0) tells you, without running it, whether a program can work and what is missing.

## Launch .exe files directly

```sh
echo ':exe:M::MZ::/usr/local/bin/passerelle:' | sudo tee /proc/sys/fs/binfmt_misc/register
./program.exe
```

## Limits of the sandbox

- Some distributions, such as recent Ubuntu, forbid unprivileged user namespaces. The program then runs without file isolation, and a warning says so.
- The current directory is visible and writable, unless it is your home directory itself.
- The sandbox looks at what the program asks for and cuts the network, sound, 3D or the right to start other programs when it has no use for them. When in doubt, it leaves access. A program that uses the network can reach all of it, unless you say otherwise.

## Permissions

These are newer than version 0.2.0: build from source to get them.

```sh
passerelle --permissions program.exe              # what it may use, and why
passerelle --permission network=off program.exe   # remember a choice: on, off or auto
passerelle --no-network program.exe               # for this launch only
```

Names: `network`, `sound`, `gamepads`, `downloads`.

Files are kept in `~/.passerelle/c`, the `C:` drive. Set `PASSERELLE_C` to use another folder.

## Build

`sh build.sh` needs Docker or Podman, nothing else. Test programs are in `essais/`; `essais/comparer.sh` compares any two systems.

Options and help are in English; code comments and some messages are in French. Bug reports in English or French are welcome: please include the output of `--inspect`.

## Licence

[GPL-3.0](LICENSE). The Selawik and Fluent fonts have their own licences in `polices/`; JetBrains Mono is under the OFL. Windows is a trademark of Microsoft, which has no link with this project.
