// The made-up containers, for an emulator without an Ultimate
import { test } from "node:test";

import { DOWN, FIRST, STOP } from "./setup.mjs";
import { expectMessage, expectRows, expectTitle, listRow, start } from "./setup.mjs";

test("shows made-up containers without a command interface", () => {
    const { c64 } = start({ ultimate: null });
    expectTitle(c64, "Docker demo data", "7/10 up");
    expectRows(c64, FIRST, listRow("node-frontend", "running", "12.4% 186M"));
    expectMessage(c64, "no command interface: this is demo data");

    c64.press("r");
    c64.press("a"); // there is no server
    expectTitle(c64, "Docker demo data", "7/10 up");
    expectMessage(c64, "no command interface: this is demo data");
});

test("has details and logs for each of them", () => {
    const { c64 } = start({ ultimate: null });
    for (let i = 0; i < 10; ++i) {
        c64.press("i");
        expectRows(c64, FIRST, "Image");
        expectRows(c64, FIRST + 10, "Ports", " 8080 -> 80/tcp");
        c64.press("l");
        expectRows(c64, FIRST + 19, "12:39:00 GET /page/39 200 OK");
        c64.press(STOP);
        c64.press(DOWN);
    }
});

test("starts and stops them", () => {
    const { c64 } = start({ ultimate: null });
    c64.press("s");
    c64.press("y");
    expectTitle(c64, "Docker demo data", "6/10 up");
    expectRows(c64, FIRST, listRow("node-frontend", "exited"));
    c64.press("s");
    expectTitle(c64, "Docker demo data", "7/10 up");
    expectRows(c64, FIRST, listRow("node-frontend", "running", "12.4% 186M"));
});

test("pauses, resumes, kills and removes them", () => {
    const { c64 } = start({ ultimate: null });
    for (const [keys, state, usage] of [
        ["mp", "paused", " 0.0% 186M"],
        ["mp", "running", " 0.0% 186M"],
        ["mky", "exited"],
    ]) {
        for (const key of keys) c64.press(key);
        expectRows(c64, FIRST, listRow("node-frontend", state, usage));
    }
    for (const key of "mdy") c64.press(key);
    expectTitle(c64, "Docker demo data", "6/9 up");
    expectRows(c64, FIRST, listRow("python-api", "unhealthy", "97.1% 412M"));
});
