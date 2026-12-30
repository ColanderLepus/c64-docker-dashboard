// The Ultimate's command interface, with the parts that the program uses: the HTTP target
// and the TCP connections of the network target. It answers like firmware 1.2.1, but
// throws an error if the program does something that it should never do.

// Registers
const CONTROL = 0xdf1c; // write
const STATE = 0xdf1c; // read
const COMMAND = 0xdf1d; // write
const ID = 0xdf1d; // read
const DATA = 0xdf1e;
const STATUS = 0xdf1f;

// States, in bits 4 and 5 of the state register
const IDLE = 0;
const BUSY = 1;
const LAST_BLOCK = 2;
const MORE_BLOCKS = 3;

const MAX_HANDLES = 16;
const MAX_BLOCK = 895; // longer replies come in several blocks
const MAX_JSON_BYTES = 16383;
const MAX_JSON_VALUES = 1000; // and names

const SOCKET = 5; // the number of the TCP connection
const NOTHING_YET = [0xff, 0xff];

const latin1 = (bytes) => Buffer.from(bytes).toString("latin1");

export class Ultimate {
    constructor(docker) {
        this.docker = docker;

        // What can go wrong, for the tests to set
        this.hasHttp = true; // older firmware has no HTTP target
        this.hangsAt = Infinity; // the number of the first command without an answer
        this.isSlow = false; // is data from the network late now and then?
        this.losesConnections = false; // instead of receiving anything
        this.maxRead = Infinity; // bytes that arrive at a time
        this.hasInterrupt = false; // for the C64, which does not handle it

        this.commands = 0; // so far
        this.refusedJson = 0; // responses that were too big
        this.reads = 0; // of a TCP connection

        this.state = IDLE;
        this.command = [];
        this.blocks = [];
        this.data = [];
        this.status = [];
        this.requests = []; // the URL of each header handle
        this.bodies = []; // the JSON of each body handle
        this.connection = null; // { unread: bytes, or null if the server stays silent }
    }

    get isHanging() {
        return this.commands >= this.hangsAt;
    }

    // Whenever the program waits for a key, it should be done with the Ultimate.
    checkIdle() {
        if (this.isHanging) return;
        if (this.state !== IDLE) throw new Error("The last reply was not accepted");
        if (this.connection) throw new Error("A connection was left open");
    }

    read(address) {
        switch (address) {
            case ID:
                return this.hasInterrupt ? 0x49 : 0xc9;
            case STATE:
                if (this.state === BUSY && !this.isHanging) this.showBlock();
                return (
                    (this.data.length ? 0x80 : 0) |
                    (this.status.length ? 0x40 : 0) |
                    (this.state << 4)
                );
            case DATA:
                return this.data.shift() ?? 0;
            case STATUS:
                return this.status.shift() ?? 0;
        }
    }

    write(address, value) {
        if (address === COMMAND) {
            if (this.state !== IDLE) throw new Error("Sent a command before the last one was done");
            this.command.push(value);
        }
        if (address !== CONTROL) return;
        if (value & 0x01) this.run();
        if (value & 0x02) this.acceptBlock();
        if (value & 0x04) this.abort();
    }

    showBlock() {
        const block = this.blocks.shift();
        this.data = [...block.data];
        this.status = [...Buffer.from(block.status)];
        this.state = this.blocks.length ? MORE_BLOCKS : LAST_BLOCK;
    }

    acceptBlock() {
        if (this.data.length || this.status.length) throw new Error("Did not read the whole reply");
        this.state = this.state === MORE_BLOCKS ? BUSY : IDLE;
    }

    abort() {
        this.state = IDLE;
        this.command = [];
        this.data = [];
        this.status = [];
        this.connection = null;
    }

    run() {
        const [target, code, ...parameters] = this.command;
        this.command = [];
        ++this.commands;
        this.state = BUSY;
        if (this.isHanging) return;

        const [data, status] = this.runTarget(target, code, parameters);
        this.blocks = [];
        for (let i = 0; i === 0 || i < data.length; i += MAX_BLOCK) {
            this.blocks.push({ data: data.slice(i, i + MAX_BLOCK), status });
        }
    }

    // These return the data and the status of the reply.
    runTarget(target, code, parameters) {
        if (target === 0x03) return this.runNetwork(code, parameters);
        if (target === 0x06 && this.hasHttp) return this.runHttp(code, parameters);
        if (target === 0x06) return [[], "21,UNKNOWN COMMAND"];
        throw new Error(`Sent a command to target ${target}`);
    }

    runHttp(code, parameters) {
        switch (code) {
            case 0x10: // FREE_ALL
                this.requests = [];
                this.bodies = [];
                return [[], "000 OK"];

            case 0x11: { // HEADER_CREATE: the method, and the URL
                const [method, ...url] = parameters;
                if (method !== 1) throw new Error(`Used the method ${method} instead of GET`);
                return [[this.addHandle(this.requests, latin1(url))], "000 OK"];
            }
            case 0x31: { // EXCHANGE: the handles of the request, and of its body
                const [request, body] = parameters;
                if (body !== 0xff) throw new Error("Sent a body with a GET");
                return this.exchange(this.requests[request]);
            }
            case 0x2a: { // BODY_QUERY: a handle, and a path like "%0/Ports%1/Type"
                const [body, ...path] = parameters;
                const value = findValue(this.bodies[body], latin1(path));
                if (value === undefined) return [[], "404 KEY NOT PRESENT"];
                return [encodeValue(value), "000 OK"];
            }
        }
        throw new Error(`Sent the command ${code} to the HTTP target`);
    }

