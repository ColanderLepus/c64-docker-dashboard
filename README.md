# dockman64

A Docker manager that runs on a Commodore 64 Ultimate. It lists the containers on your server, and starts, stops and restarts them.

![dockman64 with demo data: a list of containers with their states, and the keys to start, stop and restart them](docs/screenshot.png)

The C64 talks directly to the Docker Engine API over your local network. There is no helper program to install on the server, but you do have to open Docker's network port to the C64.

## Requirements

- A Commodore 64 Ultimate with firmware 1.2 or later. Tested with 1.2.1. Other Ultimate products need firmware 3.15 or later and are untested.
- A Linux server that runs Docker with systemd, on the same network as the C64.
- A fixed IP address for both.
- [cc65](https://cc65.github.io/) to build the program, because the server's address is compiled in.

The examples below use `10.0.0.10` for the server and `10.0.0.64` for the C64. Replace them with your own.

## 1. Set up the server

> [!WARNING]
> Docker's network port has no password, and anyone who can reach it has full control of the server. Set up the firewall rule before you open the port, and never make the port reachable from the internet. The traffic isn't encrypted, so use this only on a network you trust.

Create `/etc/docker-api.nft`. This nftables rule lets the C64 reach port 2375 and blocks everything else, including the server itself:

```
table inet docker_api
delete table inet docker_api
table inet docker_api {
    chain input {
        type filter hook input priority -10; policy accept;
        ip saddr 10.0.0.64 tcp dport 2375 accept
        tcp dport 2375 drop
    }
}
```

Check it for mistakes, and see where `nft` is installed:

```bash
sudo nft -c -f /etc/docker-api.nft && echo RULE OK
command -v nft
```

If you already use another firewall, such as `ufw`, it has to allow the C64 to reach port 2375 as well.

Next, look at how Docker is started now:

```bash
systemctl cat docker | grep ExecStart
```

Then run `sudo systemctl edit docker` and add the lines below. The last line should be your own `ExecStart` line with `-H tcp://10.0.0.10:2375 --tls=false` added. The empty `ExecStart=` is needed to replace the original.

```ini
[Service]
ExecStartPre=/usr/sbin/nft -f /etc/docker-api.nft
ExecStart=
ExecStart=/usr/bin/dockerd -H fd:// -H tcp://10.0.0.10:2375 --tls=false --containerd=/run/containerd/containerd.sock
```

The rule is loaded each time before Docker starts. If that fails, Docker doesn't start, so the port is never open without the rule.

Restart Docker. This normally stops all containers, and only those with a restart policy start again by themselves.

```bash
sudo systemctl restart docker
```

To check the rule, open `http://10.0.0.10:2375/version` on another computer. It should time out.

To undo all this, run the commands below. `revert` also removes any other changes you have made to the Docker service with `systemctl edit`.

```bash
sudo systemctl revert docker
sudo systemctl restart docker
sudo nft delete table inet docker_api
sudo rm /etc/docker-api.nft
```

## 2. Set up the C64

In the Ultimate's settings, enable:

- **Command Interface**, which the program uses to reach the network. In firmware 1.2 it is on the Memory page.
- **Web Remote Control Service**, if you want to send the program to the C64 from your PC or take screenshots.

## 3. Build and run

Set `DOCKER_ADDRESS` in [src/docker.h](src/docker.h) to your server's address, then build:

```bash
cl65 -t c64 -o dockman64.prg src/main.c src/docker.c src/demo.c src/uci.c
```

Copy `dockman64.prg` to a USB stick and run it from the Ultimate's file browser, or send it over the network with [Node.js](https://nodejs.org/) 18 or later:

```bash
node tools/run-on-c64u.mjs 10.0.0.64 dockman64.prg
```

If the Ultimate has a network password, set it in the `C64U_PASSWORD` environment variable first.

### With VS Code

1. Install the [VS64](https://marketplace.visualstudio.com/items?itemName=rosc.vs64) extension and set `vs64.cc65InstallDir` to your cc65 folder.
2. Set your C64's address in [.vscode/launch.json](.vscode/launch.json).
3. Run **VS64: Build project** once from the command palette.
4. Press F5 with **Run on C64 Ultimate** selected. This builds the program and runs it on the C64.

In the VICE emulator, which has no command interface, the program shows made-up containers. That is enough to work on the screen without the real machine.

## Keys

| Key | What it does |
| --- | --- |
| Cursor up/down | Select a container |
| S | Start the container, or stop it if it is up |
| T | Restart the container |
| R | Refresh the list |
| Q | Quit |

Stop and restart ask for confirmation first.

The line below the list shows Docker's full status for the selected container. A container that is waiting for its first health check is shown as `starting`, and is checked again every 5 seconds. Other changes appear when you refresh the list or start, stop or restart a container.

The list holds up to 64 containers.

## Screenshots

This saves the C64's screen as a PNG by reading its memory over the network. It needs Node.js and the C64 character ROM, which comes with the VICE emulator:

```bash
node tools/screenshot.mjs 10.0.0.64 path/to/VICE/C64/chargen-901225-01.bin screen.png
```

It works for any program that shows text in the C64's own characters. It can't capture sprites, bitmaps or other fonts.

## How it works

The Ultimate's firmware can make HTTP requests and parse JSON for C64 programs, through its command interface at `$DF1C`-`$DF1F`. Two details shaped the code:

- **The list is fetched four containers at a time.** The firmware accepts at most 16 KB and 1000 JSON values per response, and a dozen containers can already exceed that.
- **Start, stop and restart use a plain TCP connection.** Docker answers them without any content, and some firmware versions may wait for that content forever.

| File | Contents |
| --- | --- |
| [src/main.c](src/main.c) | Screen and keys |
| [src/docker.c](src/docker.c) | Requests to Docker |
| [src/uci.c](src/uci.c) | Access to the Ultimate's command interface |
| [src/demo.c](src/demo.c) | Made-up containers for VICE |
| [tools/run-on-c64u.mjs](tools/run-on-c64u.mjs) | Sends a program to the C64 and runs it |
| [tools/screenshot.mjs](tools/screenshot.mjs) | Saves the C64's screen as a PNG |

## License

[MIT](LICENSE)
