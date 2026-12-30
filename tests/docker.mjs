// A Docker server with made-up containers. It supports the requests that the program makes,
// and throws an error for any other.
import { createHash } from "node:crypto";

const SHORT_ID = /^[0-9a-f]{12}$/;
const UP_STATES = ["running", "paused", "restarting"];

export class Docker {
    constructor(containers = [], address = "10.0.0.10:2375") {
        this.containers = containers; // newest first
        this.address = address;
        this.requests = []; // for example "POST /containers/0123456789ab/stop"

        this.statusAfterStart = "Up Less than a second";
        this.withHealthCheck = new Set(); // the containers that had one before a pause
        this.logs = []; // the lines of every container
        this.hasTerminal = false; // logs are sent as they are then

        // What can go wrong, for the tests to set
        this.isUp = true;
        this.isSilent = false; // accepts a connection, but does not answer
        this.hangsUp = false; // closes the connection without an answer
        this.refusal = null; // the answer to everything: { status: "500 ...", message: "..." }
    }

    // The JSON for a URL, or undefined if there is no server there
    get(url) {
        const [, address, path] = url.match(/^([^/]+)(\/[!-~]*)$/) ?? [];
        if (!path) throw new Error(`Requested the URL "${url}"`);
        if (!this.connect(address)) return undefined;
        this.requests.push(`GET ${path}`);
        if (this.refusal) return { message: this.refusal.message };

        const { pathname, searchParams } = new URL(path, "http://docker");
        if (pathname !== "/containers/json") throw new Error(`Requested ${path}`);
        const limit = Number(searchParams.get("limit"));
        const { id, before } = JSON.parse(searchParams.get("filters") ?? "{}");

        let found = this.containers;
        if (id) found = found.filter((container) => container.Id.startsWith(id[0]));
        if (before) {
            const index = found.findIndex((container) => container.Id === before[0]);
            if (index < 0) return { message: `No such container: ${before[0]}` };
            found = found.slice(index + 1);
        }
        return found.slice(0, limit);
    }

    // Is there a server at this address?
    connect(address) {
        return this.isUp && address === this.address;
    }

    // The bytes that answer a request over a plain connection, or null if there are none
    request(text) {
        const [, method, path] = text.match(/^([A-Z]+) (\S+) HTTP\/1\.0\r\n\r\n$/) ?? [];
        const [, id, what] = path?.match(/^\/containers\/([^/]+)(?:\/(.+))?$/) ?? [];
        if (!SHORT_ID.test(id)) throw new Error(`Sent the request ${JSON.stringify(text)}`);
        this.requests.push(`${method} ${path}`);
        if (this.isSilent) return null;
        if (this.hangsUp) return Buffer.alloc(0);
        if (this.refusal) return errorResponse(this.refusal.status, this.refusal.message);

        const container = this.containers.find((other) => other.Id.startsWith(id));
        if (!container) return errorResponse("404 Not Found", `No such container: ${id}`);
        if (method === "POST") return this.act(container, what);
        if (method === "DELETE" && !what) return this.remove(container);
        if (method === "GET" && what === "logs?stdout=1&stderr=1&tail=100") {
            return response("200 OK", this.encodeLogs());
        }
        throw new Error(`Sent the request ${method} ${path}`);
    }

    act(container, action) {
        const id = container.Id;
        const isUp = UP_STATES.includes(container.State);
        const isPaused = container.State === "paused";
        switch (action) {
            case "start":
                if (isPaused) {
                    return conflict("cannot start a paused container, try unpause instead");
                }
                if (isUp) return response("304 Not Modified");
                return this.change(container, "running", this.statusAfterStart);
            case "restart":
                return this.change(container, "running", this.statusAfterStart);
            case "stop":
                if (!isUp) return response("304 Not Modified");
                return this.change(container, "exited", "Exited (0) Less than a second ago");
            case "kill":
                if (!isUp) {
                    return conflict(`cannot kill container: ${id}: container ${id} is not running`);
                }
                return this.change(container, "exited", "Exited (137) Less than a second ago");
            case "pause":
                if (!isUp) return conflict(`container ${id} is not running`);
                if (isPaused) return conflict(`container ${id} is already paused`);
                if (/health/.test(container.Status)) this.withHealthCheck.add(container);
                return this.change(container, "paused", `${upTime(container)} (Paused)`);
            case "unpause":
                if (!isPaused) {
                    const message = `Container ${id} is not paused`;
                    return errorResponse("500 Internal Server Error", message);
                }
                // Docker calls it unhealthy until the next health check, up to 30 seconds later
                return this.change(
                    container,
                    "running",
                    upTime(container) + (this.withHealthCheck.has(container) ? " (unhealthy)" : ""),
                );
        }
        throw new Error(`Docker does not know the action "${action}"`);
    }

