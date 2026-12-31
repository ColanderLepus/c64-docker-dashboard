// The information page of a container
import assert from "node:assert/strict";
import { test } from "node:test";

import { container } from "./docker.mjs";
import { DOWN, F1, F7, FIRST, KEYS, LIGHT_BLUE, LIST_KEYS } from "./setup.mjs";
import { PAGE_HEIGHT, STOP, UP, WHITE } from "./setup.mjs";
import { expectMessage, expectRows, expectTitle, start } from "./setup.mjs";

// Opens the page of a container that has this in the list, and this only in its details.
function openInfo(inList, details = {}) {
    const machine = start({ containers: [container("web", inList)] });
    machine.docker.details.web = details;
    machine.c64.press("i");
    return machine;
}

test("shows the details of a container", () => {
    const inList = {
        Image: "ghcr.io/example/My_App:1.2",
        Command: "/run.sh --verbose",
        Status: "Up 3 days (healthy)",
        Ports: [
            { IP: "0.0.0.0", PrivatePort: 80, PublicPort: 8080, Type: "tcp" },
            { IP: "::", PrivatePort: 80, PublicPort: 8080, Type: "tcp" }, // the same, for IPv6
            { IP: "127.0.0.1", PrivatePort: 53, PublicPort: 5353, Type: "udp" },
            { IP: "::", PrivatePort: 53, PublicPort: 5354, Type: "udp" },
            { PrivatePort: 65535, Type: "tcp" },
        ],
        Mounts: [
            { Type: "bind", Source: "/srv/web", Destination: "/config" },
            { Type: "volume", Name: "web-data", Source: "/var/lib/x", Destination: "/data" },
        ],
    };
    const { c64 } = openInfo(inList, { restartPolicy: "unless-stopped" });
    expectTitle(c64, "Info web", "1-20/20");
    expectRows(
        c64,
        FIRST,
        "Image",
        " ghcr.io/example/My_App:1.2",
        "Command",
        " /run.sh --verbose",
        "Status",
        " Up 3 days (healthy)",
        "Created",
        " 2026-12-24",
        "Restart policy",
        " unless-stopped",
        "Network",
        " bridge 172.17.0.2",
        "Ports",
        " 8080 -> 80/tcp",
        " 127.0.0.1:5353 -> 53/udp",
        " :::5354 -> 53/udp",
        " 65535/tcp",
        "Mounts",
        " /srv/web -> /config",
        " web-data -> /data",
    );
    assert.equal(c64.color(FIRST, 0), LIGHT_BLUE);
    assert.equal(c64.color(FIRST + 1, 1), WHITE);

    c64.press(STOP);
    expectRows(c64, FIRST, "web                              running", "");
    expectRows(c64, KEYS, ...LIST_KEYS);
});

test("shows every kind of network", () => {
    const address = (IPAddress) => ({ IPAddress, NetworkID: "f".repeat(64) });
    const twelve = [..."abcdefghijkl"].map((name, i) => [name, address(`10.0.0.${i}`)]);
    const cases = [
        [{}, "container:vpn", "container:vpn"],
        [{ My_net: address("10.1.2.3") }, "x", "My_net 10.1.2.3"],
        [{ host: address("") }, "x", "host"],
        // The Ultimate needs several blocks to describe this many
        [Object.fromEntries(twelve), "x", "a 10.0.0.0 (and 11 more)"],
    ];
    for (const [Networks, NetworkMode, expected] of cases) {
        const { c64 } = openInfo({ NetworkSettings: { Networks }, HostConfig: { NetworkMode } });
        expectRows(c64, FIRST + 10, "Network", ` ${expected}`, "");
    }
});

test("shows what the last health check said", () => {
    const old = [0, "an older one"];
    const cases = [
        [[[1, "curl: (7) Failed to connect\n"]], [" curl: (7) Failed to connect"]],
        [[old, old, old, old, [0, "OK"]], [" OK"]], // Docker keeps five
        [[old, [1, "first\r\nsecond\n"]], [" first  second"]],
        [[old, [22, ""]], [" exit code 22"]],
        [[[0, ""]], [" exit code 0"]],
        [[[1, '<a href="?x&y">\\o/\t\u001b[1mbold']], [' <a href="?x&y">/o/ bold']],
        [[[-1, "Health check exceeded timeout (5s)"]], [" Health check exceeded timeout (5s)"]],
        // The Ultimate sends only the first part of a very long text
        [
            [[1, "0123456789".repeat(400)]],
            [..."0123456789".repeat(26).slice(0, 253).match(/.{1,39}/g)].map((part) => ` ${part}`),
        ],
    ];
    for (const [healthLog, expected] of cases) {
        const { c64 } = openInfo({}, { healthLog });
        expectRows(c64, FIRST + 8, "Health check", ...expected, "Restart policy", " no");
    }
});

