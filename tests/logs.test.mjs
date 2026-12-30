// The logs of a container
import assert from "node:assert/strict";
import { test } from "node:test";

import { container } from "./docker.mjs";
import { DOWN, F1, F7, FIRST, PAGE_HEIGHT, STOP, UP } from "./setup.mjs";
import { expectMessage, expectRows, expectTitle, listRow, start } from "./setup.mjs";

const MAX_ROWS = 200;

// Opens the logs, which have these lines.
function openLogs(lines, { hasTerminal = false, isSlow = false } = {}) {
    const machine = start({ containers: [container("web")] });
    machine.docker.logs = lines;
    machine.docker.hasTerminal = hasTerminal;
    machine.ultimate.isSlow = isSlow;
    machine.c64.press("l");
    return machine;
}

// The rows that a log should have. The C64 has no \ { } ~ and `, and shows what is not
// ASCII as "?".
function breakIntoRows(lines) {
    const rows = lines.flatMap((line) => {
        const text = line
            .replace(/\x1b\[[0-9;]*[A-Za-z]/g, "")
            .replace(/\t/g, " ")
            .replace(/[\\{|}~`^]/g, (character) => "/[│]-'↑"["\\{|}~`^".indexOf(character)])
            .replace(/[^ -~│↑]/gu, "?");
        return text.match(/.{1,40}/g) ?? [""];
    });
    return rows.slice(-MAX_ROWS).map((row) => row.trimEnd());
}

// Scrolls through a log in all ways, and checks what is on the screen.
function expectLog(c64, lines) {
    const rows = breakIntoRows(lines);
    const last = Math.max(0, rows.length - PAGE_HEIGHT);
    let top = last;
    const check = () => {
        const end = Math.min(top + PAGE_HEIGHT, rows.length);
        expectTitle(c64, "Logs web", `${top + 1}-${end}/${rows.length}`);
        const shown = rows.slice(top, end);
        expectRows(c64, FIRST, ...shown, ...Array(PAGE_HEIGHT - shown.length).fill(""));
    };
    check();
    const steps = [
        [UP, -1, 2],
        [F1, -PAGE_HEIGHT, 11],
        [DOWN, 1, 2],
        [F7, PAGE_HEIGHT, 11],
    ];
    for (const [key, distance, times] of steps) {
        for (let i = 0; i < times; ++i) {
            c64.press(key);
            top = Math.min(Math.max(top + distance, 0), last);
            check();
        }
    }
}

test("shows the end of the logs", () => {
    const { c64, docker } = openLogs(["12:00:00 GET /Index_1.html", "", "12:00:01 done"]);
    assert.match(docker.requests.at(-1), /^GET .*\/logs\?stdout=1&stderr=1&tail=100$/);
    expectTitle(c64, "Logs web", "1-3/3");
    expectRows(c64, FIRST, "12:00:00 GET /Index_1.html", "", "12:00:01 done", "");
    expectRows(
        c64,
        23,
        " CRSR up/down  F1/F7 page  R refresh",
        " I info  L logs  RUN/STOP back",
    );
    c64.press(STOP);
    expectRows(c64, FIRST, listRow("web", "running"));
});

test("says so if there are none", () => {
    for (const hasTerminal of [false, true]) {
        const { c64 } = openLogs([], { hasTerminal });
        expectRows(c64, FIRST, "(empty)", "");
        expectMessage(c64, "");
    }
});

test("leaves out color codes, and replaces what the C64 does not have", () => {
    const { c64 } = openLogs([
        "\x1b[31mred\x1b[0m and \x1b[1;32mbold green\x1b[0m",
        "a\tb C:\\dir {x|y} ~ `q` ^",
        "Blåbær 日本 €5",
    ]);
    expectRows(c64, FIRST, "red and bold green", "a b C:/dir [x│y] - 'q' ↑", "Bl?b?r ?? ?5");
});

test("keeps the last 200 rows", () => {
    const lines = Array.from({ length: 100 }, (_, i) => `line ${i} ${"x".repeat(i)}`);
    lines.push("y".repeat(9000)); // more than all rows
    for (const count of [19, 20, 21, 50, 100, 101]) {
        const { c64 } = openLogs(lines.slice(0, count));
        expectLog(c64, lines.slice(0, count));
    }
});

test("shows any log in the right way", () => {
    const words = ["a", "Some", "words,", "[info]", "{json: 1}", "#1", "a_b", "x@y.z", "50%"];
    words.push("", "\t", "æøå", "日本語", "\x1b[33mwarning\x1b[0m", "0123456789".repeat(5));
    let seed = 1;
    const random = (limit) => {
        seed = (seed * 1103515245 + 12345) % 0x80000000;
        return Math.floor((seed / 0x80000000) * limit);
    };
    for (let i = 0; i < 40; ++i) {
        const lines = Array.from({ length: 1 + random(100) }, () =>
            Array.from({ length: random(20) }, () => words[random(words.length)]).join(" "),
        );
        const { c64 } = openLogs(lines, { hasTerminal: i % 4 === 3, isSlow: i % 2 === 1 });
        expectLog(c64, lines);
    }
});

test("puts together lines that Docker had to cut", () => {
    const line = Array.from({ length: 4000 }, (_, i) => `${i}`).join("");
    const { c64 } = openLogs(["first", line, "last"], { isSlow: true });
    expectLog(c64, ["first", line, "last"]);
});

test("shows why there are no logs", () => {
    const { c64, docker } = openLogs(["hello"]);
    docker.refusal = {
        status: "501 Not Implemented",
        message: "configured logging driver does not support reading",
    };
    c64.press("r");
    expectRows(c64, FIRST, "");
    expectMessage(c64, "configured logging driver does not suppo", "rt reading");

    docker.refusal = null;
    docker.containers = [];
    c64.press("r");
    const id = container("web").Id.slice(0, 12);
    expectMessage(c64, `No such container: ${id}`, "docker refused the request");
});

test("goes back to the list with RUN/STOP while loading", () => {
    const { c64, docker, ultimate } = start({ containers: [container("web")] });
    docker.logs = Array(100).fill("x".repeat(9000));
    c64.type("l");
    c64.wait(3);
    expectMessage(c64, "loading...");
    const { reads } = ultimate;
    c64.stopKey = true;
    c64.wait(0.1);
    c64.stopKey = false;
    c64.untilKeyIsNeeded();
    expectRows(c64, FIRST, listRow("web", "running"));
    assert.ok(ultimate.reads < reads + 20, "it kept on loading");
});
