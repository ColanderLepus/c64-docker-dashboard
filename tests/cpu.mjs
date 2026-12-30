// The C64's processor, which counts its clock cycles.
//
// It knows the documented instructions, except for BRK and SED (decimal mode): neither the
// program nor the ROMs use these, so getting there means that something went wrong.

const CARRY = 0x01;
const ZERO = 0x02;
const NO_INTERRUPTS = 0x04;
const DECIMAL = 0x08;
const BREAK = 0x10;
const ALWAYS_SET = 0x20;
const OVERFLOW = 0x40;
const NEGATIVE = 0x80;

const ACCUMULATOR = -1; // instead of an address

// How each addressing mode finds the address that an instruction works on
const MODES = {
    imp: () => 0,
    acc: () => ACCUMULATOR,
    imm: (cpu) => cpu.pc++,
    rel: (cpu) => {
        const offset = cpu.nextByte();
        return (cpu.pc + (offset < 0x80 ? offset : offset - 0x100)) & 0xffff;
    },
    zp: (cpu) => cpu.nextByte(),
    zpx: (cpu) => (cpu.nextByte() + cpu.x) & 0xff,
    zpy: (cpu) => (cpu.nextByte() + cpu.y) & 0xff,
    abs: (cpu) => cpu.nextWord(),
    absx: (cpu) => cpu.addIndex(cpu.nextWord(), cpu.x),
    absy: (cpu) => cpu.addIndex(cpu.nextWord(), cpu.y),
    ind: (cpu) => cpu.readPointer(cpu.nextWord()),
    indx: (cpu) => cpu.readPointer((cpu.nextByte() + cpu.x) & 0xff),
    indy: (cpu) => cpu.addIndex(cpu.readPointer(cpu.nextByte()), cpu.y),
};