test("shows no health check if there was none", () => {
    for (const healthLog of [undefined, null, []]) {
        const { c64 } = openInfo({}, { healthLog });
        expectRows(c64, FIRST + 6, "Created", " 2026-12-24", "Restart policy", " no", "Network");
    }
});

test("reads details of any length, in parts of any size", () => {
    const long = [1, "a \"quoted\" <word>\\\n".repeat(200) + "\\"];
    const healthLog = [long, long, long, long, [1, "<the last>\n"]];
    const machine = openInfo({}, { healthLog, environment: ["x".repeat(20000)] });
    const { c64, ultimate } = machine;
    for (const size of [Infinity, 100, 7, 1]) {
        ultimate.maxRead = size;
        c64.press("r");
        expectMessage(c64, "");
        expectRows(c64, FIRST + 8, "Health check", " <the last>", "Restart policy", " no", "Network");
    }
});

test("says so if the container disappears halfway", () => {
    const { c64, docker } = openInfo();
    const { request } = docker;
    docker.request = function (text) {
        this.containers = [];
        return request.call(this, text);
    };
    const id = docker.containers[0].Id.slice(0, 12);
    c64.press("r");
    expectRows(c64, FIRST, "");
    expectMessage(c64, `No such container: ${id}`, "docker refused the request");
});

test("shows ports of IPv6 addresses", () => {
    const { c64 } = openInfo({
        Ports: [
            { IP: "::", PrivatePort: 80, PublicPort: 8080, Type: "tcp" },
            { IP: "fd12:3456:789a::1", PrivatePort: 81, PublicPort: 8081, Type: "tcp" },
        ],
    });
    expectRows(
        c64,
        FIRST + 12,
        "Ports",
        " :::8080 -> 80/tcp",
        " fd12:3456:789a::1:8081 -> 81/tcp",
    );
});

test("shows the right date", () => {
    const day = 24 * 60 * 60;
    const dates = ["1970-01-01", "1972-02-29", "2000-02-29", "2023-12-31", "2024-01-01"];
    dates.push("2024-02-28", "2024-02-29", "2024-03-01", "2025-02-28", "2025-03-01");
    dates.push("2026-09-30", "2026-10-01", "2026-12-31", "2027-01-01", "2037-12-31");
    for (const date of dates) {
        const midnight = Date.parse(date) / 1000;
        for (const Created of [midnight, midnight + day - 1]) {
            const { c64 } = openInfo({ Created });
            expectRows(c64, FIRST + 6, "Created", ` ${date}`);
        }
    }
});

test("continues long lines on the next row, and scrolls", () => {
    const Command = "0123456789".repeat(20);
    const Mounts = Array.from({ length: 20 }, (_, i) => ({ Source: `/${i}`, Destination: "/x" }));
    const { c64 } = openInfo({ Command, Mounts });
    const text = [
        "Image",
        " nginx:1.29",
        "Command",
        ...Command.match(/.{1,39}/g).map((part) => ` ${part}`),
        ...["Status", " Up 2 days", "Created", " 2026-12-24"],
        ...["Restart policy", " no", "Network", " bridge 172.17.0.2"],
        ...["Mounts", ...Mounts.map((mount) => ` ${mount.Source} -> /x`)],
    ];
    const last = text.length - PAGE_HEIGHT;
    const steps = [
        [null, 0],
        [UP, 0],
        [DOWN, 1],
        [F7, last],
        [DOWN, last],
        [UP, last - 1],
        [F1, 0],
    ];
    for (const [key, top] of steps) {
        if (key) c64.press(key);
        const end = top + PAGE_HEIGHT;
        expectTitle(c64, "Info web", `${top + 1}-${end}/${text.length}`);
        expectRows(c64, FIRST, ...text.slice(top, end));
    }
});

test("loads the page again, and switches to the logs", () => {
    const { c64, docker } = openInfo();
    docker.containers[0].Status = "Up 3 days";
    docker.logs = ["hello"];
    c64.press("r");
    expectRows(c64, FIRST + 5, " Up 3 days");
    c64.press("l");
    expectTitle(c64, "Logs web", "1-1/1");
    expectRows(c64, FIRST, "hello", "");
    c64.press("i");
    expectRows(c64, FIRST, "Image");
});

test("says so if the container is gone", () => {
    const { c64, docker } = openInfo();
    const all = docker.containers;
    docker.containers = [];
    c64.press("r");
    expectTitle(c64, "Info web", "");
    expectRows(c64, FIRST, "");
    expectMessage(c64, "no such container", "press r to try again");

    docker.containers = all;
    c64.press("r");
    expectRows(c64, FIRST, "Image");
    expectMessage(c64, "");
});
