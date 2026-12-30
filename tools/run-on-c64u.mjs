// Sends a .prg to a C64 Ultimate over the network, which resets and runs it.
// Usage: node run-on-c64u.mjs <address> <file.prg>
// If the Ultimate has a network password, set it in C64U_PASSWORD.
import { readFile } from "node:fs/promises";

const [address, file] = process.argv.slice(2);
if (!address || !file) {
    console.error("Usage: node run-on-c64u.mjs <address> <file.prg>");
    process.exit(2);
}

const headers = { "Content-Type": "application/octet-stream" };
if (process.env.C64U_PASSWORD) headers["X-Password"] = process.env.C64U_PASSWORD;

try {
    const program = await readFile(file);
    const response = await fetch(`http://${address}/v1/runners:run_prg`, {
        method: "POST",
        headers,
        body: program,
        signal: AbortSignal.timeout(10000),
    });
    const reply = await response.text();
    if (response.status === 403) throw new Error("wrong or missing network password (C64U_PASSWORD)");
    if (!response.ok) throw new Error(`HTTP ${response.status}: ${reply}`);
    console.log(`Running on ${address} (${program.length} bytes sent)`);
} catch (error) {
    const reason = error.cause?.code ?? error.message;
    console.error(`Could not run ${file} on ${address}: ${reason}`);
    process.exitCode = 1;
}
