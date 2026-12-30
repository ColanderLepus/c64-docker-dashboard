// Builds the program, and tests it on a simulated C64, with an Ultimate and a Docker server
// that are simulated too.
//
// Usage: node tests/run.mjs <folder with the C64's ROMs> [test...]
// For example: node tests/run.mjs path/to/VICE/C64 list logs
//
// If cl65 is not in the PATH, set CL65 to where it is.
import { execFileSync, spawnSync } from "node:child_process";
import { cpSync, existsSync, mkdtempSync, readdirSync, readFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { basename, dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const tests = dirname(fileURLToPath(import.meta.url));
const project = dirname(tests);
const compiler = process.env.CL65 ?? "cl65";
const [romFolder, ...names] = process.argv.slice(2);

if (!romFolder) {
    console.error("Usage: node tests/run.mjs <folder with the C64's ROMs> [test...]");
    process.exit(2);
}
for (const rom of ["basic-901226-01.bin", "kernal-901227-03.bin"]) {
    if (existsSync(join(romFolder, rom))) continue;
    console.error(`There is no ${rom} in ${romFolder}`);
    process.exit(2);
}

const allTests = readdirSync(tests).filter((file) => file.endsWith(".test.mjs"));
const files = names.length ? names.map((name) => `${name}.test.mjs`) : allTests;
const unknown = files.find((file) => !allTests.includes(file));
if (unknown) {
    console.error(`There is no test called "${basename(unknown, ".test.mjs")}"`);
    process.exit(2);
}

// The compiler puts files next to the sources, so it gets a copy of them.
const buildFolder = mkdtempSync(join(tmpdir(), "dockman64-"));
try {
    build();
    const { status } = spawnSync(
        process.execPath,
        ["--test", ...files.map((file) => join(tests, file))],
        {
            stdio: "inherit",
            env: {
                ...process.env,
                DOCKMAN64_BUILD: buildFolder,
                DOCKMAN64_ROMS: resolve(romFolder),
            },
        },
    );
    process.exitCode = status ?? 1;
} catch (error) {
    const reason = error.code === "ENOENT" ? `there is no ${compiler}` : error.message;
    console.error(`Could not build the program: ${reason}`);
    process.exitCode = 1;
} finally {
    rmSync(buildFolder, { recursive: true });
}

// Uses the same files and options as Visual Studio Code.
function build() {
    const config = JSON.parse(readFileSync(join(project, "project-config.json"), "utf8"));
    cpSync(join(project, "src"), join(buildFolder, "src"), { recursive: true });
    execFileSync(
        compiler,
        [
            ...["-t", "c64", "-m", "map.txt", "-o", "dockman64.prg"],
            ...config.compilerFlags,
            ...config.linkerFlags,
            ...config.sources,
        ],
        { cwd: buildFolder, stdio: "inherit" },
    );
}
