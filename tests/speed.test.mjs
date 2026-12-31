// How long the C64 is busy, in milliseconds, when the network and the disk take no time.
// The limits are about a fifth above what it took when they were set.
import assert from "node:assert/strict";
import { test } from "node:test";

import { containers } from "./docker.mjs";
import { DOWN, start, STOP, UP } from "./setup.mjs";

function expectTime(what, time, limit) {
    assert.ok(time <= limit, `${what} took ${Math.round(time)} ms, and the limit is ${limit}`);
}

test("is fast with 12 containers", () => {
    const { c64, startTime } = start({ containers: containers(12) });
    expectTime("Starting", startTime, 620);
    expectTime("A refresh", c64.press("r"), 250);
    expectTime("Selecting the next container", c64.press(DOWN), 11);
    expectTime("The information page", c64.press("i"), 220);
    c64.press(STOP);
    c64.press("t");
    expectTime("Restarting a container", c64.press("y"), 60);
});

test("measures the usage fast", () => {
    for (const [isOld, limit] of [
        [false, 70],
        [true, 100],
    ]) {
        const { c64, docker } = start({ containers: containers(12) });
        docker.isOld = isOld;
        while (docker.measured.length < 1) c64.step();
        const first = c64.cpu.cycles;
        while (docker.measured.length < 8) c64.step(); // all that are up
        expectTime("Each container", (c64.cpu.cycles - first) / 7 / 985.248, limit);
    }
});

test("is fast with 100 lines of logs", () => {
    const { c64, docker } = start({ containers: containers(1) });
    docker.logs = Array(100).fill("12:00:00 GET /some/page.html?with=parameters 200 OK in 15 ms");
    expectTime("The logs", c64.press("l"), 1500);
    expectTime("Scrolling the logs", c64.press(UP), 50);
});

test("scrolls the list fast", () => {
    const { c64 } = start({ containers: containers(40) });
    for (let i = 0; i < 16; ++i) c64.press(DOWN);
    expectTime("Scrolling", c64.press(DOWN), 37);
});
