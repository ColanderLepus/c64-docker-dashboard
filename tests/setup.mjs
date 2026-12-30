// What all tests need: the program on a C64, with a drive and a Docker server.
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { join } from "node:path";

import { C64 } from "./c64.mjs";
import { Docker } from "./docker.mjs";
import { Drive } from "./drive.mjs";
import { Ultimate } from "./ultimate.mjs";

// Keys that are not a character
export const STOP = 3;
export const RETURN = 13;
export const DOWN = 17;
export const DELETE = 20;
export const F1 = 133;
export const F7 = 136;
export const UP = 145;

// Rows of the screen
const TITLE = 0;
export const FIRST = 2; // of the list, or of a page
export const LIST_HEIGHT = 17;
export const PAGE_HEIGHT = 20;
export const STATUS = 20;
export const MESSAGE = 21;
export const KEYS = 23;

// The keys below the list, and the others
export const LIST_KEYS = [
    " S start/stop  P pause/resume  K kill",
    " T restart     D remove        M more",
];
export const MORE_KEYS = [" I info     L logs  R refresh", " A address  Q quit  M more"];

// Colors
export const WHITE = 1;
export const LIGHT_RED = 10;
export const LIGHT_GREEN = 13;
export const LIGHT_BLUE = 14;

// run.mjs sets these
const { DOCKMAN64_BUILD: buildFolder, DOCKMAN64_ROMS: romFolder } = process.env;
if (!buildFolder) throw new Error("Start the tests with run.mjs");

const roms = {
    basic: readFileSync(join(romFolder, "basic-901226-01.bin")),
    kernal: readFileSync(join(romFolder, "kernal-901227-03.bin")),
};
const program = readProgram();

function readProgram() {
    const map = readFileSync(join(buildFolder, "map.txt"), "latin1");
    const segment = (name) => {
        const [, start, end] = map.match(new RegExp(`^${name} +(\\w{6}) +(\\w{6}) `, "m"));
        return { start: parseInt(start, 16), end: parseInt(end, 16) };
    };
    return {
        bytes: readFileSync(join(buildFolder, "dockman64.prg")).subarray(2),
        dataStart: segment("DATA").start,
        dataEnd: segment("BSS").end + 1,
    };
}

// Starts the program, and waits until it needs a key. By default, there is a server without
// containers, and its address is on the disk. Without an Ultimate (null), it is as in VICE.
export function start({
    containers = [],
    docker = new Docker(containers),
    ultimate = new Ultimate(docker),
    drive = new Drive({ "dockman64.cfg": `${docker.address}\n` }),
    device = 8,
} = {}) {
    const c64 = new C64(roms, drive, ultimate);
    const startTime = c64.start(program, device);
    return { c64, docker, ultimate, drive, startTime };
}

// Checks rows of the screen. If they are not as expected, the error shows the whole screen.
export function expectRows(c64, first, ...expected) {
    const actual = c64.rows(first, first + expected.length - 1);
    expected.forEach((text, i) => {
        if (actual[i] === text) return;
        assert.fail(`Row ${first + i} should be:\n    |${text.padEnd(40)}|\nThe screen:\n${c64}`);
    });
}

// A container in the list, with its usage if that is known, such as "12.3% 310M"
export function listRow(name, state, usage = "") {
    return (name.padEnd(19) + usage).padEnd(40 - state.length) + state;
}

export function expectMessage(c64, text, hint = "") {
    expectRows(c64, MESSAGE, text, hint);
}

// Checks the title, which has a name on the left and something like "2/3 up" on the right.
export function expectTitle(c64, left, right) {
    expectRows(c64, TITLE, (` ${left}`.padEnd(39 - right.length) + right).trimEnd());
}
