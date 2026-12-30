// What the containers in the list use of the CPU and memory
import assert from "node:assert/strict";
import { test } from "node:test";

import { container, containers } from "./docker.mjs";
import { DOWN, FIRST, LIST_HEIGHT, MESSAGE, STATUS, STOP, UP } from "./setup.mjs";
import { expectMessage, expectRows, expectTitle, listRow, start } from "./setup.mjs";

const MB = 1024 ** 2;
const GB = 1024 ** 3;

const expectNames = (docker, names) => assert.deepEqual([...new Set(docker.measured)], names);

test("shows the memory first, and the CPU after the second time", () => {
    for (const isOld of [false, true]) {
        const { c64, docker } = start({ containers: [container("web"), container("db")] });
        docker.isOld = isOld;
        docker.usage = { web: { cpu: 64, memory: 1.25 * GB }, db: { cpu: 250, memory: 310 * MB } };
        expectRows(c64, FIRST, listRow("web", "running"), listRow("db", "running"));
        c64.wait(1.4);
        expectRows(
            c64,
            FIRST,
            listRow("web", "running", "      1.2G"),
            listRow("db", "running", "      310M"),
        );
        c64.wait(1);
        expectRows(
            c64,
            FIRST,
            listRow("web", "running", "64.0% 1.2G"),
            listRow("db", "running", " 250% 310M"),
        );
        docker.usage.web.cpu = 0;
        c64.wait(1);
        expectRows(c64, FIRST, listRow("web", "running", " 0.0% 1.2G"));
        expectMessage(c64, "");
    }
});

test("rounds every number to what fits", () => {
    for (const [usage, text] of [
        [{ cpu: 0.04 }, " 0.0% 100M"],
        [{ cpu: 0.06 }, " 0.1% 100M"],
        [{ cpu: 12.34 }, "12.3% 100M"],
        [{ cpu: 99.94 }, "99.9% 100M"],
        [{ cpu: 99.96 }, " 100% 100M"],
        [{ cpu: 100, cpus: 1 }, " 100% 100M"],
        [{ cpu: 1600, cpus: 16 }, "1600% 100M"],
        [{ cpu: 6500, cpus: 128, seconds: 4 }, "6500% 100M"],
        [{ cpu: 6600, cpus: 128, seconds: 4 }, "      100M"], // too much to show
        [{ cpu: 50, seconds: 0.1 }, "50.0% 100M"],
        [{ cpu: 50, cpus: 128, seconds: 0.83 }, "50.0% 100M"],
        [{ cpu: 1234, cpus: 16, seconds: 5000 }, "1234% 100M"],
        [{ memory: 4096, cache: 0 }, " 5.0% 4.0K"],
        [{ memory: 512 * 1024 }, " 5.0% 512K"],
        [{ memory: 1000 * 1024 }, " 5.0% 0.9M"],
        [{ memory: 9.99 * MB }, " 5.0% 9.9M"],
        [{ memory: 10 * MB }, " 5.0%  10M"],
        [{ memory: 999 * MB }, " 5.0% 999M"],
        [{ memory: GB }, " 5.0% 1.0G"],
        [{ memory: 64.5 * GB }, " 5.0%  64G"],
        [{ memory: 100 * MB, cache: 500 * GB }, " 5.0% 100M"],
        [{ memory: 0 }, " 5.0%"], // some servers do not measure it
    ]) {
        const { c64, docker } = start({ containers: [container("web")] });
        docker.usage.web = usage;
        c64.wait(2.5);
        expectRows(c64, FIRST, listRow("web", "running", text));
    }
});

// The different rows that are shown in a few seconds, for a container that uses 5%
function rowsMeanwhile(c64) {
    const seen = new Set();
    for (let i = 0; i < 40; ++i) {
        c64.wait(0.1);
        seen.add(c64.row(FIRST));
    }
    expectRows(c64, FIRST, withCpu);
    return [...seen].sort();
}
const withCpu = listRow("web", "running", " 5.0% 100M");
const withoutCpu = listRow("web", "running", "      100M");

test("skips the CPU once after a restart of the container", () => {
    const { c64, docker } = start({ containers: [container("web")] });
    c64.wait(2.5);
    docker.usage.web.cpuTime = 5_000_000;
    assert.deepEqual(rowsMeanwhile(c64), [withoutCpu, withCpu]);
});

test("copes with counters that get too big for the C64", () => {
    const limit = 2 ** 32 * 1e5;
    for (const usage of [
        { cpuTime: limit - 4e8 },
        { time: limit / 8 - 8e9 },
    ]) {
        const { c64, docker } = start({ containers: [container("web")] });
        docker.usage.web = usage;
        c64.wait(2.5);
        assert.deepEqual(rowsMeanwhile(c64), [withCpu]);
        assert.ok(docker.usage.web.cpuTime > limit || docker.usage.web.time * 8 > limit);
    }
});

