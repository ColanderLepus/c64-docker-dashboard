// A C64 that is real enough to run the program. It has the real ROMs, so the program is
// started by BASIC, and the KERNAL does the rest: the clock, the screen and the disk files.
import { Cpu, hex } from "./cpu.mjs";

const CYCLES_PER_SECOND = 985248; // of a PAL C64
const CYCLES_PER_INTERRUPT = 16421; // 60 times per second
const CYCLES_PER_LINE = 63;
const LINES = 312;

const SCREEN = 0x0400;
const COLORS = 0xd800;
const WIDTH = 40;
const HEIGHT = 25;

// Variables of the KERNAL and BASIC
const PROCESSOR_PORT = 0x01; // selects what is visible: ROM, RAM or I/O
const PROGRAM_END = 0x2d;
const DISK_STATUS = 0x90;
const DEVICE = 0xba;
const KEY_COUNT = 0xc6;
const KEY_BUFFER = 0x0277;

const PROGRAM_START = 0x0801;

// Nothing should take longer. If the Ultimate stops answering, the program may try three
// times, for 40 seconds each.
const MAX_SECONDS = 130;

// Screen codes, in the character set with lower case letters
const CHARACTERS =
    "@abcdefghijklmnopqrstuvwxyz[£]↑← !\"#$%&'()*+,-./0123456789:;<=>?" +
    "─ABCDEFGHIJKLMNOPQRSTUVWXYZ┼▒│▒▒ ▒▒▒_";

// PETSCII, for the keys and the files on disk: capitals are where ASCII has small letters
export const toPetscii = (text) =>
    Buffer.from(text.replace(/\n/g, "\r").replace(/[a-z]/g, (letter) => letter.toUpperCase()));
export const fromPetscii = (bytes) =>
    Buffer.from(bytes).toString("latin1").toLowerCase().replace(/\r/g, "\n");

export class C64 {
    // Without an Ultimate, its registers are missing, as in VICE.
    constructor(roms, drive, ultimate) {
        this.basic = roms.basic;
        this.kernal = roms.kernal;
        this.drive = drive;
        this.ultimate = ultimate;

        this.stopKey = false; // is RUN/STOP held down?

        this.memory = new Uint8Array(0x10000);
        this.memory[PROCESSOR_PORT] = 0x37;
        this.isOffLimits = new Uint8Array(0x10000);
        this.isWaiting = false; // for a key
        this.cpu = new Cpu(this);
        this.nextInterrupt = CYCLES_PER_INTERRUPT;

        this.untilKeyIsNeeded(); // BASIC is ready
    }

    // Starts the program as if it was loaded from the given drive. It may only write to its
    // own data, from "dataStart" up to "dataEnd".
    start(program, device) {
        const end = PROGRAM_START + program.bytes.length;
        this.memory.set(program.bytes, PROGRAM_START);
        this.memory[PROGRAM_END] = end & 0xff;
        this.memory[PROGRAM_END + 1] = end >> 8;
        this.memory[DEVICE] = device;

        this.isOffLimits.fill(1, SCREEN + WIDTH * HEIGHT, program.dataStart);
        this.isOffLimits.fill(1, program.dataEnd, 0xc800); // above it is the stack of cc65
        this.isOffLimits.fill(1, COLORS + WIDTH * HEIGHT, 0xdc00);
        this.isOffLimits.fill(1, 0xe000);

        this.type("run\n");
        return this.untilKeyIsNeeded();
    }

    // Presses a key, and waits until the program needs another one. Returns the time that
    // took, in milliseconds.
    press(key) {
        this.type(key);
        return this.untilKeyIsNeeded();
    }

    // Presses keys without waiting. At most 10 keys fit.
    type(keys) {
        const codes = typeof keys === "string" ? toPetscii(keys) : [keys];
        this.memory.set(codes, KEY_BUFFER);
        this.memory[KEY_COUNT] = codes.length;
    }

    // Lets some time pass.
    wait(seconds) {
        const end = this.cpu.cycles + seconds * CYCLES_PER_SECOND;
        while (this.cpu.cycles < end) this.step();
    }

