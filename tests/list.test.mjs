// The list of containers
import assert from "node:assert/strict";
import { test } from "node:test";

import { container, containers, Docker } from "./docker.mjs";
import { DOWN, F1, F7, FIRST, KEYS, LIST_HEIGHT, LIST_KEYS, MORE_KEYS } from "./setup.mjs";
import { STATUS, STOP, UP } from "./setup.mjs";
import { LIGHT_GREEN, LIGHT_RED, WHITE } from "./setup.mjs";
import { expectMessage, expectRows, expectTitle, listRow, start } from "./setup.mjs";

const MAX_CONTAINERS = 64;

// Checks the rows of the list, which starts with container "top", and the one below it.
function expectList(c64, all, top, selected) {
    for (let i = top; i < top + LIST_HEIGHT; ++i) {
        const row = FIRST + i - top;
        const isUp = all[i]?.State === "running";
        const text = all[i] ? listRow(all[i].Names[0].slice(1), all[i].State) : "";
        expectRows(c64, row, text);
        assert.equal(c64.isReversed(row), i === selected && i < all.length, `row ${row}`);
        if (!all[i]) continue;
        assert.equal(c64.color(row, 1), WHITE);
        assert.equal(c64.color(row, 38), isUp ? LIGHT_GREEN : LIGHT_RED);
    }
    expectRows(c64, STATUS, all[selected]?.Status ?? "");
}

test("shows the containers, and how many are up", () => {
    const { c64 } = start({
        containers: [
            container("web", { Status: "Up 3 days (healthy)" }),
            container("My_Database"),
            container("backup", { State: "exited", Status: "Exited (0) 6 hours ago" }),
        ],
    });
    expectRows(
        c64,
        0,
        " Docker 10.0.0.10:2375           2/3 up",
        "",
        "web                              running",
        "My_Database                      running",
        "backup                            exited",
        ...Array(14).fill(""),
        "─".repeat(40),
        "Up 3 days (healthy)",
        "",
        "",
        ...LIST_KEYS,
    );
});

for (const count of [0, 1, 3, 4, 5, 17, 18, 33, 64, 65]) {
    test(`scrolls through ${count} containers`, () => {
        const all = containers(count);
        const shown = all.slice(0, MAX_CONTAINERS);
        const { c64 } = start({ containers: all });

        const up = shown.filter((item) => item.State === "running").length;
        expectTitle(c64, "Docker 10.0.0.10:2375", `${up}/${shown.length} up`);
        const checkNote = () => {
            if (count > MAX_CONTAINERS) expectMessage(c64, "there are more than fit in this list");
            else expectMessage(c64, count ? "" : "no containers");
        };
        checkNote();
        c64.press("a"); // another screen
        c64.press(STOP);
        checkNote();

        let top = 0;
        let selected = 0;
        const last = Math.max(0, shown.length - 1);
        const press = (key) => {
            c64.press(key);
            if (key === DOWN) selected = Math.min(selected + 1, last);
            if (key === UP) selected = Math.max(selected - 1, 0);
            top = Math.max(Math.min(top, selected), selected - LIST_HEIGHT + 1);
            expectList(c64, shown, top, selected);
        };
        expectList(c64, shown, top, selected);
        for (let i = 0; i <= count; ++i) press(DOWN);
        press("r");
        for (let i = 0; i <= count; ++i) press(UP);
    });
}

test("fetches containers one by one if four are too much for the firmware", () => {
    const ports = Array.from({ length: 100 }, (_, i) => ({
        IP: "0.0.0.0",
        PrivatePort: 20000 + i,
        PublicPort: 20000 + i,
        Type: "udp",
    }));
    const labels = { description: "x".repeat(14500) };
    for (const details of [{ Ports: ports }, { Labels: labels }]) {
        for (const large of [[0], [3], [5], [10], [0, 1, 2], [2, 6, 9], [...Array(11).keys()]]) {
            const all = containers(11);
            for (const i of large) Object.assign(all[i], details);
            const { c64, ultimate } = start({ containers: all });
            assert.ok(ultimate.refusedJson > 0, "four were not too much");
            expectList(c64, all, 0, 0);
            expectMessage(c64, "");
        }
    }
});