test("measures only containers that are up", () => {
    const states = ["running", "exited", "paused", "restarting", "created", "dead"];
    const { c64, docker } = start({
        containers: [
            ...states.map((State) => container(State, { State })),
            container("starting", { Status: "Up 2 seconds (health: starting)" }),
            container("unhealthy", { Status: "Up 2 days (unhealthy)" }),
        ],
    });
    c64.wait(5);
    const isUp = (name) => ["running", "paused", "starting", "unhealthy"].includes(name);
    const names = [...states, "starting", "unhealthy"];
    expectNames(docker, names.filter(isUp));
    expectRows(
        c64,
        FIRST,
        ...names.map((name) => listRow(name, name, isUp(name) ? " 5.0% 100M" : "")),
    );
});

test("measures only containers on the screen", () => {
    const all = Array.from({ length: 30 }, (_, i) => container(`c${i}`));
    const names = all.map((item) => item.Names[0].slice(1));
    const { c64, docker } = start({ containers: all });
    c64.wait(8);
    expectNames(docker, names.slice(0, LIST_HEIGHT));

    for (let i = 0; i < 29; ++i) c64.press(DOWN);
    expectRows(c64, FIRST, listRow("c13", "running", " 5.0% 100M"));
    expectRows(c64, FIRST + 16, listRow("c29", "running"));
    docker.measured = [];
    c64.wait(8);
    assert.deepEqual([...new Set(docker.measured)].sort(), names.slice(13).sort());
    expectRows(c64, FIRST + 16, listRow("c29", "running", " 5.0% 100M"));
});

test("cuts long names to make room, without flicker", () => {
    const name = "a-very-long-container-name";
    const { c64 } = start({ containers: [container(name), container(`${name}2`)] });
    const rows = () => c64.rows(FIRST, FIRST + 1);
    const cut = "a-very-long-contai";
    assert.deepEqual(rows(), [listRow(cut, "running"), listRow(cut, "running")]);
    c64.wait(3.1);
    const expected = Array(2).fill(listRow(cut, "running", " 5.0% 100M"));
    for (let i = 0; i < 400000; ++i) {
        c64.step();
        if (i % 7 === 0) assert.deepEqual(rows(), expected);
    }

    c64.press("s");
    c64.press("y");
    expectRows(c64, FIRST, listRow(name, "exited"));
});

test("is not in the way of a key", () => {
    const { c64, docker } = start({ containers: containers(12) });
    for (let i = 0; i < 40; ++i) {
        c64.wait(0.6 + i * 0.013); // to press the key at any point of a measurement
        assert.ok(c64.press(i % 2 ? UP : DOWN) < 75);
    }
    assert.ok(docker.measured.length > 40);
    docker.measured = [];
    for (let i = 0; i < 20; ++i) {
        c64.press(i % 2 ? UP : DOWN);
        c64.wait(0.4);
    }
    assert.deepEqual(docker.measured, []);
    expectTitle(c64, "Docker 10.0.0.10:2375", "8/12 up");
    expectMessage(c64, "");
});

test("stops waiting for Docker when a key is pressed", () => {
    const { c64, docker } = start({ containers: [container("web")] });
    docker.isSilent = true;
    c64.wait(3);
    assert.equal(docker.measured.length, 1);
    docker.requests = [];
    assert.ok(c64.press(DOWN) < 75);
    assert.deepEqual(docker.requests, []);
    expectRows(c64, FIRST, listRow("web", "running"));
    expectMessage(c64, "");
});

test("notices that a container has stopped, or is gone", () => {
    const { c64, docker } = start({
        containers: ["web", "db", "cache"].map((name) => container(name)),
    });
    const [, db] = docker.containers;
    c64.wait(3);
    Object.assign(db, { State: "exited", Status: "Exited (1) 1 second ago" });
    docker.requests = [];
    c64.wait(1.5);
    expectRows(c64, FIRST + 1, listRow("db", "exited"));
    expectTitle(c64, "Docker 10.0.0.10:2375", "2/3 up");
    const requests = docker.requests.filter((request) => request.includes(db.Id.slice(0, 12)));
    assert.equal(requests.length, 1);

    docker.containers.pop(); // the cache
    c64.wait(1.5);
    expectRows(c64, FIRST, listRow("web", "running", " 5.0% 100M"), listRow("db", "exited"), "");
    expectTitle(c64, "Docker 10.0.0.10:2375", "1/2 up");
    expectMessage(c64, "");
});

