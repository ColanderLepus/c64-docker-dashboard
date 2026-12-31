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
        this.measured = []; // the names of the containers whose usage was requested

        this.statusAfterStart = "Up Less than a second";
        this.withHealthCheck = new Set(); // the containers that had one before a pause
        this.logs = []; // the lines of every container
        this.hasTerminal = false; // logs are sent as they are then
        this.details = {}; // by name: { healthLog: [[exit code, output]...], restartPolicy: "no" }
        this.usage = {}; // by name, what differs from USAGE
        this.isOld = false; // before version 29, the usage was sent in another order
        this.status = "200 OK"; // of every list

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

    // The details of a container, with the names in the same order as Docker
    inspect({ Id, Names, Created, State, Mounts }) {
        const name = Names[0]?.slice(1);
        const { healthLog, restartPolicy = "no", environment = [] } = this.details[name] ?? {};
        const state = {
            ...{ Status: State, Running: State === "running", Pid: 1234, ExitCode: 0, Error: "" },
            ...{ StartedAt: "2026-12-30T18:00:00.1Z", FinishedAt: "0001-01-01T00:00:00Z" },
        };
        if (healthLog !== undefined) {
            const Log = (healthLog ?? []).map(([ExitCode, Output]) => {
                const Start = "2026-12-30T18:00:00.123456789+01:00";
                return { Start, End: Start, ExitCode, Output };
            });
            state.Health = { Status: "unhealthy", FailingStreak: 3, Log: healthLog && Log };
        }
        const json = JSON.stringify({
            Id,
            Created: new Date(Created * 1000).toISOString().replace("Z", "456789Z"),
            Path: "/docker-entrypoint.sh",
            Args: ["nginx"],
            State: state,
            Name: Names[0],
            RestartCount: 0,
            HostConfig: {
                Binds: null,
                NetworkMode: "bridge",
                RestartPolicy: { Name: restartPolicy, MaximumRetryCount: 0 },
            },
            Mounts,
            Config: { Env: environment },
        });
        return json.replace(/[<>&]/g, (c) => `\\u00${c.charCodeAt(0).toString(16)}`) + "\n";
    }

    // Is there a server at this address? Capitals make no difference in a name.
    connect(address) {
        return this.isUp && address.toLowerCase() === this.address;
    }

    // The bytes that answer a request over a plain connection, or null if there are none
    request(text) {
        const [, method, path] = text.match(/^([A-Z]+) (\S+) HTTP\/1\.0\r\n\r\n$/) ?? [];
        const [, id, what] = path?.match(/^\/containers\/([^/]+)(?:\/(.+))?$/) ?? [];
        if (!SHORT_ID.test(id)) throw new Error(`Sent the request ${JSON.stringify(text)}`);
        const container = this.containers.find((other) => other.Id.startsWith(id));
        const isMeasured = method === "GET" && what === "stats?stream=0&one-shot=1";
        if (isMeasured) this.measured.push(container?.Names[0].slice(1));
        else this.requests.push(`${method} ${path}`);
        if (this.isSilent) return null;
        if (this.hangsUp) return Buffer.alloc(0);
        if (this.refusal) return errorResponse(this.refusal.status, this.refusal.message);

        if (!container) return errorResponse("404 Not Found", `No such container: ${id}`);
        if (isMeasured) return response("200 OK", this.measure(container));
        if (method === "GET" && what === "json") return response("200 OK", this.inspect(container));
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

    // What a container has used so far. Each time, a few more seconds have passed.
    measure(container) {
        const name = container.Names[0].slice(1);
        const isUp = ["running", "paused"].includes(container.State);
        const usage = { ...USAGE, ...this.usage[name] };
        if (isUp) {
            usage.time += usage.seconds * 1e9;
            usage.cpuTime += (usage.seconds * 1e9 * usage.cpu) / 100;
            this.usage[name] = usage;
        }
        const id = `"name":"/${name}","id":"${container.Id}"`;
        const cpu = `"cpu_stats":${cpuJson(isUp && usage)}`;
        const oldCpu = `"precpu_stats":${cpuJson(usage.isMeasuredTwice && usage)}`;
        const memory = `"memory_stats":${memoryJson(isUp && usage)}`;
        const read = '"read":"2026-12-30T18:00:00.123456789Z"';
        const oldRead = '"preread":"0001-01-01T00:00:00Z"';
        const parts = this.isOld
            ? [read, oldRead, OTHER_USAGE, cpu, oldCpu, memory, id, NETWORKS]
            : [id, '"os_type":"linux"', read, cpu, memory, NETWORKS, OTHER_USAGE, oldRead, oldCpu];
        return `{${parts.join(",")}}\n`;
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
                const header = Buffer.from([2 - (i % 2), 0, 0, 0, 0, 0, 0, 0]);
                header.writeUInt32BE(part.length, 4);
                parts.push(header, part);
            }
            return parts;
        });
        return Buffer.concat(frames);
    }
}