    untilKeyIsNeeded() {
        const start = this.cpu.cycles;
        const latest = start + MAX_SECONDS * CYCLES_PER_SECOND;
        this.isWaiting = false;
        while (!this.isWaiting) {
            this.step();
            if (this.cpu.cycles > latest) {
                throw new Error(`Still busy at ${hex(this.cpu.pc)}, with this screen:\n${this}`);
            }
        }
        this.ultimate?.checkIdle();
        return ((this.cpu.cycles - start) / CYCLES_PER_SECOND) * 1000;
    }

    step() {
        const { cpu } = this;
        if (cpu.pc >= 0xed00 && cpu.pc < 0xef00 && this.serialRoutine(cpu.pc)) return;
        cpu.step();
        if (cpu.cycles >= this.nextInterrupt && cpu.interrupt()) {
            this.nextInterrupt = cpu.cycles + CYCLES_PER_INTERRUPT;
        }
    }

    // The KERNAL's routines that send bytes to the disk drive and back. The drive takes
    // their place, but the KERNAL does everything around them.
    serialRoutine(address) {
        const { cpu, drive } = this;
        switch (address) {
            case 0xed09: // TALK
            case 0xed0c: // LISTEN
                if (!drive.select(cpu.a)) this.memory[DISK_STATUS] |= 0x80; // not there
                break;
            case 0xedb9: // SECOND
            case 0xedc7: // TKSA
                drive.selectChannel(cpu.a);
                break;
            case 0xeddd: // CIOUT
                drive.receive(cpu.a);
                break;
            case 0xedfe: // UNLSN
            case 0xedef: // UNTLK
                drive.release();
                break;
            case 0xee13: { // ACPTR
                const { byte, isLast, isError } = drive.send();
                cpu.a = byte;
                if (isLast) this.memory[DISK_STATUS] |= 0x40;
                if (isError) this.memory[DISK_STATUS] |= 0x02;
                break;
            }
            default:
                return false;
        }
        cpu.returnOk();
        return true;
    }

    read(address) {
        if (address < 0xa000) {
            if (address === KEY_COUNT && !this.memory[KEY_COUNT]) this.isWaiting = true;
            return this.memory[address];
        }
        const visible = this.memory[PROCESSOR_PORT];
        if (address >= 0xe000) {
            if (visible & 2) return this.kernal[address - 0xe000];
        } else if (address >= 0xd000) {
            if (visible & 3) return this.readIo(address);
        } else if (address < 0xc000 && (visible & 3) === 3) {
            return this.basic[address - 0xa000];
        }
        return this.memory[address];
    }

    readIo(address) {
        switch (address) {
            case 0xd012: // the line that is being drawn
                return Math.floor(this.cpu.cycles / CYCLES_PER_LINE) % LINES & 0xff;
            case 0xdc01: // the keyboard, of which only RUN/STOP can be held down
                return this.stopKey && !(this.memory[0xdc00] & 0x80) ? 0x7f : 0xff;
            case 0xdf1c:
            case 0xdf1d:
            case 0xdf1e:
            case 0xdf1f:
                return this.ultimate ? this.ultimate.read(address) : 0xff;
        }
        return this.memory[address];
    }

    write(address, value) {
        if (this.isOffLimits[address] && this.cpu.pc < 0xa000) {
            throw new Error(`Wrote to ${hex(address)}, just before ${hex(this.cpu.pc)}`);
        }
        if (address >= 0xdf1c && address <= 0xdf1f) this.ultimate?.write(address, value);
        else this.memory[address] = value;
    }

    // The text on a row of the screen, without the spaces at the end
    row(number) {
        const start = SCREEN + number * WIDTH;
        const codes = [...this.memory.subarray(start, start + WIDTH)];
        return codes.map((code) => CHARACTERS[code & 0x7f] ?? "▒").join("").trimEnd();
    }

    rows(first, last) {
        return Array.from({ length: last - first + 1 }, (_, i) => this.row(first + i));
    }

    isReversed(row) {
        return this.memory[SCREEN + row * WIDTH] >= 0x80;
    }

    color(row, column) {
        return this.memory[COLORS + row * WIDTH + column] & 0x0f;
    }

    // The whole screen, for error messages
    toString() {
        return this.rows(0, HEIGHT - 1)
            .map((text) => `    |${text.padEnd(WIDTH)}|`)
            .join("\n");
    }
}
