# dockman64

A Docker manager that runs on a Commodore 64 Ultimate. It lists the containers on your server with their CPU and memory use, starts, stops, pauses and removes them, and shows their details and logs.

![dockman64: a list of containers with their CPU and memory use and their states, and the keys to control them](docs/screenshot.png)

The C64 talks directly to the Docker Engine API over your local network.

## Requirements

- A Commodore 64 Ultimate with firmware 1.2 or later. Tested with 1.2.1. Other Ultimate products need firmware 3.15 or later and are untested.
- A Docker server whose [API is available over TCP](https://docs.docker.com/engine/daemon/remote-access/) to the C64, without TLS.

## Set up the C64

In the Ultimate's settings, enable:

- **Command Interface**, which the program uses to reach the network.
- **Web Remote Control Service**, if you want to send the program to the C64 from your PC.

## Run

Download the disk image `dockman64.d64` from the [latest release](https://github.com/ColanderLepus/c64-docker-dashboard/releases/latest).

Mount the image on the Ultimate and start the program from it. The first time, it asks for the address of your Docker server and saves it in `dockman64.cfg` on the same disk. Each disk can have its own server.

A program that is started directly from a USB folder can't save the address, because the firmware doesn't tell it which folder it is in.

## Build

To build the program yourself, you need [cc65](https://cc65.github.io/):

```bash
cl65 -t c64 -C src/memory.cfg -Osr -Cl -o dockman64.prg src/main.c src/address.c src/config.c src/docker.c src/docker_tcp.c src/line.s src/number.s src/screen.c src/text.c src/uci.s src/view.c
```

Optionally, pack the program with [Exomizer](https://bitbucket.org/magli143/exomizer), so that it loads faster from a disk. It unpacks itself when it starts:

```bash
exomizer sfx basic -t64 -n -o dockman64.prg dockman64.prg
```

Put the program on a disk image, for example with `c1541` from the VICE emulator:

```bash
c1541 -format dockman64,64 d64 dockman64.d64 -write dockman64.prg dockman64
```

You can also send the program over the network with [Node.js](https://nodejs.org/) 18 or later. It then uses the disk in drive 8 for the address.

```bash
node tools/run-on-c64u.mjs 10.0.0.64 dockman64.prg
```

Replace `10.0.0.64` with your C64's address. If the Ultimate has a network password, set it in the `C64U_PASSWORD` environment variable first.

### With VS Code

1. Install the [VS64](https://marketplace.visualstudio.com/items?itemName=rosc.vs64) extension and set `vs64.cc65InstallDir` to your cc65 folder.
2. Set your C64's address in [.vscode/launch.json](.vscode/launch.json).
3. Run **VS64: Build project** once from the command palette.
4. Press F5. This builds the program and runs it on the C64.

## Keys

| Key | What it does |
| --- | --- |
| Cursor up/down | Select a container |
| S | Start the container, or stop it if it is up |
| T | Restart the container |
| P | Pause the container, or resume it if it is paused |
| K | Kill the container |
| D | Remove the container |
| M | Switch between these keys and the ones below on the screen |
| I | Show information about the container: image, command, status, last health check, date, restart policy, network, ports and mounts |
| L | Show the last 100 lines of the container's logs |
| R | Refresh the list |
| A | Change the address of the Docker server |
| Q | Quit |

All of these work at any time: M is only there because the keys don't fit on the screen together. Stop, restart, kill and remove ask for confirmation first.

On the information and log pages, the cursor keys scroll, F1 and F7 go a page up or down, R loads the page again, and RUN/STOP goes back to the list, also while a log is still loading. Long log lines continue on the next row, and the last 200 rows are kept.

For containers that are up, the list shows the CPU and memory use, counted like `docker stats` does: 100% is one CPU core. Those on the screen are measured one after another, as long as you don't press a key. The CPU use appears after the second measurement.

The line below the list shows Docker's full status for the selected container, and is updated every second. A container that is waiting for its first health check is shown as `starting`. Containers that are `starting` or `unhealthy` are also checked again every second. After a pause, Docker calls a container unhealthy until its next health check. The list also notices when a container that it measures has stopped. Other changes appear when you refresh the list. Doing something with a container updates only that one.

The list holds up to 64 containers.

## How it works

The Ultimate's firmware can make HTTP requests and parse JSON for C64 programs, through its command interface at `$DF1C`-`$DF1F`. Two details shaped the code:

- **The list is fetched four containers at a time.** The firmware accepts at most 16 KB and 1000 JSON values per response, and a dozen containers can already exceed that. If four are still too much, because of a lot of labels or ports, they are fetched one by one. A single container that is too much, for example because it publishes more than about 50 ports, makes the list fail.
- **Actions, logs and measurements use a plain TCP connection.** Docker answers actions such as stop without any content, and some firmware versions may wait for that content forever. Logs are not JSON, and can be longer than 16 KB. Docker's CPU counters are too large for the firmware's JSON numbers.

The program is written in C. The parts that run most often are in assembly, which makes them smaller and faster.

| File | Contents |
| --- | --- |
| [src/main.c](src/main.c) | The list of containers |
| [src/address.c](src/address.c) | The screen to change the server's address |
| [src/view.c](src/view.c) | The information and log pages |
| [src/text.c](src/text.c) | Breaks long text into rows for those pages |
| [src/screen.c](src/screen.c) | What all screens have in common |
| [src/line.s](src/line.s) | Draws a row of the screen |
| [src/config.c](src/config.c) | The server's address, on disk |
| [src/docker.c](src/docker.c) | The list and most details of containers, through the firmware's HTTP client |
| [src/docker_tcp.c](src/docker_tcp.c) | Actions, logs, measurements and the rest of the details, over a plain TCP connection |
| [src/number.s](src/number.s) | Turns numbers into text, and back |
| [src/uci.s](src/uci.s) | Access to the Ultimate's command interface |
| [src/memory.cfg](src/memory.cfg) | Where everything goes in the C64's memory |
| [tools/run-on-c64u.mjs](tools/run-on-c64u.mjs) | Sends a program to the C64 and runs it |
| [tests](tests) | The tests, and the simulated C64, Ultimate and Docker server |

## Tests

The tests run the program on a simulated C64 that is connected to a simulated Ultimate and Docker server. They check what is on the screen, what the program asks Docker, how long the C64 is busy, and what happens if something goes wrong.

They need Node.js, cc65, and the C64's BASIC and KERNAL ROMs, which come with the VICE emulator:

```bash
node tests/run.mjs path/to/VICE/C64
```

To run only some of the tests, add their names, for example `list logs`. If `cl65` is not in the `PATH`, set the `CL65` environment variable to its location.

## License

[MIT](LICENSE)

---

*Most of the code, tests and documentation were written by AI, using [Claude Code](https://claude.com/claude-code). It was guided by an experienced developer, who decided what the program should do and tested it on a real Commodore 64 Ultimate.*