const OPERATIONS = {
    LDA: (cpu, address) => (cpu.a = cpu.setFlags(cpu.read(address))),
    LDX: (cpu, address) => (cpu.x = cpu.setFlags(cpu.read(address))),
    LDY: (cpu, address) => (cpu.y = cpu.setFlags(cpu.read(address))),
    STA: (cpu, address) => cpu.write(address, cpu.a),
    STX: (cpu, address) => cpu.write(address, cpu.x),
    STY: (cpu, address) => cpu.write(address, cpu.y),

    TAX: (cpu) => (cpu.x = cpu.setFlags(cpu.a)),
    TAY: (cpu) => (cpu.y = cpu.setFlags(cpu.a)),
    TXA: (cpu) => (cpu.a = cpu.setFlags(cpu.x)),
    TYA: (cpu) => (cpu.a = cpu.setFlags(cpu.y)),
    TSX: (cpu) => (cpu.x = cpu.setFlags(cpu.stack)),
    TXS: (cpu) => (cpu.stack = cpu.x),

    PHA: (cpu) => cpu.push(cpu.a),
    PLA: (cpu) => (cpu.a = cpu.setFlags(cpu.pull())),
    PHP: (cpu) => cpu.push(cpu.flags | BREAK),
    PLP: (cpu) => cpu.pullFlags(),

    AND: (cpu, address) => (cpu.a = cpu.setFlags(cpu.a & cpu.read(address))),
    ORA: (cpu, address) => (cpu.a = cpu.setFlags(cpu.a | cpu.read(address))),
    EOR: (cpu, address) => (cpu.a = cpu.setFlags(cpu.a ^ cpu.read(address))),
    ADC: (cpu, address) => cpu.add(cpu.read(address)),
    SBC: (cpu, address) => cpu.add(cpu.read(address) ^ 0xff),
    CMP: (cpu, address) => cpu.compare(cpu.a, cpu.read(address)),
    CPX: (cpu, address) => cpu.compare(cpu.x, cpu.read(address)),
    CPY: (cpu, address) => cpu.compare(cpu.y, cpu.read(address)),
    BIT: (cpu, address) => {
        const value = cpu.read(address);
        cpu.setFlag(ZERO, (value & cpu.a) === 0);
        cpu.setFlag(OVERFLOW, value & 0x40);
        cpu.setFlag(NEGATIVE, value & 0x80);
    },

    INC: (cpu, address) => cpu.write(address, cpu.setFlags((cpu.read(address) + 1) & 0xff)),
    DEC: (cpu, address) => cpu.write(address, cpu.setFlags((cpu.read(address) - 1) & 0xff)),
    INX: (cpu) => (cpu.x = cpu.setFlags((cpu.x + 1) & 0xff)),
    DEX: (cpu) => (cpu.x = cpu.setFlags((cpu.x - 1) & 0xff)),
    INY: (cpu) => (cpu.y = cpu.setFlags((cpu.y + 1) & 0xff)),
    DEY: (cpu) => (cpu.y = cpu.setFlags((cpu.y - 1) & 0xff)),

    ASL: (cpu, address) => cpu.shiftLeft(address, 0),
    ROL: (cpu, address) => cpu.shiftLeft(address, cpu.flags & CARRY),
    LSR: (cpu, address) => cpu.shiftRight(address, 0),
    ROR: (cpu, address) => cpu.shiftRight(address, cpu.flags & CARRY),

    JMP: (cpu, address) => (cpu.pc = address),
    JSR: (cpu, address) => {
        cpu.pushWord((cpu.pc - 1) & 0xffff);
        cpu.pc = address;
    },
    RTS: (cpu) => (cpu.pc = (cpu.pullWord() + 1) & 0xffff),
    RTI: (cpu) => {
        cpu.pullFlags();
        cpu.pc = cpu.pullWord();
    },

    BCC: (cpu, address) => cpu.branch(address, !(cpu.flags & CARRY)),
    BCS: (cpu, address) => cpu.branch(address, cpu.flags & CARRY),
    BNE: (cpu, address) => cpu.branch(address, !(cpu.flags & ZERO)),
    BEQ: (cpu, address) => cpu.branch(address, cpu.flags & ZERO),
    BVC: (cpu, address) => cpu.branch(address, !(cpu.flags & OVERFLOW)),
    BVS: (cpu, address) => cpu.branch(address, cpu.flags & OVERFLOW),
    BPL: (cpu, address) => cpu.branch(address, !(cpu.flags & NEGATIVE)),
    BMI: (cpu, address) => cpu.branch(address, cpu.flags & NEGATIVE),

    CLC: (cpu) => cpu.setFlag(CARRY, false),
    SEC: (cpu) => cpu.setFlag(CARRY, true),
    CLI: (cpu) => cpu.setFlag(NO_INTERRUPTS, false),
    SEI: (cpu) => cpu.setFlag(NO_INTERRUPTS, true),
    CLV: (cpu) => cpu.setFlag(OVERFLOW, false),
    CLD: (cpu) => cpu.setFlag(DECIMAL, false),
    NOP: () => {},
};