test("shows every state of a container", () => {
    const states = [
        ["running", "Up 2 days", "running"],
        ["running", "Up 2 days (healthy)", "running"],
        ["running", "Up 2 days (unhealthy)", "unhealthy"],
        ["running", "Up 2 seconds (health: starting)", "starting"],
        ["paused", "Up 2 days (Paused)", "paused"],
        ["restarting", "Restarting (1) 8 seconds ago", "restarting"],
        ["exited", "Exited (0) 6 hours ago", "exited"],
        ["created", "Created", "created"],
        ["dead", "Dead", "dead"],
        ["removing", "Removal In Progress", "removing"],
        ["something new", "", "unknown"],
    ];
    const { c64 } = start({
        containers: states.map(([State, Status], i) => container(`c${i}`, { State, Status })),
    });
    expectRows(c64, FIRST, ...states.map(([, , shown], i) => listRow(`c${i}`, shown)));
    expectTitle(c64, "Docker 10.0.0.10:2375", "4/11 up");
});

test("cuts long texts", () => {
    const { c64 } = start({
        docker: new Docker(
            [
                container("a-name-of-more-than-26-characters", {
                    State: "restarting",
                    Status: "Up Less than a second (health: starting), and even more",
                }),
            ],
            "abcdefghijklmnopqrstuvwxyz.local:65535",
        ),
    });
    expectRows(c64, 0, " Docker abcdefghijklmnopqrstuvwx 0/1 up");
    expectRows(c64, FIRST, "a-name-of-more-than-26-cha    restarting");
    expectRows(c64, STATUS, "Up Less than a second (health: starting)");
    c64.press("t");
    c64.press("y");
    expectRows(c64, STATUS, "Up Less than a second");
});

test("shows a container without a name", () => {
    const { c64 } = start({
        containers: [container("web"), container("x", { Names: null, State: "removing" })],
    });
    expectRows(c64, FIRST, listRow("web", "running"), listRow("", "removing"));
});

test("keeps the same container selected after a refresh", () => {
    const { c64, docker } = start({ containers: containers(40) });
    for (let i = 0; i < 20; ++i) c64.press(DOWN);
    expectList(c64, docker.containers, 4, 20);

    docker.containers.unshift(container("new"));
    c64.press("r");
    expectList(c64, docker.containers, 5, 21);

    // If that container is gone, the next one is selected
    docker.containers.splice(21, 1);
    c64.press("r");
    expectList(c64, docker.containers, 5, 21);

    docker.containers.length = 3;
    c64.press("r");
    expectList(c64, docker.containers, 0, 2);

    docker.containers.length = 0;
    c64.press("r");
    expectList(c64, [], 0, 0);
    expectMessage(c64, "no containers");
});

test("does not mix up containers whose names begin the same", () => {
    const name = "a-name-of-more-than-26-characters";
    const all = [1, 2, 3].map((i) => container(`${name}-${i}`, { Status: `Up ${i} days` }));
    const { c64, docker } = start({ containers: all });
    c64.press(DOWN);
    expectRows(c64, STATUS, "Up 2 days");
    docker.containers.unshift(container("new"));
    c64.press("r");
    expectRows(c64, STATUS, "Up 2 days");
    assert.ok(c64.isReversed(FIRST + 2));
});

test("keeps a container selected that was created again", () => {
    const { c64, docker } = start({ containers: containers(5) });
    for (let i = 0; i < 3; ++i) c64.press(DOWN);
    const [old] = docker.containers.splice(3, 1);
    docker.containers.unshift({ ...old, Id: container("another ID").Id, Status: "Up 1 second" });
    c64.press("r");
    expectRows(c64, STATUS, "Up 1 second");
    assert.ok(c64.isReversed(FIRST));
});

test("does nothing without a container", () => {
    const { c64, docker } = start();
    docker.requests = [];
    for (const key of ["s", "t", "p", "k", "i", "l", "d", UP, DOWN]) c64.press(key);
    expectMessage(c64, "no containers");
    assert.deepEqual(docker.requests, []);
});

// The request for one container
function requestFor(container) {
    const filter = encodeURIComponent(JSON.stringify({ id: [container.Id.slice(0, 12)] }));
    return `GET /containers/json?limit=1&filters=${filter}`;
}

test("looks again at a container that is starting, until it is up", () => {
    const { c64, docker } = start({
        containers: [
            container("web"),
            container("api"),
            container("db", { Status: "Up 2 seconds (health: starting)" }),
        ],
    });
    const [web, api, db] = docker.containers;
    expectRows(c64, FIRST + 2, listRow("db", "starting"));
    api.Status = "Up 3 days (unhealthy)"; // the C64 does not know until it asks

    docker.requests = [];
    c64.wait(1.4);
    assert.deepEqual(docker.requests, [requestFor(web), requestFor(db)]);
    const usage = "      100M";
    expectRows(c64, FIRST + 1, listRow("api", "running", usage), listRow("db", "starting", usage));

    db.Status = "Up 9 seconds (healthy)";
    c64.wait(1);
    expectRows(c64, FIRST + 2, listRow("db", "running", " 5.0% 100M"));

    docker.requests = [];
    c64.wait(3);
    assert.deepEqual([...new Set(docker.requests)], [requestFor(web)]); // it is selected
});

