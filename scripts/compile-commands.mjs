import { execFileSync } from 'node:child_process';
import { existsSync, readdirSync, readFileSync, writeFileSync } from 'node:fs';
import { createRequire } from 'node:module';
import { dirname, isAbsolute, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const scriptDir = dirname(fileURLToPath(import.meta.url));
const projectRoot = resolve(scriptDir, '..');
const require = createRequire(import.meta.url);
const isWindows = process.platform === 'win32';

const configurations = ['Release', 'Debug'];

const log = message=> console.log(`[discordpp-js] ${message}`);
const warn = message => console.warn(`[discordpp-js] ${message}`);

export function resolveNodeGyp() {
    try {
        return require.resolve('node-gyp/bin/node-gyp.js');
    } catch {
        // Fall back to the node-gyp bundled with the npm installation.
    }

    const candidates = isWindows
        ? [resolve(dirname(process.execPath), 'node_modules', 'npm', 'node_modules', 'node-gyp', 'bin', 'node-gyp.js')]
        : [
            resolve(dirname(process.execPath), '..', 'lib', 'node_modules', 'npm', 'node_modules', 'node-gyp', 'bin', 'node-gyp.js'),
            resolve(dirname(process.execPath), '..', 'lib', 'node_modules', 'node-gyp', 'bin', 'node-gyp.js'),
        ];

    for (const candidate of candidates) if (existsSync(candidate)) return candidate;
    return null;
}

function findSdkIncludeDir() {
    const explicit = process.env.DISCORD_SOCIAL_SDK_INCLUDE;
    if (explicit && existsSync(join(explicit, 'discordpp.h'))) return resolve(explicit);

    const roots = [];
    if (process.env.DISCORD_SOCIAL_SDK_PATH) roots.push(resolve(process.env.DISCORD_SOCIAL_SDK_PATH));
    roots.push(
        resolve(projectRoot, '..', 'discord_social_sdk'),
        resolve(projectRoot, 'discord_social_sdk'),
        resolve(projectRoot, 'sdk'),
        resolve(projectRoot, 'native', 'discord-sdk'),
    );

    for (const root of roots) {
        for (const candidate of [join(root, 'include'), root]) {
            if (existsSync(join(candidate, 'discordpp.h'))) return candidate;
        }
    }

    return null;
}

function splitShellCommand(command) {
    const args = [];
    let current = '';
    let started = false;
    let quote = null;

    for (let index = 0; index < command.length; index += 1) {
        const char = command[index];

        if (quote === "'") {
            if (char === "'") quote = null;
            else current += char;
            continue;
        }

        if (quote === '"') {
            if (char === '\\') {
                const next = command[index + 1] ?? '';
                if (next === '"' || next === '\\' || next === '`' || next === '$') {
                    current += next;
                    index += 1;
                }
                else current += char;
            }
            else if (char === '"') quote = null;
            else current += char;
            continue;
        }

        if (char === '\\') {
            const next = command[index + 1];
            if (next !== undefined) {
                current += next;
                index += 1;
                started = true;
            }
            continue;
        }

        if (char === '"' || char === "'") {
            quote = char;
            started = true;
            continue;
        }

        if (char === ' ' || char === '\t' || char === '\n' || char === '\r') {
            if (started) {
                args.push(current);
                current = '';
                started = false;
            }
            continue;
        }

        current += char;
        started = true;
    }

    if (started) args.push(current);
    return args;
}

const normalizeForCompare = value => isWindows ? value.replace(/\//g, '\\').toLowerCase() : value;
const samePath = (a, b) => normalizeForCompare(a) === normalizeForCompare(b);
const compilerNames = new Set(['c++', 'g++', 'cc', 'gcc', 'clang', 'clang++', 'cl', 'clang-cl']);

function isCompilerToken(token) {
    const base = token.replace(/^.*[\\/]/, '').replace(/\.exe$/i, '').toLowerCase();
    return compilerNames.has(base);
}

function optimizationFlag(level) {
    if (level === '0') return '/Od';
    if (level === '1' || level === 's' || level === 'z') return '/O1';
    return '/O2';
}

function toClangClArguments(rawArgs, file, driver) {
    const args = [];
    let hasStd = false;
    let hasZcCplusplus = false;

    for (let index = 0; index < rawArgs.length; index += 1) {
        const arg = rawArgs[index];

        if (isCompilerToken(arg) || samePath(arg, file)) continue;

        if (arg === '-isystem' || arg === '/isystem') {
            const next = rawArgs[index + 1];
            if (next !== undefined) {
                args.push(`/I${next}`);
                index += 1;
            }
            continue;
        }

        if (arg === '/Zc:__cplusplus' || arg === '-Zc:__cplusplus' || arg === '/zc:__cplusplus') {
            hasZcCplusplus = true;
            args.push('/Zc:__cplusplus');
            continue;
        }

        if (arg === '-fexceptions') {
            args.push('/EHsc');
            continue;
        }

        if (arg === '-fno-exceptions') {
            args.push('/EHs-c-');
            continue;
        }

        if (arg === '-frtti') {
            args.push('/GR');
            continue;
        }

        if (arg === '-fno-rtti') {
            args.push('/GR-');
            continue;
        }

        if (/^-O[0-3sz]$/.test(arg)) {
            args.push(optimizationFlag(arg.slice(2)));
            continue;
        }

        if (arg.startsWith('-std=') || arg.startsWith('/std=')) {
            const value = arg.slice(5).replace(/^gnu/, '');
            if (value.startsWith('c++')) {
                args.push(`/std:c++${value.slice(3)}`);
                hasStd = true;
            } else {
                args.push(`/std:${value}`);
            }
            continue;
        }

        if (arg.startsWith('-std:') || arg.startsWith('/std:')) {
            if (arg.slice(5).startsWith('c++')) hasStd = true;
            args.push(arg.startsWith('/') ? arg : `/${arg.slice(1)}`);
            continue;
        }

        if (arg === '-c' || arg === '/c') {
            args.push('/c');
            continue;
        }

        const separated = ['-I', '/I', '-D', '/D', '-U', '/U', '-FI', '/FI'];
        if (separated.includes(arg)) {
            const next = rawArgs[index + 1];
            if (next !== undefined) {
                args.push(`/${arg.slice(1)}${next}`);
                index += 1;
            }
            continue;
        }

        if (arg.startsWith('-isystem')) {
            args.push(`/I${arg.slice('-isystem'.length)}`);
            continue;
        }

        if (arg.startsWith('-I') || arg.startsWith('/I')) {
            args.push(`/I${arg.slice(2)}`);
            continue;
        }

        if (arg.startsWith('-D') || arg.startsWith('/D')) {
            args.push(`/D${arg.slice(2)}`);
            continue;
        }

        if (arg.startsWith('-U') || arg.startsWith('/U')) {
            args.push(`/U${arg.slice(2)}`);
            continue;
        }

        if (arg.startsWith('-W')) continue;

        args.push(arg);
    }

    if (!hasStd) args.push('/std:c++20');
    if (!hasZcCplusplus) args.push('/Zc:__cplusplus');

    return [driver, ...args, file];
}

function toUnixArguments(rawArgs, file) {
    const args = rawArgs.filter((arg) => !samePath(arg, file));
    if (args.length === 0) return [file];

    const [driver, ...rest] = args;
    return [driver, ...rest, file];
}

function readConfigGypi() {
    const configPath = resolve(projectRoot, 'build', 'config.gypi');
    if (!existsSync(configPath)) return null;

    try {
        const text = readFileSync(configPath, 'utf8').replace(/^#.*$/gm, '');
        return JSON.parse(text);
    } catch {
        return null;
    }
}

function hostToolsetDirectory() {
    if (process.arch === 'arm64') return 'Hostarm64';
    if (process.arch === 'ia32') return 'Hostx86';
    return 'Hostx64';
}

function targetToolsetDirectory() {
    if (process.arch === 'arm64') return 'arm64';
    if (process.arch === 'ia32') return 'x86';
    return 'x64';
}

function compareVersionsDescending(a, b) {
    const left = a.split('.').map((part) => Number.parseInt(part, 10) || 0);
    const right = b.split('.').map((part) => Number.parseInt(part, 10) || 0);

    for (let index = 0; index < Math.max(left.length, right.length); index += 1) {
        const diff = (right[index] ?? 0) - (left[index] ?? 0);
        if (diff !== 0) return diff;
    }

    return 0;
}

function findClUnderMsvcTools(msvcToolsDir) {
    if (!existsSync(msvcToolsDir)) return null;

    let versions;
    try {
        versions = readdirSync(msvcToolsDir, { withFileTypes: true })
            .filter((entry) => entry.isDirectory())
            .map((entry) => entry.name)
            .sort(compareVersionsDescending);
    } catch {
        return null;
    }

    const host = hostToolsetDirectory();
    for (const version of versions) {
        const candidates = [
            join(msvcToolsDir, version, 'bin', host, targetToolsetDirectory(), 'cl.exe'),
            join(msvcToolsDir, version, 'bin', host, 'x64', 'cl.exe'),
        ];

        for (const candidate of candidates) {
            if (existsSync(candidate)) return candidate;
        }
    }

    return null;
}

function resolveMsvcCompiler() {
    const override = process.env.DISCORD_SOCIAL_SDK_CL ?? process.env.CL_EXE;
    if (override && existsSync(override)) return resolve(override);

    const vcToolsInstallDir = process.env.VCToolsInstallDir;
    if (vcToolsInstallDir) {
        const found = findClUnderMsvcTools(resolve(vcToolsInstallDir));
        if (found) return found;
    }

    const visualStudioRoots = [];
    const msbuildPath = readConfigGypi()?.variables?.msbuild_path;
    if (typeof msbuildPath === 'string' && msbuildPath) {
        visualStudioRoots.push(resolve(dirname(msbuildPath), '..', '..', '..'));
    }

    if (process.env.VSINSTALLDIR) visualStudioRoots.push(process.env.VSINSTALLDIR);
    if (process.env.ProgramFiles) {
        for (const edition of ['BuildTools', 'Community', 'Professional', 'Enterprise', 'Preview']) {
            visualStudioRoots.push(join(process.env.ProgramFiles, 'Microsoft Visual Studio', '2022', edition));
        }
    }

    for (const root of visualStudioRoots) {
        const found = findClUnderMsvcTools(join(root, 'VC', 'Tools', 'MSVC'));
        if (found) return found;
    }

    try {
        const output = execFileSync('where.exe', ['cl.exe'], {
            encoding: 'utf8',
            stdio: ['ignore', 'pipe', 'ignore'],
        });
        const first = output.split(/\r?\n/).map((line) => line.trim()).find(Boolean);
        if (first && existsSync(first)) return first;
    } catch {
        // cl.exe is not on PATH outside of a Developer Command Prompt.
    }

    warn('Could not locate cl.exe; falling back to "cl.exe". Install the Visual Studio C++ workload for full IntelliSense.');
    return 'cl.exe';
}

export function generateCompileCommands({ sdkIncludeDir } = {}) {
    const nodeGyp = resolveNodeGyp();
    if (!nodeGyp) throw new Error('node-gyp was not found. Run "npm install" first.');

    const env = { ...process.env };
    if (sdkIncludeDir) env.DISCORD_SOCIAL_SDK_INCLUDE = sdkIncludeDir;

    log('dumping compile_commands.json via "node-gyp configure -- -f compile_commands_json"');
    execFileSync(process.execPath, [nodeGyp, 'configure', '--', '-f', 'compile_commands_json'], {
        cwd: projectRoot,
        stdio: 'inherit',
        env,
    });

    const dumpPath = configurations
        .map((configuration) => resolve(projectRoot, 'build', configuration, 'compile_commands.json'))
        .find((candidate) => existsSync(candidate));

    if (!dumpPath) {
        throw new Error('gyp did not produce build/<configuration>/compile_commands.json.');
    }

    const dump = JSON.parse(readFileSync(dumpPath, 'utf8'));
    if (!Array.isArray(dump) || dump.length === 0) throw new Error(`No compile commands were found in ${dumpPath}.`);

    const driver = isWindows ? resolveMsvcCompiler() : 'c++';
    const entries = [];
    const seen = new Set();

    for (const item of dump) {
        if (!item || typeof item.command !== 'string' || typeof item.file !== 'string') continue;

        const file = isAbsolute(item.file) ? item.file : resolve(projectRoot, item.file);
        const key = normalizeForCompare(file);
        if (seen.has(key)) continue;
        seen.add(key);

        const rawArgs = splitShellCommand(item.command);
        const args = isWindows
            ? toClangClArguments(rawArgs, file, driver)
            : toUnixArguments(rawArgs, file);

        entries.push({ directory: projectRoot, file, arguments: args });
    }

    if (entries.length === 0) throw new Error(`No usable compile commands were found in ${dumpPath}.`);

    entries.sort((a, b) => a.file.localeCompare(b.file));

    const output = resolve(projectRoot, 'compile_commands.json');
    writeFileSync(output, `${JSON.stringify(entries, null, 2)}\n`);

    return { count: entries.length, output, dumpPath };
}

function main() {
    const sdkIncludeDir = findSdkIncludeDir();

    if (!sdkIncludeDir) {
        warn('Discord Social SDK headers were not found; the database will use binding.gyp\'s default sdk/include path.');
        warn('Set DISCORD_SOCIAL_SDK_PATH (or DISCORD_SOCIAL_SDK_INCLUDE) and re-run "npm run compdb".');
    }

    try {
        const { count, output } = generateCompileCommands({ sdkIncludeDir });
        log(`wrote ${count} compile command(s) to ${output}`);
    } catch (error) {
        console.error(`[discordpp-js] Failed to generate compile_commands.json: ${error?.message ?? error}`);
        process.exit(1);
    }
}

const invokedPath = process.argv[1] ? resolve(process.argv[1]) : '';
if (invokedPath === fileURLToPath(import.meta.url)) main();