    change(container, state, status) {
        container.State = state;
        container.Status = status;
        return response("204 No Content");
    }

    remove(container) {
        const { State, Names } = container;
        if (UP_STATES.includes(State)) {
            const reason =
                State === "paused"
                    ? "container is paused and must be unpaused first"
                    : `container is ${State}: stop the container before removing or force remove`;
            return conflict(`cannot remove container "${Names[0]}": ${reason}`);
        }
        this.containers = this.containers.filter((other) => other !== container);
        return response("204 No Content");
    }

    // Without a terminal, each line is in a frame: its source, three zeros, and its length.
    // Docker cuts lines into parts of 16 KB.
    encodeLogs() {
        if (this.hasTerminal) return Buffer.from(this.logs.map((line) => line + "\r\n").join(""));
        const frames = this.logs.flatMap((line, i) => {
            const bytes = Buffer.from(line + "\n");
            const parts = [];
            for (let start = 0; start < bytes.length; start += 16384) {
                const part = bytes.subarray(start, start + 16384);
                const header = Buffer.from([1 + (i % 2), 0, 0, 0, 0, 0, 0, 0]);
                header.writeUInt32BE(part.length, 4);
                parts.push(header, part);
            }
            return parts;
        });
        return Buffer.concat(frames);
    }
}

function response(status, body = "") {
    const headers =
        `HTTP/1.0 ${status}\r\nApi-Version: 1.52\r\n` +
        "Content-Type: application/vnd.docker.raw-stream\r\nServer: Docker/29.1.3 (linux)\r\n\r\n";
    return Buffer.concat([Buffer.from(headers), Buffer.from(body)]);
}

function errorResponse(status, message) {
    return response(status, message === undefined ? "" : JSON.stringify({ message }) + "\n");
}

const upTime = (container) => container.Status.replace(/ \(.*\)$/, "");
const conflict = (message) => errorResponse("409 Conflict", message);

// A container as Docker describes it, which is up unless "details" say something else
export function container(name, details = {}) {
    const id = createHash("sha256").update(name).digest("hex");
    const labels = ["config-hash", "container-number", "depends_on", "image", "oneoff", "project"];
    return {
        Id: id,
        Names: [`/${name}`],
        Image: "nginx:1.29",
        ImageID: `sha256:${id}`,
        Command: "/docker-entrypoint.sh nginx",
        Created: Date.UTC(2026, 11, 24, 18) / 1000,
        Ports: [],
        Labels: Object.fromEntries(
            labels.map((label) => [`com.docker.compose.${label}`, id.slice(0, 40)]),
        ),
        State: "running",
        Status: "Up 2 days",
        HostConfig: { NetworkMode: "bridge" },
        NetworkSettings: {
            Networks: {
                bridge: {
                    IPAMConfig: null,
                    Links: null,
                    Aliases: null,
                    MacAddress: "02:42:ac:11:00:02",
                    NetworkID: id,
                    EndpointID: id,
                    Gateway: "172.17.0.1",
                    IPAddress: "172.17.0.2",
                    IPPrefixLen: 16,
                    GlobalIPv6Address: "",
                    DNSNames: null,
                },
            },
        },
        Mounts: [],
        ...details,
    };
}

// The given number of containers, of which every third is not up
export function containers(count) {
    return Array.from({ length: count }, (_, i) => {
        const isUp = i % 3 !== 2;
        return container(`my_app-${i + 1}`, {
            State: isUp ? "running" : "exited",
            Status: isUp ? `Up ${i + 2} days` : `Exited (0) ${i + 2} hours ago`,
        });
    });
}