// The usage of a container, unless a test says something else
const USAGE = {
    cpu: 5, // percent of one CPU
    cpus: 8, // in the server
    memory: 100 * 1024 ** 2,
    cache: 20 * 1024 ** 2, // more memory, which can be freed
    seconds: 3, // between two measurements
    time: 8640123456789012, // since the server was started, in nanoseconds
    cpuTime: 123456789012345,
};

const NO_THROTTLING =
    '"throttling_data":{"periods":0,"throttled_periods":0,"throttled_time":0}';
const OTHER_USAGE =
    '"pids_stats":{"current":27,"limit":38029},"blkio_stats":{"io_service_bytes_recursive":' +
    '[{"major":259,"minor":0,"op":"read","value":81920},' +
    '{"major":259,"minor":0,"op":"write","value":16384}],"io_serviced_recursive":null,' +
    '"io_queue_recursive":null,"io_service_time_recursive":null,"io_wait_time_recursive":null,' +
    '"io_merged_recursive":null,"io_time_recursive":null,"sectors_recursive":null},' +
    '"num_procs":0,"storage_stats":{}';
const NETWORKS =
    '"networks":{"eth0":{"rx_bytes":1524366,"rx_packets":8413,"rx_errors":0,"rx_dropped":0,' +
    '"tx_bytes":963210,"tx_packets":6127,"tx_errors":0,"tx_dropped":0}}';

// Numbers in JSON can have more digits than JavaScript's can hold exactly.
function cpuJson(usage) {
    if (!usage) {
        const none = '"total_usage":0,"usage_in_kernelmode":0,"usage_in_usermode":0';
        return `{"cpu_usage":{${none}},${NO_THROTTLING}}`;
    }
    const total = BigInt(Math.round(usage.cpuTime));
    const kernel = total / 3n;
    const system = BigInt(Math.round(usage.time)) * BigInt(usage.cpus);
    return (
        `{"cpu_usage":{"total_usage":${total},"usage_in_kernelmode":${kernel},` +
        `"usage_in_usermode":${total - kernel}},"system_cpu_usage":${system},` +
        `"online_cpus":${usage.cpus},${NO_THROTTLING}}`
    );
}

function memoryJson(usage) {
    if (!usage || !usage.memory) return "{}";
    const { memory, cache } = usage;
    const stats = {
        ...{ active_anon: 4096, active_file: 12288, anon: memory, anon_thp: 0, file: cache },
        ...{ file_dirty: 0, file_mapped: 8192, file_writeback: 0, inactive_anon: memory },
        ...{ inactive_file: cache, kernel_stack: 442368, pgactivate: 0, pgdeactivate: 0 },
        ...{ pgfault: 48213, pglazyfree: 0, pglazyfreed: 0, pgmajfault: 12, pgrefill: 0 },
        ...{ pgscan: 0, pgsteal: 0, shmem: 0, slab: 1893264, slab_reclaimable: 1204512 },
        ...{ slab_unreclaimable: 688752, sock: 0, thp_collapse_alloc: 0, thp_fault_alloc: 0 },
        ...{ unevictable: 0, workingset_activate: 0, workingset_nodereclaim: 0 },
        ...{ workingset_refault: 0 },
    };
    return JSON.stringify({ usage: memory + cache, stats, limit: 33366855680 });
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