    addHandle(list, item) {
        if (list.length === MAX_HANDLES) throw new Error("Ran out of handles");
        return list.push(item) - 1;
    }

    exchange(url) {
        const json = this.docker.get(url);
        if (json === undefined) return [[], "503 SERVICE UNAVAILABLE"];

        const isTooBig = Buffer.byteLength(JSON.stringify(json)) > MAX_JSON_BYTES;
        if (isTooBig || countValues(json) > MAX_JSON_VALUES) {
            ++this.refusedJson;
            return [[], "400 NO VALID JSON"];
        }
        const response = this.addHandle(this.requests, "a response");
        return [[response, this.addHandle(this.bodies, json)], this.docker.status];
    }

    runNetwork(code, parameters) {
        switch (code) {
            case 0x07: { // OPEN_TCP: the port, and the host with a 0 at the end
                const [low, high, ...host] = parameters;
                if (host.pop() !== 0) throw new Error("Sent a host without a 0 at the end");
                if (this.connection) throw new Error("Opened a second connection");
                const isOpen = this.docker.connect(`${latin1(host)}:${low + 256 * high}`);
                if (!isOpen) return [[], "11,ERROR ON CONNECT: 111"];
                this.connection = { unread: null };
                return [[SOCKET], "00,OK"];
            }
            case 0x11: { // WRITE_SOCKET
                const [socket, ...bytes] = parameters;
                this.checkSocket(socket);
                this.connection.unread = this.docker.request(latin1(bytes));
                return [[bytes.length & 0xff, bytes.length >> 8], "00,OK"];
            }
            case 0x10: { // READ_SOCKET: at most so many bytes
                const [socket, low, high] = parameters;
                this.checkSocket(socket);
                return this.readSocket(low + 256 * high);
            }
            case 0x09: // CLOSE_SOCKET
                this.checkSocket(parameters[0]);
                this.connection = null;
                return [[], "00,OK"];
        }
        throw new Error(`Sent the command ${code} to the network target`);
    }

    checkSocket(socket) {
        if (!this.connection) throw new Error("Used a connection that is closed");
        if (socket !== SOCKET) throw new Error(`Used the connection ${socket}`);
    }

    // The data follows its length, which is -1 if there is none yet. At the end, the
    // firmware closes its side of the connection too.
    readSocket(size) {
        ++this.reads;
        if (this.losesConnections) return [NOTHING_YET, "02,NO DATA: 104"];
        const { unread } = this.connection;
        if (!unread || (this.isSlow && this.reads % 2)) return [NOTHING_YET, "02,NO DATA: 11"];
        if (!unread.length) {
            this.connection = null;
            return [[0, 0], "01,CONNECTION CLOSED BY HOST"];
        }
        const part = unread.subarray(0, Math.min(size, this.maxRead));
        this.connection.unread = unread.subarray(part.length);
        return [[part.length & 0xff, part.length >> 8, ...part], "00,OK"];
    }
}

// Follows a path, in which "/" leads to a name in an object and "%" to an item of an array.
function findValue(json, path) {
    let value = json;
    for (const step of path.match(/%\d+|[^%/]+/g)) {
        const isItem = step.startsWith("%");
        if (value === null || typeof value !== "object" || Array.isArray(value) !== isItem) {
            return undefined;
        }
        value = value[isItem ? step.slice(1) : step];
    }
    return value;
}

// A type, and the value: 4 bytes for a number, or a length and that many bytes or items
function encodeValue(value) {
    if (value === null) return encodeValue(0);
    if (typeof value === "boolean") return Buffer.from([2, value ? 1 : 0]);
    if (typeof value === "number") {
        const bytes = Buffer.from([1, 0, 0, 0, 0]);
        bytes.writeInt32LE(value, 1);
        return bytes;
    }
    if (typeof value === "string") return Buffer.concat([Buffer.from([3]), withLength(value)]);
    if (Array.isArray(value)) {
        return Buffer.concat([Buffer.from([5, value.length & 0xff]), ...value.map(encodeValue)]);
    }
    const entries = Object.entries(value);
    return Buffer.concat([
        Buffer.from([4, entries.length & 0xff]),
        ...entries.flatMap(([key, item]) => [withLength(key), encodeValue(item)]),
    ]);
}

function withLength(text) {
    const bytes = Buffer.from(text).subarray(0, 0xff);
    return Buffer.concat([Buffer.from([bytes.length]), bytes]);
}

function countValues(json) {
    if (json === null || typeof json !== "object") return 1;
    const names = Array.isArray(json) ? 0 : Object.keys(json).length;
    return Object.values(json).reduce((count, value) => count + countValues(value), 1 + names);
}
