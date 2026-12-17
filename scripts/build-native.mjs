import { execFileSync } from 'node:child_process';
import { cpSync, existsSync, mkdirSync, readdirSync, renameSync, unlinkSync } from 'node:fs';
import { basename, dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

import { generateCompileCommands, resolveNodeGyp } from './compile-commands.mjs';

const scriptDir = dirname(fileURLToPath(import.meta.url));
const projectRoot = resolve(scriptDir, '..');

const arch = process.arch;
const buildOutputDir = resolve(projectRoot, 'build', 'Release');
const prebuildOutputDir = resolve(projectRoot, 'prebuilds', `${process.platform}-${arch}`);

function findRecursive(rootDir, fileNames, excludeSegments = []) {
    if (!existsSync(rootDir)) return null;

    const targets = fileNames.map((name) => name.toLowerCase());
    const excluded = excludeSegments.map((segment) => segment.toLowerCase());
    const pending = [rootDir];

    while (pending.length > 0) {
        const current = pending.pop();
        let entries;

        try { entries = readdirSync(current, { withFileTypes: true }); }
        catch { continue; }

        for (const entry of entries) {
            const fullPath = join(current, entry.name);

            if (entry.isDirectory()) {
                if (excluded.includes(entry.name.toLowerCase())) continue;
                pending.push(fullPath);
            }
            else if (entry.isFile() && targets.includes(entry.name.toLowerCase())) return fullPath;
        }
    }

    return null;
}

function getPlatformArtifacts() {
    const archPrefix = arch === 'arm64' ? 'arm64/' : '';

    if (process.platform === 'win32') {
        return {
            libNames: ['discord_partner_sdk.lib'],
            libCandidates: [
                `lib/release/${archPrefix}discord_partner_sdk.lib`,
                'lib/release/discord_partner_sdk.lib',
                'lib/discord_partner_sdk.lib',
            ],
            runtimeNames: ['discord_partner_sdk.dll'],
            runtimeCandidates: [
                `bin/release/${archPrefix}discord_partner_sdk.dll`,
                'bin/release/discord_partner_sdk.dll',
                'bin/discord_partner_sdk.dll',
            ],
        };
    }

    if (process.platform === 'darwin') {
        return {
            libNames: ['libdiscord_partner_sdk.dylib'],
            libCandidates: [
                'lib/release/libdiscord_partner_sdk.dylib',
                `lib/release/${arch}/libdiscord_partner_sdk.dylib`,
                'lib/libdiscord_partner_sdk.dylib',
            ],
            runtimeNames: ['libdiscord_partner_sdk.dylib'],
            runtimeCandidates: [
                'lib/release/libdiscord_partner_sdk.dylib',
                `lib/release/${arch}/libdiscord_partner_sdk.dylib`,
                'lib/libdiscord_partner_sdk.dylib',
            ],
        };
    }

    // Linux and other Unix-like platforms.
    return {
        libNames: ['libdiscord_partner_sdk.so'],
        libCandidates: [
            'lib/release/libdiscord_partner_sdk.so',
            `lib/release/${arch}/libdiscord_partner_sdk.so`,
            'lib/libdiscord_partner_sdk.so',
        ],
        runtimeNames: ['libdiscord_partner_sdk.so'],
        runtimeCandidates: [
            'lib/release/libdiscord_partner_sdk.so',
            `lib/release/${arch}/libdiscord_partner_sdk.so`,
            'lib/libdiscord_partner_sdk.so',
        ],
    };
}

function firstExisting(baseDir, candidates) {
    for (const relative of candidates) {
        const candidate = resolve(baseDir, relative);
        if (existsSync(candidate)) return candidate;
    }

    return null;
}

function resolveSdkRoot() {
    const candidates = [];
    if (process.env.DISCORD_SOCIAL_SDK_PATH) candidates.push(resolve(process.env.DISCORD_SOCIAL_SDK_PATH));

    candidates.push(resolve(projectRoot, '..', 'discord_social_sdk'));
    candidates.push(resolve(projectRoot, 'discord_social_sdk'));
    candidates.push(resolve(projectRoot, 'sdk'));
    candidates.push(resolve(projectRoot, 'native', 'discord-sdk'));

    for (const candidate of candidates) if (existsSync(candidate)) return candidate;

    return candidates[candidates.length - 1];
}

function findHeader(sdkRoot) {
    const direct = [
        join(sdkRoot, 'include', 'discordpp.h'),
        join(sdkRoot, 'discordpp.h'),
    ];

    for (const candidate of direct) {
        if (existsSync(candidate)) return candidate;
    }

    return findRecursive(sdkRoot, ['discordpp.h']);
}

function fail(lines) {
    console.error(lines.join('\n'));
    process.exit(1);
}

const sdkRoot = resolveSdkRoot();
const headerPath = findHeader(sdkRoot);

if (!headerPath) {
    fail([
        `[discordpp-js] discordpp.h was not found. Looked in: ${sdkRoot}`,
        '',
        'To build from source set DISCORD_SOCIAL_SDK_PATH to the extracted',
        'Discord Social SDK folder (the one with include/discordpp.h and lib/release/).',
        'It is also auto-detected from ../discord_social_sdk, ./discord_social_sdk, ./sdk.',
    ]);
}

const includeDir = dirname(headerPath);
const sdkBase = basename(includeDir).toLowerCase() === 'include' ? dirname(includeDir) : includeDir;
const artifacts = getPlatformArtifacts();
const fallbackExcludes = ['debug', 'krisp', ...(arch === 'arm64' ? [] : ['arm64'])];

const libraryPath = firstExisting(sdkBase, artifacts.libCandidates)
    ?? findRecursive(sdkBase, artifacts.libNames, fallbackExcludes);

if (!libraryPath) {
    fail([
        `[discordpp-js] The Discord partner SDK library was not found for ${process.platform}/${arch}.`,
        `Looked under: ${sdkBase}`,
    ]);
}

const nodeGypBinary = resolveNodeGyp();
if (!nodeGypBinary) fail(['[discordpp-js] Could not resolve node-gyp. Run "npm install" first.']);

try {
    execFileSync(process.execPath, [nodeGypBinary, 'rebuild'], {
        cwd: projectRoot,
        stdio: 'inherit',
        env: {
            ...process.env,
            DISCORD_SOCIAL_SDK_INCLUDE: includeDir,
            DISCORD_SOCIAL_SDK_LIB: libraryPath,
        },
    });
} catch (error) {
    console.error('[discordpp-js] Native build failed.');
    process.exit(typeof error?.status === 'number' ? error.status : 1);
}

const addonName = 'discord-social-sdk.node';
const builtAddon = join(buildOutputDir, addonName);

if (!existsSync(builtAddon)) fail([`[discordpp-js] Built addon was not found at: ${builtAddon}`]);

try {
    const compileCommands = generateCompileCommands({ sdkIncludeDir: includeDir });
    console.log(`[discordpp-js] compile_commands.json (${compileCommands.count} entries) -> ${compileCommands.output}`);
} catch (error) {
    console.warn(`[discordpp-js] Warning: could not generate compile_commands.json: ${error?.message ?? error}`);
}

const runtimePath = firstExisting(sdkBase, artifacts.runtimeCandidates) ?? findRecursive(sdkBase, artifacts.runtimeNames, fallbackExcludes);

function replaceFile(source, destination) {
    try {
        cpSync(source, destination);
    } catch (error) {
        if (process.platform !== 'win32') throw error;

        // A running game may hold the previous DLL/addon open. Rename it out of
        // the way (allowed on Windows even while loaded), copy the new file in,
        // and best-effort delete the stale copy.
        const staleDir = resolve(projectRoot, '.cache', 'stale');
        mkdirSync(staleDir, { recursive: true });
        const stale = resolve(staleDir, `${basename(destination)}.old-${Date.now()}`);
        if (existsSync(destination)) {
            renameSync(destination, stale);
            try {
                cpSync(source, destination);
            } catch (copyError) {
                renameSync(stale, destination);
                throw copyError;
            }
            try {
                unlinkSync(stale);
            } catch {
                // Still mapped by a running process; cleaned up on next run.
            }
            return;
        }
        throw error;
    }
}

mkdirSync(prebuildOutputDir, { recursive: true });
replaceFile(builtAddon, join(prebuildOutputDir, addonName));

if (runtimePath) {
    const runtimeName = basename(runtimePath);
    replaceFile(runtimePath, join(buildOutputDir, runtimeName));
    replaceFile(runtimePath, join(prebuildOutputDir, runtimeName));
} else {
    console.warn(`[discordpp-js] Warning: ${artifacts.runtimeNames.join('/')} was not found.`);
}

console.log(`[discordpp-js] Built ${process.platform}-${arch} prebuild -> ${prebuildOutputDir}`);

