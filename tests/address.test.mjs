// The address of the Docker server, which is kept on disk
import assert from "node:assert/strict";
import { test } from "node:test";

import { container, Docker } from "./docker.mjs";
import { Drive } from "./drive.mjs";
import { DELETE, DOWN, F1, FIRST, RETURN, STOP } from "./setup.mjs";
import { expectMessage, expectRows, expectTitle, listRow, start } from "./setup.mjs";

const FILE = "dockman64.cfg";

const oneContainer = () => [container("web")];
const inList = listRow("web", "running");

function expectInput(c64, text) {
    expectRows(c64, 5, ` ${text}_`);
}

function typeAddress(c64, text) {
    for (const character of text) c64.press(character);
}

function clearAddress(c64) {
    for (let i = 0; i < 40; ++i) c64.press(DELETE);
    expectInput(c64, "");
}

test("asks for the address the first time, and saves it", () => {
    const drive = new Drive();
    const { c64 } = start({ containers: oneContainer(), drive });
    expectRows(
        c64,
        0,
        " dockman64",
        ...["", "", " Address of the Docker server:", "", " _", ""],
        " For example 10.0.0.10:2375",
        " Without a port, 2375 is used.",
        ...Array(14).fill(""),
        " RETURN save",
        " RUN/STOP cancel",
    );
    typeAddress(c64, "10.0.0.10");
    expectInput(c64, "10.0.0.10");
    c64.press(RETURN);
    expectTitle(c64, "Docker 10.0.0.10:2375", "1/1 up");
    expectRows(c64, FIRST, inList);
    expectMessage(c64, "");
    assert.deepEqual(drive.files, { [FILE]: "10.0.0.10:2375\n" });

    // The next time, it does not ask
    const next = start({ containers: oneContainer(), drive });
    expectRows(next.c64, FIRST, inList);
});

test("quits if the user cancels that", () => {
    const { c64, drive } = start({ drive: new Drive() });
    c64.press(STOP);
    expectRows(c64, 0, "", "ready.", "", "");
    assert.deepEqual(drive.files, {});
});

test("changes the address", () => {
    const { c64, docker, drive } = start({ containers: oneContainer() });
    docker.address = "my-pi.lan:12345";
    docker.containers = [container("other")];
    c64.press("a");
    expectInput(c64, "10.0.0.10:2375");
    clearAddress(c64);
    typeAddress(c64, "my-pi.lan:12345");
    c64.press(RETURN);
    expectTitle(c64, "Docker my-pi.lan:12345", "1/1 up");
    expectRows(c64, FIRST, listRow("other", "running"), "");
    assert.deepEqual(drive.files, { [FILE]: "my-pi.lan:12345\n" });
});

test("keeps the address if the user cancels", () => {
    const { c64, docker, drive } = start({ containers: oneContainer() });
    docker.requests = [];
    c64.press("a");
    clearAddress(c64);
    c64.press(STOP);
    expectTitle(c64, "Docker 10.0.0.10:2375", "1/1 up");
    expectRows(c64, FIRST, inList);
    assert.deepEqual(docker.requests, []);
    assert.deepEqual(drive.files, { [FILE]: "10.0.0.10:2375\n" });
});

test("keeps the new address if there is no server", () => {
    const { c64, drive } = start({ containers: oneContainer() });
    c64.press("a");
    c64.press(DELETE);
    c64.press(RETURN);
    expectTitle(c64, "Docker 10.0.0.10:237", "outdated");
    expectRows(c64, FIRST, "");
    expectMessage(c64, "503 SERVICE UNAVAILABLE", "check the server and its address");
    assert.deepEqual(drive.files, { [FILE]: "10.0.0.10:237\n" });
});

