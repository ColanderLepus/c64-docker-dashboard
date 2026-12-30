// Starting, stopping and restarting a container
import assert from "node:assert/strict";
import { test } from "node:test";

import { container, containers, Docker } from "./docker.mjs";
import { DOWN, FIRST, STATUS } from "./setup.mjs";
import { expectMessage, expectRows, expectTitle, listRow, start } from "./setup.mjs";

// The list with "web" selected, which is up, and a database
function startWithTwo(options) {
    const machine = start({ containers: [container("web"), container("db")], ...options });
    machine.docker.requests = [];
    return machine;
}

const shortId = (docker) => docker.containers[0].Id.slice(0, 12);

test("stops and starts a container", () => {
    const { c64, docker } = startWithTwo();
    c64.press("s");
    expectMessage(c64, "stop web? y/n");
    assert.deepEqual(docker.requests, []);

    c64.press("y");
    expectRows(c64, FIRST, listRow("web", "exited"), listRow("db", "running"));
    expectRows(c64, STATUS, "Exited (0) Less than a second ago");
    expectTitle(c64, "Docker 10.0.0.10:2375", "1/2 up");
    expectMessage(c64, "");

    c64.press("s"); // this does not ask
    expectRows(c64, FIRST, listRow("web", "running"), listRow("db", "running"));
    expectRows(c64, STATUS, "Up Less than a second");
    expectTitle(c64, "Docker 10.0.0.10:2375", "2/2 up");
    expectMessage(c64, "");
});

test("fetches only the container that has changed", () => {
    const { c64, docker } = startWithTwo();
    c64.press("t");
    expectMessage(c64, "restart web? y/n");
    c64.press("y");
    expectMessage(c64, "");

    const id = shortId(docker);
    assert.deepEqual(docker.requests, [
        `POST /containers/${id}/restart`,
        `GET /containers/json?limit=1&filters=%7B%22id%22%3A%5B%22${id}%22%5D%7D`,
    ]);
});

test("does nothing if the answer is not yes", () => {
    const { c64, docker } = startWithTwo();
    for (const key of ["s", "t"]) {
        c64.press(key);
        c64.press("n");
        expectMessage(c64, "");
    }
    expectRows(c64, FIRST, listRow("web", "running"));
    assert.deepEqual(docker.requests, []);
});

test("stops what is up, and starts what is not", () => {
    const states = {
        running: "stop",
        paused: "stop",
        restarting: "stop",
        exited: "start",
        created: "start",
        dead: "start",
    };
    const all = Object.keys(states).map((State) => container(State, { State }));
    const { c64, docker } = start({ containers: all });
    for (const [state, action] of Object.entries(states)) {
        docker.requests = [];
        c64.press("s");
        if (action === "stop") expectMessage(c64, `stop ${state}? y/n`);
        else assert.match(docker.requests[0], /^POST .*\/start$/);
        c64.press("n");
        c64.press(DOWN);
    }
});

test("shows what it is doing meanwhile", () => {
    for (const [key, state] of [
        ["s", "stopping"],
        ["t", "restarting"],
    ]) {
        const { c64, docker } = startWithTwo();
        docker.isSilent = true;
        c64.press(key);
        c64.type("y");
        c64.wait(2);
        expectRows(c64, FIRST, listRow("web", state), listRow("db", "running"));
        expectMessage(c64, "working...");
    }
});

test("follows a container until its health check has passed", () => {
    const { c64, docker } = startWithTwo();
    docker.statusAfterStart = "Up Less than a second (health: starting)";
    c64.press("t");
    c64.press("y");
    expectRows(c64, FIRST, listRow("web", "starting"));
    expectRows(c64, STATUS, "Up Less than a second (health: starting)");

    docker.containers[0].Status = "Up 5 seconds (healthy)";
    c64.wait(6);
    expectRows(c64, FIRST, listRow("web", "running"));
    expectRows(c64, STATUS, "Up 5 seconds (healthy)");
});

test("accepts that there was nothing to do", () => {
    const { c64, docker } = startWithTwo();
    docker.containers[0].State = "exited"; // the C64 does not know yet
    c64.press("s");
    c64.press("y");
    expectRows(c64, FIRST, listRow("web", "exited"));
    expectMessage(c64, "");
});

test("shows why Docker refused", () => {
    const { c64, docker } = startWithTwo();
    const restart = (status, message) => {
        docker.refusal = { status, message };
        c64.press("t");
        c64.press("y");
        docker.refusal = null;
        expectRows(c64, FIRST, listRow("web", "running")); // as before
    };

    restart("409 Conflict", 'container "web" is marked for removal');
    expectMessage(c64, 'container "web" is marked for removal', "docker refused the request");

    // What is wrong is at the end of a long message
    const message =
        "driver failed programming external connectivity on endpoint web (0123456789abcdef): " +
        "Bind for 0.0.0.0:8080 failed: port is already allocated";
    restart("500 Internal Server Error", message);
    expectMessage(c64, ...message.slice(-79).match(/.{1,40}/g));

    restart("500 Internal Server Error", undefined);
    expectMessage(c64, "", "docker refused the request");
});

test("shows why there is no answer", () => {
    const { c64, docker } = startWithTwo();
    const restart = () => {
        c64.press("t");
        const time = c64.press("y");
        expectRows(c64, FIRST, listRow("web", "running"));
        return time;
    };

    docker.isUp = false;
    restart();
    expectMessage(c64, "11,error on connect: 111", "check the server and its address");
    docker.isUp = true;

    docker.hangsUp = true;
    restart();
    expectMessage(c64, "01,connection closed by host", "press r to see what happened");
    docker.hangsUp = false;

    docker.isSilent = true;
    const seconds = restart() / 1000;
    expectMessage(c64, "docker is still busy", "press r to see what happened");
    assert.ok(seconds > 59 && seconds < 61, `waited ${seconds} seconds`);
});

test("stops waiting with RUN/STOP", () => {
    const { c64, docker } = startWithTwo();
    docker.isSilent = true;
    c64.press("t");
    c64.type("y");
    c64.wait(3);
    expectMessage(c64, "working...");
    c64.stopKey = true;
    c64.wait(0.1);
    c64.stopKey = false;
    c64.untilKeyIsNeeded();
    expectMessage(c64, "stopped waiting", "press r to see what happened");
});

test("refreshes the list if the container is gone", () => {
    const { c64, docker } = start({ containers: containers(20) });
    c64.press(DOWN);
    const act = docker.act;
    docker.act = function (item, action) {
        this.containers = this.containers.filter((other) => other !== item);
        return act.call(this, item, action);
    };
    c64.press("s");
    c64.press("y");
    expectRows(c64, FIRST, listRow("my_app-1", "running"), listRow("my_app-3", "exited"));
    assert.ok(c64.isReversed(FIRST + 1));
    expectTitle(c64, "Docker 10.0.0.10:2375", "13/19 up");
    expectMessage(c64, "");
});

test("sends the request to the right server", () => {
    const { c64, docker } = startWithTwo({
        docker: new Docker([container("web")], "my-pi.local:12345"),
    });
    c64.press("t");
    c64.press("y");
    expectMessage(c64, "");
    assert.match(docker.requests[0], /^POST .*\/restart$/);
});