// The addressing modes of each instruction, as mode:opcode:cycles. With a "+", it takes one
// more cycle if adding the index leads to another page of 256 bytes.
const TABLE = `
    LDA imm:A9:2 zp:A5:3 zpx:B5:4 abs:AD:4 absx:BD:4+ absy:B9:4+ indx:A1:6 indy:B1:5+
    LDX imm:A2:2 zp:A6:3 zpy:B6:4 abs:AE:4 absy:BE:4+
    LDY imm:A0:2 zp:A4:3 zpx:B4:4 abs:AC:4 absx:BC:4+
    STA zp:85:3 zpx:95:4 abs:8D:4 absx:9D:5 absy:99:5 indx:81:6 indy:91:6
    STX zp:86:3 zpy:96:4 abs:8E:4
    STY zp:84:3 zpx:94:4 abs:8C:4
    AND imm:29:2 zp:25:3 zpx:35:4 abs:2D:4 absx:3D:4+ absy:39:4+ indx:21:6 indy:31:5+
    ORA imm:09:2 zp:05:3 zpx:15:4 abs:0D:4 absx:1D:4+ absy:19:4+ indx:01:6 indy:11:5+
    EOR imm:49:2 zp:45:3 zpx:55:4 abs:4D:4 absx:5D:4+ absy:59:4+ indx:41:6 indy:51:5+
    ADC imm:69:2 zp:65:3 zpx:75:4 abs:6D:4 absx:7D:4+ absy:79:4+ indx:61:6 indy:71:5+
    SBC imm:E9:2 zp:E5:3 zpx:F5:4 abs:ED:4 absx:FD:4+ absy:F9:4+ indx:E1:6 indy:F1:5+
    CMP imm:C9:2 zp:C5:3 zpx:D5:4 abs:CD:4 absx:DD:4+ absy:D9:4+ indx:C1:6 indy:D1:5+
    CPX imm:E0:2 zp:E4:3 abs:EC:4
    CPY imm:C0:2 zp:C4:3 abs:CC:4
    BIT zp:24:3 abs:2C:4
    INC zp:E6:5 zpx:F6:6 abs:EE:6 absx:FE:7
    DEC zp:C6:5 zpx:D6:6 abs:CE:6 absx:DE:7
    ASL acc:0A:2 zp:06:5 zpx:16:6 abs:0E:6 absx:1E:7
    ROL acc:2A:2 zp:26:5 zpx:36:6 abs:2E:6 absx:3E:7
    LSR acc:4A:2 zp:46:5 zpx:56:6 abs:4E:6 absx:5E:7
    ROR acc:6A:2 zp:66:5 zpx:76:6 abs:6E:6 absx:7E:7
    JMP abs:4C:3 ind:6C:5
    JSR abs:20:6
    RTS imp:60:6
    RTI imp:40:6
    BCC rel:90:2
    BCS rel:B0:2
    BNE rel:D0:2
    BEQ rel:F0:2
    BVC rel:50:2
    BVS rel:70:2
    BPL rel:10:2
    BMI rel:30:2
    TAX imp:AA:2
    TAY imp:A8:2
    TXA imp:8A:2
    TYA imp:98:2
    TSX imp:BA:2
    TXS imp:9A:2
    PHA imp:48:3
    PLA imp:68:4
    PHP imp:08:3
    PLP imp:28:4
    INX imp:E8:2
    DEX imp:CA:2
    INY imp:C8:2
    DEY imp:88:2
    CLC imp:18:2
    SEC imp:38:2
    CLI imp:58:2
    SEI imp:78:2
    CLV imp:B8:2
    CLD imp:D8:2
    NOP imp:EA:2
`;

const INSTRUCTIONS = new Array(256).fill(null);
for (const line of TABLE.trim().split("\n")) {
    const [name, ...variants] = line.trim().split(" ");
    for (const variant of variants) {
        const [mode, opcode, cycles] = variant.split(":");
        INSTRUCTIONS[parseInt(opcode, 16)] = {
            operation: OPERATIONS[name],
            findAddress: MODES[mode],
            cycles: parseInt(cycles),
            pageCycle: cycles.endsWith("+") ? 1 : 0,
        };
    }
}

export const hex = (number) => "$" + number.toString(16).toUpperCase().padStart(4, "0");

export class Cpu {
    // The memory is anything with read(address) and write(address, value).
    constructor(memory) {
        this.memory = memory;
        this.a = 0;
        this.x = 0;
        this.y = 0;
        this.stack = 0xff;
        this.flags = ALWAYS_SET | NO_INTERRUPTS;
        this.cycles = 0;
        this.crossedPage = false;
        this.pc = this.readWord(0xfffc);
    }