test("accepts only what can be an address", () => {
    const { c64, docker } = start({ containers: oneContainer() });
    const longest = "abcdefghijklmnopqrstuvwxyz012345"; // 32 characters
    c64.press("a");
    clearAddress(c64);
    const invalidPorts = ["", "0", "65536", "65537", "65540", "99999", "123456", "1:2", "x", "-1"];
    for (const address of ["", ":80", `${longest}6`, ...invalidPorts.map((port) => `a:${port}`)]) {
        typeAddress(c64, address);
        c64.press(RETURN);
        expectMessage(c64, "this is not a valid address");
        clearAddress(c64);
    }
    for (const address of ["a:1", "10.0.0.9:65535", "my-pi.lan:2375", `${longest}:65529`]) {
        docker.address = address;
        typeAddress(c64, address);
        c64.press(RETURN);
        expectRows(c64, FIRST, inList);
        c64.press("a");
        expectInput(c64, address);
        clearAddress(c64);
    }
});

test("ignores keys that can not be in an address", () => {
    const { c64 } = start();
    const shiftA = 0xc1;
    c64.press("a");
    clearAddress(c64);
    for (const key of ["a", " ", "!", "/", ";", "@", shiftA, DOWN, F1, "b"]) {
        c64.press(key);
    }
    expectInput(c64, "ab");
    clearAddress(c64);
    typeAddress(c64, "x".repeat(50));
    expectInput(c64, "x".repeat(38));
});

test("says so if the address was not saved", () => {
    const cases = [
        [{ isOn: false }, "no disk drive"],
        [{ hasDisk: false }, "there is no disk in the drive"],
        [{ isWriteProtected: true }, "26,WRITE PROTECT ON,18,00"],
        [{ isFull: true }, "72,DISK FULL,00,00"],
    ];
    for (const [problem, reason] of cases) {
        const drive = Object.assign(new Drive(), problem);
        const { c64 } = start({ containers: oneContainer(), drive });
        typeAddress(c64, "10.0.0.10");
        c64.press(RETURN);
        expectRows(c64, FIRST, inList);
        expectMessage(c64, "the address was not saved:", reason);
    }

    // The same if there is an old address, which can not be deleted then
    const { c64, docker, drive } = start({ containers: oneContainer() });
    drive.isWriteProtected = true;
    c64.press("a");
    c64.press(RETURN);
    expectRows(c64, FIRST, inList);
    expectMessage(c64, "the address was not saved:", "26,WRITE PROTECT ON,18,00");

    // It is more important that there is no server
    docker.isUp = false;
    c64.press("a");
    c64.press(RETURN);
    expectMessage(c64, "503 SERVICE UNAVAILABLE", "check the server and its address");
});

test("uses the drive that the program was started from", () => {
    const containers = oneContainer();
    const files = { [FILE]: "10.0.0.10:2375\n" };
    const { c64 } = start({ containers, drive: new Drive(files, 9), device: 9 });
    expectRows(c64, FIRST, inList);

    // If it was sent over the network, that may be no drive at all
    for (const device of [0, 1]) {
        const machine = start({ containers, drive: new Drive(files, 8), device });
        expectRows(machine.c64, FIRST, inList);
    }
});

test("asks again if the file makes no sense", () => {
    for (const text of ["", ":::", "10.0.0.10:port"]) {
        const { c64 } = start({ drive: new Drive({ [FILE]: `${text}\n` }) });
        expectRows(c64, 0, " dockman64");
        expectInput(c64, text);
    }
});

test("reads a name that version 0.5 saved", () => {
    const docker = new Docker(oneContainer(), "my-pi.lan:12345");
    const drive = new Drive({ [FILE]: "MY-PI.LAN:12345\n" }); // small letters, in PETSCII
    const { c64 } = start({ docker, drive });
    expectTitle(c64, "Docker MY-PI.LAN:12345", "1/1 up");
    expectRows(c64, FIRST, inList);
    c64.press("i");
    expectRows(c64, FIRST, "Image");
});

test("reads a file without a port, or without a line end", () => {
    for (const text of ["10.0.0.10\n", "10.0.0.10", "10.0.0.10:2375"]) {
        const drive = new Drive({ [FILE]: text });
        const { c64 } = start({ containers: oneContainer(), drive });
        expectTitle(c64, "Docker 10.0.0.10:2375", "1/1 up");
    }
});
