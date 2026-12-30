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
    expectMessage(c64, "503 SERVICE UNAVAILABLE", "check the server and its address");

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

test("still says what is wrong after another page", () => {
    const { c64, docker } = start({ containers: containers(3) });
    docker.isUp = false;
    c64.press("r");
    for (const [key, message] of [
        ["i", "503 SERVICE UNAVAILABLE"],
        ["a", "503 SERVICE UNAVAILABLE"],
        ["l", "11,ERROR ON CONNECT: 111"],
    ]) {
        c64.press(key);
        c64.press(STOP);
        expectTitle(c64, "Docker 10.0.0.10:2375", "outdated");
        expectMessage(c64, message, "check the server and its address");
    }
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
        expectMessage(c64, "503 SERVICE UNAVAILABLE", "check the server and its address");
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
    refresh("café"); // the C64 shows both bytes of the last character as "?"
    expectMessage(c64, "caf??", "docker refused the request");
    refresh("x".repeat(40));
    expectMessage(c64, "x".repeat(40), "docker refused the request");
    refresh("client version 1.10 is too old. Minimum supported API version is 1.44, please update");
    expectMessage(
        c64,
        "client version 1.10 is too old. Minimum",
        "supported API version is 1.44, please u",
    );
});

test("does not mind a long status or an interrupt", () => {
    const docker = new Docker(containers(3));
    docker.status = `200 ${"x".repeat(50)}`;
    const ultimate = new Ultimate(docker);
    ultimate.hasInterrupt = true;
    const { c64 } = start({ docker, ultimate });
    expectTitle(c64, "Docker 10.0.0.10:2375", "2/3 up");
    expectRows(c64, FIRST, inList);
});

test("shows that a container is too large for the firmware", () => {
    const { c64 } = start({
        containers: [container("web", { Labels: { description: "x".repeat(20000) } })],
    });
    expectTitle(c64, "Docker 10.0.0.10:2375", "outdated");
    expectMessage(c64, "400 NO VALID JSON", "not docker, or too many ports or labels");
});

test("needs firmware with web access", () => {
    const ultimate = new Ultimate(new Docker());
    ultimate.hasHttp = false;
    const { c64 } = start({ ultimate });
    expectMessage(c64, "no web access in this firmware", "update to firmware 1.2 or later");
});

// The Ultimate can stop answering at any time. Then the program should say so, but not too
// soon: the firmware itself waits 30 seconds for a silent server. It should work again as soon
// as the Ultimate does.
const cases = [
    ["a refresh", 1, ["r"], (c64) => expectTitle(c64, "Docker 10.0.0.10:2375", "2/3 up")],
    ["an action", 3, ["t", "y"], (c64) => expectMessage(c64, "")], // it updates the list too
    ["the information page", 1, ["i"], (c64) => expectRows(c64, FIRST, "Image")],
    ["the logs", 1, ["l"], (c64) => expectRows(c64, FIRST, "hello", "")],
];
for (const [name, maxTimes, keys, checkResult] of cases) {
    test(`recovers if the Ultimate hangs during ${name}`, () => {
        const docker = new Docker(containers(3));
        docker.logs = ["hello"];
        const { c64, ultimate } = start({ docker });
        const press = () => {
            let time = 0;
            for (const key of keys) time += c64.press(key);
            return time;
        };

        const before = ultimate.commands;
        press();
        const count = ultimate.commands - before;
        assert.ok(count > 1);
        checkResult(c64);
        c64.press(STOP);

        for (let i = 1; i <= count; ++i) {
            ultimate.hangsAt = ultimate.commands + i;
            const seconds = press() / 1000;
            assert.ok(seconds > 30 && seconds < 40 * maxTimes, `waited ${seconds} seconds`);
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