test("keeps the usage when the list is refreshed", () => {
    const names = ["a", "b", "c", "d"];
    const { c64, docker } = start({ containers: names.map((name) => container(name)) });
    names.forEach((name, i) => (docker.usage[name] = { cpu: 10 * i }));
    c64.wait(3);
    docker.containers.unshift(container("new"));
    docker.containers.splice(2, 1); // b
    docker.containers[3].State = "exited"; // d
    c64.press("r");
    expectRows(
        c64,
        FIRST,
        listRow("new", "running"),
        listRow("a", "running", " 0.0% 100M"),
        listRow("c", "running", "20.0% 100M"),
        listRow("d", "exited"),
        "",
    );
    docker.containers[3].State = "running";
    c64.press("r");
    expectRows(c64, FIRST + 3, listRow("d", "running")); // it was measured before it stopped
});

test("forgets the usage of a container that stops", () => {
    const { c64 } = start({ containers: [container("web")] });
    c64.wait(3);
    for (const key of ["s", "y"]) c64.press(key);
    expectRows(c64, FIRST, listRow("web", "exited"));
    c64.press("s");
    expectRows(c64, FIRST, listRow("web", "running"));
});

test("does not know the usage of a new container", () => {
    const { c64, docker } = start({ containers: [container("web")] });
    docker.logs = Array(200).fill("x".repeat(39)); // these are in the memory of a new list
    c64.press("l");
    c64.press(STOP);
    docker.containers.unshift(container("new"));
    c64.press("r");
    expectRows(c64, FIRST, listRow("new", "running"), listRow("web", "running"));
});

test("keeps the usage when a container is updated", () => {
    const { c64, docker } = start({
        containers: [container("web", { Status: "Up 2 seconds (health: starting)" })],
    });
    c64.wait(3);
    expectRows(c64, FIRST, listRow("web", "starting", " 5.0% 100M"));
    docker.containers[0].Status = "Up 9 seconds (healthy)";
    docker.usage.web.cpu = 5;
    while (c64.row(STATUS) !== "Up 9 seconds (healthy)") c64.step();
    c64.wait(0.02);
    expectRows(c64, FIRST, listRow("web", "running", " 5.0% 100M"));
});

test("copes with a slow network", () => {
    const { c64, ultimate } = start({ containers: [container("web")] });
    ultimate.isSlow = true;
    c64.wait(3);
    expectRows(c64, FIRST, listRow("web", "running", " 5.0% 100M"));
});

test("reads answers that come in parts of any size", () => {
    const { c64, docker, ultimate } = start({ containers: [container("web")] });
    c64.wait(3);
    for (let size = 12; size <= 60; ++size) {
        ultimate.maxRead = size;
        docker.usage.web.memory = (100 + size) * MB;
        const count = docker.measured.length;
        while (docker.measured.length < count + 2) c64.step(); // the first one is on the screen
        expectRows(c64, FIRST, listRow("web", "running", ` 5.0% ${100 + size}M`));
    }
});

test("stops when the server disappears", () => {
    const { c64, docker } = start({ containers: [container("web")] });
    c64.wait(3);
    docker.isUp = false;
    c64.wait(1.5);
    expectTitle(c64, "Docker 10.0.0.10:2375", "outdated");
    expectRows(c64, FIRST, listRow("web", "running", " 5.0% 100M"));
    expectMessage(c64, "503 SERVICE UNAVAILABLE", "check the server and its address");

    docker.isUp = true;
    docker.measured = [];
    c64.wait(3);
    assert.deepEqual(docker.measured, []);
    c64.press("r");
    expectTitle(c64, "Docker 10.0.0.10:2375", "1/1 up");
    c64.wait(1.5);
    expectNames(docker, ["web"]);
});

test("shows that the Ultimate hangs during a measurement", () => {
    for (let i = 1; i <= 5; ++i) {
        const { c64, ultimate } = start({ containers: [container("web")] });
        ultimate.hangsAt = ultimate.commands + i;
        c64.wait(130);
        expectRows(c64, MESSAGE, "no answer from the ultimate");
        expectTitle(c64, "Docker 10.0.0.10:2375", "outdated");
        ultimate.hangsAt = Infinity;
        c64.press("r");
        expectTitle(c64, "Docker 10.0.0.10:2375", "1/1 up");
        expectMessage(c64, "");
    }
});

test("waits as long as it should when the clock starts again after a day", () => {
    const { c64, docker } = start({ containers: [container("web")] });
    docker.isSilent = true;
    c64.memory.set([0x4f, 0x19, 0x80], 0xa0); // 2 seconds before it would
    c64.wait(5);
    assert.equal(docker.measured.length, 1);
});