    // Runs one instruction.
    step() {
        const instruction = INSTRUCTIONS[this.memory.read(this.pc)];
        if (!instruction) throw new Error(`There is no valid instruction at ${hex(this.pc)}`);
        this.pc = (this.pc + 1) & 0xffff;
        this.crossedPage = false;
        const address = instruction.findAddress(this);
        this.cycles += instruction.cycles;
        if (this.crossedPage) this.cycles += instruction.pageCycle;
        instruction.operation(this, address);
    }

    // Returns false if interrupts are off.
    interrupt() {
        if (this.flags & NO_INTERRUPTS) return false;
        this.pushWord(this.pc);
        this.push(this.flags);
        this.flags |= NO_INTERRUPTS;
        this.pc = this.readWord(0xfffe);
        this.cycles += 7;
        return true;
    }

    // Returns from a subroutine without an error, as the ROM's routines do.
    returnOk() {
        this.setFlag(CARRY, false);
        this.pc = (this.pullWord() + 1) & 0xffff;
    }

    read(address) {
        return address === ACCUMULATOR ? this.a : this.memory.read(address);
    }

    write(address, value) {
        if (address === ACCUMULATOR) this.a = value;
        else this.memory.write(address, value);
    }

    readWord(address) {
        return this.memory.read(address) | (this.memory.read((address + 1) & 0xffff) << 8);
    }

    // The second byte comes from the same page, even if the pointer is at the end of it.
    readPointer(address) {
        const second = (address & 0xff00) | ((address + 1) & 0xff);
        return this.memory.read(address) | (this.memory.read(second) << 8);
    }

    nextByte() {
        const value = this.memory.read(this.pc);
        this.pc = (this.pc + 1) & 0xffff;
        return value;
    }

    nextWord() {
        return this.nextByte() | (this.nextByte() << 8);
    }

    addIndex(address, index) {
        const result = (address + index) & 0xffff;
        this.crossedPage = (address & 0xff00) !== (result & 0xff00);
        return result;
    }

    push(value) {
        this.memory.write(0x100 + this.stack, value);
        this.stack = (this.stack - 1) & 0xff;
    }

    pull() {
        this.stack = (this.stack + 1) & 0xff;
        return this.memory.read(0x100 + this.stack);
    }

    pushWord(value) {
        this.push(value >> 8);
        this.push(value & 0xff);
    }

    pullWord() {
        return this.pull() | (this.pull() << 8);
    }

    pullFlags() {
        this.flags = (this.pull() & ~BREAK) | ALWAYS_SET;
    }

    setFlag(flag, isSet) {
        this.flags = isSet ? this.flags | flag : this.flags & ~flag;
    }

    // Sets the flags that most instructions set for their result, and returns that.
    setFlags(value) {
        this.flags = (this.flags & ~(ZERO | NEGATIVE)) | (value & NEGATIVE) | (value ? 0 : ZERO);
        return value;
    }

    add(value) {
        const sum = this.a + value + (this.flags & CARRY);
        this.setFlag(CARRY, sum > 0xff);
        this.setFlag(OVERFLOW, ~(this.a ^ value) & (this.a ^ sum) & 0x80);
        this.a = this.setFlags(sum & 0xff);
    }

    compare(register, value) {
        this.setFlag(CARRY, register >= value);
        this.setFlags((register - value) & 0xff);
    }

    shiftLeft(address, lowestBit) {
        const value = this.read(address);
        this.setFlag(CARRY, value & 0x80);
        this.write(address, this.setFlags(((value << 1) & 0xff) | lowestBit));
    }

    shiftRight(address, carry) {
        const value = this.read(address);
        this.setFlag(CARRY, value & 0x01);
        this.write(address, this.setFlags((value >> 1) | (carry << 7)));
    }

    branch(address, isTaken) {
        if (!isTaken) return;
        this.cycles += (this.pc & 0xff00) === (address & 0xff00) ? 1 : 2;
        this.pc = address;
    }
}
