# Instructions for AI agents

dockman64 is a Docker manager that runs on a real Commodore 64 Ultimate. The [README](README.md) says what it does and what each file is for.

## Principles

- Nothing gets installed on the Docker host: the C64 talks to the Docker API itself.
- Speed and memory come first. A cosmetic improvement is not worth extra bytes or time on the C64. Say what a feature costs, and measure it instead of guessing.
- The program holds only what it needs on a real C64: no demo data, no test code.
- Never write to the Ultimate's flash memory. Settings go in a file on the program's own disk.
- Users know what they are doing: no extra warnings, and no container is special.
- Never refresh the whole list automatically. Only the selected container, and those that are starting or unhealthy, are fetched again.
- F1 and F7 are for paging through what is in the main area. M switches between the sets of keys.
- The README states only what is really required, without advice about things like firewalls.
- This repo is public: use made-up container names and addresses.

## Code

- C for cc65, and ca65 assembly for the parts that run most often. Format C with `.clang-format`.
- All texts are in ASCII. A file with texts includes `ascii_charmap.h` after its other headers.
- The editor can't find functions that are in assembly, and does not know cc65's own symbols such as `CLOCKS_PER_SEC`. Avoid code that shows errors there.
- A new source file goes in `project-config.json`, in the build command here and in the README, and in the README's table.

## Commands

The tools are not in the `PATH` on the user's PC. For Git Bash:

```bash
export PATH="$PATH:/c/Tools/C64/cc65/bin:/c/Tools/C64/exomizer-3.1.2/win32:/c/Tools/C64/VICE-3.10/bin"
export CL65=C:/Tools/C64/cc65/bin/cl65
```

Test everything, or only some of the tests:

```bash
node tests/run.mjs C:/Tools/C64/VICE-3.10/C64
node tests/run.mjs C:/Tools/C64/VICE-3.10/C64 list logs
```

Build the program, pack it, and put it on a new disk image. Do this in a copy of the project: it replaces `dockman64.d64`, which may have the user's address on it.

```bash
cl65 -t c64 -C src/memory.cfg -Osr -Cl -o dockman64.prg src/main.c src/address.c src/config.c src/docker.c src/docker_tcp.c src/line.s src/number.s src/screen.c src/text.c src/uci.s src/view.c
exomizer sfx basic -t64 -n -o dockman64.prg dockman64.prg
c1541 -format dockman64,64 d64 dockman64.d64 -write dockman64.prg dockman64
```

Publish a release, after the commit is pushed:

```bash
gh release create v0.0 dockman64.d64 dockman64.prg --target <commit> --title "dockman64 v0.0" --notes-file notes.md
```

In VS Code, F5 builds the program without packing it, and runs it on the C64.

## Checks

- Run all tests after every change. `node --test` alone does not work.
- After a change to `project-config.json`, run "VS64: Build project" in VS Code, because F5 keeps using the old settings. Do not use "Re-build project": it often fails on Windows.
- The simulated C64 does not replace the real one. The user tests there before anything is committed.
- Commit, push or publish only when the user says so.
- Releases contain the packed program and the disk image, made with the commands above.
