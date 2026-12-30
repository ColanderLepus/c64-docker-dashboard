// A disk drive with a disk in it, as seen from the C64: it opens files by name, sends and
// receives their bytes, and tells how that went on its command channel.
import { fromPetscii, toPetscii } from "./c64.mjs";

const COMMAND_CHANNEL = 15;

// What the C64 wants from a channel, in the upper half of the byte that selects it
const CLOSE = 0xe0;
const OPEN = 0xf0;

export class Drive {
    // The files are texts by name, for example { "dockman64.cfg": "10.0.0.10:2375\n" }. Their
    // lines end with a carriage return on the disk.
    constructor(files = {}, device = 8) {
        this.files = files;
        this.device = device;

        // What can go wrong, for the tests to set
        this.isOn = true;
        this.hasDisk = true;
        this.isWriteProtected = false;
        this.isFull = false;

        this.answer = "73,cbm dos v2.6 1541,00,00"; // until it gets something to do
        this.isSelected = false; // does the C64 talk to this device?
        this.channels = new Map();
        this.channel = null; // the selected one
        this.name = null; // the name so far, while a file is being opened
    }

    select(device) {
        this.isSelected = this.isOn && device === this.device;
        return this.isSelected;
    }

    selectChannel(value) {
        if (!this.isSelected) return;
        this.channel = value & 0x0f;
        if ((value & 0xf0) === OPEN) this.name = [];
        if ((value & 0xf0) === CLOSE) this.close(this.channel);
    }

    release() {
        if (this.isSelected && this.name) {
            this.open(this.channel, fromPetscii(this.name));
            this.name = null;
        }
        this.isSelected = false;
    }

    receive(byte) {
        if (!this.isSelected) return;
        if (this.name) this.name.push(byte);
        else this.channels.get(this.channel)?.written?.push(byte);
    }

    send() {
        if (this.channel === COMMAND_CHANNEL && !this.channels.has(COMMAND_CHANNEL)) {
            this.channels.set(COMMAND_CHANNEL, { unread: [...toPetscii(this.answer + "\n")] });
            this.answer = "00, ok,00,00";
        }
        const unread = this.channels.get(this.channel)?.unread;
        if (!unread?.length) return { byte: 0x0d, isLast: true, isError: true };
        const byte = unread.shift();
        const isLast = unread.length === 0;
        if (isLast && this.channel === COMMAND_CHANNEL) this.channels.delete(COMMAND_CHANNEL);
        return { byte, isLast, isError: false };
    }

    open(channel, name) {
        if (channel === COMMAND_CHANNEL) {
            if (name) this.answer = this.runCommand(name);
            return;
        }
        this.answer = this.openFile(channel, ...name.split(","));
    }

    openFile(channel, name, type, mode) {
        if (!this.hasDisk) return "74,drive not ready,00,00";
        if (type !== "s") throw new Error(`Opened "${name}" with the type "${type}"`);
        if (mode === "w") {
            if (this.isWriteProtected) return "26,write protect on,18,00";
            if (name in this.files) return "63,file exists,00,00";
            this.channels.set(channel, { name, written: [] });
        } else {
            if (!(name in this.files)) return "62, file not found,00,00";
            const bytes = Buffer.from(this.files[name].replaceAll("\n", "\r"));
            this.channels.set(channel, { unread: [...bytes] });
        }
        return "00, ok,00,00";
    }

    runCommand(command) {
        const name = command.match(/^s0:(.+)$/)?.[1]; // scratch: delete a file
        if (!name) throw new Error(`The drive does not know the command "${command}"`);
        if (!this.hasDisk) return "74,drive not ready,00,00";
        if (!(name in this.files)) return "01, files scratched,00,00";
        if (this.isWriteProtected) return "26,write protect on,18,00";
        delete this.files[name];
        return "01, files scratched,01,00";
    }

    close(channel) {
        const file = this.channels.get(channel);
        this.channels.delete(channel);
        if (!file?.written) return;
        if (this.isFull) this.answer = "72,disk full,00,00";
        this.files[file.name] = Buffer.from(file.written).toString().replaceAll("\r", "\n");
    }
}