test("keeps the status of the selected container up to date", () => {
    const { c64, docker } = start({ containers: ["web", "db"].map((name) => container(name)) });
    const [web, db] = docker.containers;
    web.Status = "Up 3 minutes";
    db.Status = "Up 4 minutes";
    c64.wait(0.6);
    expectRows(c64, STATUS, "Up 3 minutes");
    web.Status = "Up 4 minutes";
    c64.wait(1.1);
    expectRows(c64, STATUS, "Up 4 minutes");

    c64.press(DOWN);
    expectRows(c64, STATUS, "Up 2 days");
    c64.wait(0.6);
    expectRows(c64, STATUS, "Up 4 minutes");

    Object.assign(db, { State: "exited", Status: "Exited (1) 1 second ago" });
    c64.wait(1.1);
    expectRows(c64, FIRST + 1, listRow("db", "exited"));
    db.Status = "Exited (1) 2 seconds ago";
    c64.wait(1.1);
    expectRows(c64, STATUS, "Exited (1) 2 seconds ago");
    expectTitle(c64, "Docker 10.0.0.10:2375", "1/2 up");

    docker.containers.pop(); // it was removed
    c64.wait(1.1);
    expectRows(c64, FIRST + 1, "");
    expectRows(c64, STATUS, "Up 4 minutes");
    expectTitle(c64, "Docker 10.0.0.10:2375", "1/1 up");
    expectMessage(c64, "");
});

test("does not flicker when it looks again at a container", () => {
    const { c64, docker } = start({
        containers: [container("web", { Status: "Up 2 days (unhealthy)" })],
    });
    docker.requests = [];
    while (docker.requests.length < 2) {
        c64.step();
        assert.equal(c64.color(FIRST, 38), LIGHT_RED);
    }
});

test("shows the other keys with M, while the list stays up to date", () => {
    const { c64, docker } = start({ containers: [container("web"), container("db")] });
    for (const keys of [MORE_KEYS, LIST_KEYS, MORE_KEYS]) {
        c64.press("m");
        expectRows(c64, KEYS, ...keys);
        for (const key of [F1, F7, DOWN, UP, STOP, "x"]) c64.press(key);
        expectRows(c64, KEYS, ...keys);
        expectMessage(c64, "");
    }
    docker.containers[0].Status = "Up 3 days";
    docker.containers.pop();
    c64.wait(1);
    expectRows(c64, FIRST, listRow("web", "running", "      100M"), "");
    expectRows(c64, STATUS, "Up 3 days");
    expectRows(c64, KEYS, ...MORE_KEYS);
});

test("has every key, whichever are shown", () => {
    for (const keys of [LIST_KEYS, MORE_KEYS]) {
        const { c64, docker } = start({ containers: [container("web"), container("db")] });
        if (keys === MORE_KEYS) c64.press("m");
        for (const action of ["stop", "restart", "kill", "remove"]) {
            c64.press({ stop: "s", restart: "t", kill: "k", remove: "d" }[action]);
            expectMessage(c64, `${action} web? y/n`);
            c64.press("n");
        }
        c64.press("p");
        expectRows(c64, FIRST, listRow("web", "paused"));
        c64.press(DOWN);
        assert.ok(c64.isReversed(FIRST + 1));
        docker.requests = [];
        c64.press("r");
        assert.deepEqual(docker.requests, ["GET /containers/json?limit=4"]);
        expectRows(c64, KEYS, ...keys);

        // These have a screen of their own
        for (const [key, row, text] of [
            ["i", 0, " Info db"],
            ["l", 0, " Logs db"],
            ["a", 3, " Address of the Docker server:"],
        ]) {
            c64.press(key);
            assert.ok(c64.row(row).startsWith(text), c64.row(row));
            c64.press(STOP);
            expectRows(c64, KEYS, ...keys);
        }
    }
});

test("quits to BASIC, and starts again with RUN", () => {
    const { c64 } = start({ containers: containers(3) });
    for (let i = 1; i <= 2; ++i) {
        c64.press("q");
        expectRows(c64, 0, "", "ready.", "", "");
        c64.type("run\n");
        c64.untilKeyIsNeeded();
        expectTitle(c64, "Docker 10.0.0.10:2375", "2/3 up");
        expectRows(c64, FIRST, listRow("my_app-1", "running"));
    }
});
