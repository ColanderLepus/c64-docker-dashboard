// What can go wrong between the C64 and Docker
import assert from "node:assert/strict";
import { test } from "node:test";

import { container, containers, Docker } from "./docker.mjs";
import { FIRST, MESSAGE, STOP } from "./setup.mjs";
import { expectMessage, expectRows, expectTitle, listRow, start } from "./setup.mjs";
import { Ultimate } from "./ultimate.mjs";

const inList = listRow("my_app-1", "running");

test("says what to do without a command interface", () => {
    const { c64 } = start({ ultimate: null });
    expectRows(c64, 0, "Enable the Ultimate's Command Interface", "ready.", "");
});

test("shows that there is no server", () => {
    const docker = new Docker(containers(3));
    docker.isUp = false;
    const { c64 } = start({ docker });
    expectTitle(c64, "Docker 10.0.0.10:2375", "outdated");
    expectMessage(c64, "503 service unavailable", "check the server and its address");

    docker.isUp = true;
    c64.press("r");
    expectTitle(c64, "Docker 10.0.0.10:2375", "2/3 up");
    expectRows(c64, FIRST, inList);
    expectMessage(c64, "");
});

test("keeps the list if a refresh fails", () => {
    const { c64, docker } = start({ containers: containers(3) });
    docker.isUp = false;
    c64.press("r");
    expectTitle(c64, "Docker 10.0.0.10:2375", "outdated");
    expectRows(c64, FIRST, inList);
});

test("keeps the list if the server disappears after an action", () => {
    for (const key of ["s", "t"]) {
        const { c64, docker } = start({ containers: containers(3) });
        const act = docker.act;
        docker.act = function (...parameters) {
            this.isUp = false;
            return act.apply(this, parameters);
        };
        c64.press(key);
        c64.press("y");
        expectTitle(c64, "Docker 10.0.0.10:2375", "outdated");
        expectRows(c64, FIRST, inList, listRow("my_app-2", "running"));
        assert.ok(c64.isReversed(FIRST));
        expectMessage(c64, "503 service unavailable", "check the server and its address");
    }
});

test("shows why Docker refused", () => {
    const { c64, docker } = start();
    const refresh = (message) => {
        docker.refusal = { message };
        c64.press("r");
    };
    refresh("too many requests");
    expectMessage(c64, "too many requests", "docker refused the request");
    refresh("client version 1.10 is too old. Minimum supported API version is 1.44, please update");
    expectMessage(
        c64,
        "client version 1.10 is too old. Minimum",
        "supported API version is 1.44, please u",
    );
});

test("shows that a container is too large for the firmware", () => {
    const { c64 } = start({
        containers: [container("web", { Labels: { description: "x".repeat(20000) } })],
    });
    expectTitle(c64, "Docker 10.0.0.10:2375", "outdated");
    expectRows(c64, MESSAGE, "400 no valid json");
});

test("needs firmware with web access", () => {
    const ultimate = new Ultimate(new Docker());
    ultimate.hasHttp = false;
    const { c64 } = start({ ultimate });
    expectMessage(c64, "no web access in this firmware", "update to firmware 1.2 or later");
});

// The Ultimate can stop answering at any time. Then the program should say so, and work
// again as soon as the Ultimate does.
const cases = [
    ["a refresh", ["r"], (c64) => expectTitle(c64, "Docker 10.0.0.10:2375", "2/3 up")],
    ["an action", ["t", "y"], (c64) => expectMessage(c64, "")],
    ["the information page", ["i"], (c64) => expectRows(c64, FIRST, "Image")],
    ["the logs", ["l"], (c64) => expectRows(c64, FIRST, "hello", "")],
];
for (const [name, keys, checkResult] of cases) {
    test(`recovers if the Ultimate hangs during ${name}`, () => {
        const docker = new Docker(containers(3));
        docker.logs = ["hello"];
        const { c64, ultimate } = start({ docker });
        const press = () => {
            for (const key of keys) c64.press(key);
        };

        const before = ultimate.commands;
        press();
        const count = ultimate.commands - before;
        assert.ok(count > 1);
        checkResult(c64);
        c64.press(STOP);

        for (let i = 1; i <= count; ++i) {
            ultimate.hangsAt = ultimate.commands + i;
            press();
            expectRows(c64, MESSAGE, "no answer from the ultimate");
            c64.press(STOP);
            expectRows(c64, FIRST, inList);

            ultimate.hangsAt = Infinity;
            press();
            checkResult(c64);
            c64.press(STOP);
        }
    });
}
