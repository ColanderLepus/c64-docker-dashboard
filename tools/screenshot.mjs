// Saves the screen of a C64 Ultimate as a PNG, by reading its memory over the network.
// Usage: node screenshot.mjs <address> <character ROM> <file.png>
// The character ROM is a file that comes with VICE: C64/chargen-901225-01.bin
// If the Ultimate has a network password, set it in C64U_PASSWORD.
// Works for text in the C64's own characters; not for sprites, bitmaps or other fonts.
import { readFile, writeFile } from "node:fs/promises";
import { deflateSync } from "node:zlib";

const [address, romFile, pngFile] = process.argv.slice(2);
if (!address || !romFile || !pngFile) {
    console.error("Usage: node screenshot.mjs <address> <character ROM> <file.png>");
    process.exit(2);
}

const SCALE = 2;
const BORDER_X = 32;
const BORDER_Y = 36;
const WIDTH = 320 + 2 * BORDER_X;
const HEIGHT = 200 + 2 * BORDER_Y;

// Monitors differ, so these are only one version of the C64's 16 colors.
const PALETTE =
    "000000ffffff81333875cec88e3c9756ac4d2e2c9bedf171" +
    "8e5029553800c46c714a4a4a7b7b7ba9ff9f706debb2b2b2";

const headers = {};
if (process.env.C64U_PASSWORD) headers["X-Password"] = process.env.C64U_PASSWORD;

async function readMemory(start, length) {
    const url = `http://${address}/v1/machine:readmem?address=${start.toString(16)}&length=${length}`;
    const response = await fetch(url, { headers, signal: AbortSignal.timeout(10000) });
    if (response.status === 403) throw new Error("wrong or missing network password (C64U_PASSWORD)");
    if (!response.ok) throw new Error(`HTTP ${response.status}: ${await response.text()}`);
    const data = Buffer.from(await response.arrayBuffer());
    if (data.length !== length) throw new Error(`got ${data.length} bytes instead of ${length}`);
    return data;
}

// Returns the color number of every pixel, row by row.
async function readScreen() {
    const vic = await readMemory(0xd000, 0x30);
    const bank = (3 - ((await readMemory(0xdd00, 1))[0] & 3)) * 0x4000;
    const fontOffset = ((vic[0x18] >> 1) & 7) * 0x800;

    if (vic[0x11] & 0x60 || vic[0x16] & 0x10) throw new Error("the screen is not in normal text mode");
    // The VIC chip sees the character ROM only here.
    if ((bank !== 0 && bank !== 0x8000) || (fontOffset !== 0x1000 && fontOffset !== 0x1800)) {
        throw new Error("the program uses its own font");
    }

    const font = (await readFile(romFile)).subarray(fontOffset - 0x1000);
    const text = await readMemory(bank + (vic[0x18] >> 4) * 0x400, 1000);
    const colors = await readMemory(0xd800, 1000);
    const pixels = Buffer.alloc(WIDTH * HEIGHT, vic[0x20] & 15);

    for (let y = 0; y < 200; ++y) {
        for (let x = 0; x < 320; ++x) {
            const cell = (y >> 3) * 40 + (x >> 3);
            const isSet = font[text[cell] * 8 + (y & 7)] & (0x80 >> (x & 7));
            pixels[(y + BORDER_Y) * WIDTH + x + BORDER_X] = (isSet ? colors[cell] : vic[0x21]) & 15;
        }
    }
    return pixels;
}

function crc32(data) {
    let crc = ~0;
    for (const byte of data) {
        crc ^= byte;
        for (let bit = 0; bit < 8; ++bit) crc = (crc >>> 1) ^ (crc & 1 ? 0xedb88320 : 0);
    }
    return ~crc >>> 0;
}

function pngChunk(type, data) {
    const chunk = Buffer.alloc(data.length + 12);
    chunk.writeUInt32BE(data.length, 0);
    chunk.write(type, 4, "latin1");
    data.copy(chunk, 8);
    chunk.writeUInt32BE(crc32(chunk.subarray(4, data.length + 8)), data.length + 8);
    return chunk;
}

function toPng(pixels) {
    const header = Buffer.alloc(13);
    header.writeUInt32BE(WIDTH * SCALE, 0);
    header.writeUInt32BE(HEIGHT * SCALE, 4);
    header[8] = 8; // bits per pixel
    header[9] = 3; // colors come from a palette

    const rowLength = 1 + WIDTH * SCALE; // each row starts with its filter type, 0
    const rows = Buffer.alloc(rowLength * HEIGHT * SCALE);
    for (let y = 0; y < HEIGHT * SCALE; ++y) {
        for (let x = 0; x < WIDTH * SCALE; ++x) {
            rows[y * rowLength + 1 + x] = pixels[Math.floor(y / SCALE) * WIDTH + Math.floor(x / SCALE)];
        }
    }

    return Buffer.concat([
        Buffer.from("89504e470d0a1a0a", "hex"),
        pngChunk("IHDR", header),
        pngChunk("PLTE", Buffer.from(PALETTE, "hex")),
        pngChunk("IDAT", deflateSync(rows)),
        pngChunk("IEND", Buffer.alloc(0)),
    ]);
}

try {
    await writeFile(pngFile, toPng(await readScreen()));
    console.log(`Saved ${pngFile}`);
} catch (error) {
    const reason = error.cause?.code ?? error.message;
    console.error(`Could not take a screenshot of ${address}: ${reason}`);
    process.exitCode = 1;
}
