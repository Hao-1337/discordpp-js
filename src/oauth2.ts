import { createHash, randomBytes } from 'node:crypto';

import type * as Types from './types.js';

/** Discord OAuth2 authorization endpoint. */
export const DISCORD_AUTHORIZE_URL = 'https://discord.com/oauth2/authorize';
/** Discord REST API base URL. */
export const DISCORD_API_URL = 'https://discord.com/api';
/** Discord OAuth2 token endpoint (code exchange, refresh). */
export const DISCORD_TOKEN_URL = `${DISCORD_API_URL}/oauth2/token`;
/** Discord OAuth2 token revocation endpoint. */
export const DISCORD_TOKEN_REVOKE_URL = `${DISCORD_API_URL}/oauth2/token/revoke`;
/** Discord current-user endpoint (`GET /users/@me`). */
export const DISCORD_ME_URL = `${DISCORD_API_URL}/users/@me`;

/** Default SDK presence scopes (`Client.getDefaultPresenceScopes()`). */
export const DEFAULT_PRESENCE_SCOPES = 'openid sdk.social_layer_presence';
/** Default SDK communication scopes (`Client.getDefaultCommunicationScopes()`). */
export const DEFAULT_COMMUNICATION_SCOPES = 'openid sdk.social_layer';

export type FetchLike = typeof fetch;

export interface PkcePair {
    verifier: string;
    challenge: string;
    method: 'S256';
}

export interface OAuth2ErrorInfo {
    status: number;
    code?: number | string;
    error?: string;
    errorDescription?: string;
    body?: unknown;
}

/**
 * Error returned by Discord's OAuth2 REST endpoints (or thrown while parsing
 * an unsuccessful response).
 */
export class OAuth2Error extends Error {
    readonly status: number;
    readonly code?: number | string;
    readonly error?: string;
    readonly errorDescription?: string;
    readonly body?: unknown;

    constructor(message: string, info: OAuth2ErrorInfo) {
        super(message);
        this.name = 'OAuth2Error';
        this.status = info.status;
        this.code = info.code;
        this.error = info.error;
        this.errorDescription = info.errorDescription;
        this.body = info.body;
        Object.setPrototypeOf(this, new.target.prototype);
    }
}

export interface AuthorizationUrlOptions {
    clientId: Types.IdInput;
    redirectUri: string;
    /** Space-separated scopes or an array. Defaults to presence scopes. */
    scopes?: string | readonly string[];
    /** Alias for `scopes`. */
    scope?: string | readonly string[];
    state?: string;
    nonce?: string;
    prompt?: string;
    /** Explicit S256 challenge string or `{ challenge, method }` object. */
    codeChallenge?: string | { challenge: string; method?: 'S256' | 's256' };
    /** If provided, the S256 challenge is computed automatically. */
    codeVerifier?: string;
    responseType?: 'code';
    /** Override the authorization endpoint (useful for testing/proxies). */
    authorizeUrl?: string;
    /** Extra query parameters appended verbatim (undefined values are omitted). */
    extraParams?: Record<string, string | undefined>;
}

export interface OAuth2TokenResponse {
    access_token: string;
    token_type: string;
    expires_in: number;
    refresh_token?: string;
    scope?: string;
    id_token?: string;
    [key: string]: unknown;
}

export interface OAuth2ClientCredentials {
    clientId: Types.IdInput;
    /** Only required for confidential clients; omit for public PKCE clients. */
    clientSecret?: string;
    /** Injectable fetch implementation (defaults to global `fetch`). */
    fetch?: FetchLike;
}

export interface ExchangeCodeOptions extends OAuth2ClientCredentials {
    code: string;
    redirectUri: string;
    codeVerifier?: string;
    scopes?: string | readonly string[];
}

export interface RefreshTokenOptions extends OAuth2ClientCredentials {
    refreshToken: string;
    scopes?: string | readonly string[];
}

export interface RevokeTokenOptions extends OAuth2ClientCredentials {
    token: string;
    tokenTypeHint?: 'access_token' | 'refresh_token';
}

export interface DiscordOAuth2User {
    id: Types.Id;
    username: string;
    discriminator?: string;
    global_name?: string | null;
    avatar?: string | null;
    email?: string;
    verified?: boolean;
    [key: string]: unknown;
}

function normalizeScopes(scopes: string | readonly string[] | undefined): string | undefined {
    if (scopes === undefined) return undefined;
    return typeof scopes === 'string' ? scopes : scopes.join(' ');
}

function isRecord(value: unknown): value is Record<string, unknown> {
    return typeof value === 'object' && value !== null && !Array.isArray(value);
}

/**
 * Generates a PKCE code verifier. 32 random bytes produce a 43-character
 * base64url string, which is within RFC 7636's 43-128 character range.
 */
export function generateCodeVerifier(byteLength = 32): string {
    if (!Number.isInteger(byteLength) || byteLength < 32 || byteLength > 96) throw new RangeError('PKCE byteLength must be an integer between 32 and 96');
    return randomBytes(byteLength).toString('base64url');
}

/** Computes the S256 PKCE code challenge for a verifier. */
export function generateCodeChallenge(verifier: string): string {
    if (typeof verifier !== 'string' || verifier.length === 0) throw new TypeError('PKCE code verifier must be a non-empty string');
    return createHash('sha256').update(verifier).digest('base64url');
}

/**
 * Creates a verifier/challenge pair. Pass the returned `verifier` to
 * `exchangeCode()` and the `challenge` to `createAuthorizationUrl()`.
 */
export function generatePkce(verifier: string = generateCodeVerifier()): PkcePair {
    return { verifier, challenge: generateCodeChallenge(verifier), method: 'S256' };
}

/**
 * Builds a Discord OAuth2 authorization URL with optional PKCE (S256).
 *
 * ```ts
 * const pkce = generatePkce();
 * const url = createAuthorizationUrl({
 *   clientId: '123',
 *   redirectUri: 'http://127.0.0.1/callback',
 *   scopes: ['identify', 'openid', 'sdk.social_layer'],
 *   codeChallenge: pkce.challenge,
 *   state: crypto.randomUUID(),
 * });
 * ```
 */
export function createAuthorizationUrl(options: AuthorizationUrlOptions): string {
    if (options.clientId === undefined || options.clientId === null) throw new TypeError("createAuthorizationUrl() requires 'clientId'");
    if (typeof options.redirectUri !== 'string' || options.redirectUri.length === 0) throw new TypeError("createAuthorizationUrl() requires 'redirectUri'");

    let explicitChallenge: string | undefined;
    if (typeof options.codeChallenge === 'string') explicitChallenge = options.codeChallenge;
    else if (options.codeChallenge) {
        if (options.codeChallenge.method !== undefined && options.codeChallenge.method.toLowerCase() !== 's256') throw new TypeError('Only the S256 code challenge method is supported');
        explicitChallenge = options.codeChallenge.challenge;
    }

    const computedChallenge = options.codeVerifier ? generateCodeChallenge(options.codeVerifier) : undefined;
    if (explicitChallenge !== undefined && computedChallenge !== undefined && explicitChallenge !== computedChallenge) throw new TypeError('codeChallenge does not match the S256 hash of codeVerifier');

    const challenge = explicitChallenge ?? computedChallenge;
    const scopes = normalizeScopes(options.scopes ?? options.scope) ?? DEFAULT_PRESENCE_SCOPES;
    const url = new URL(options.authorizeUrl ?? DISCORD_AUTHORIZE_URL);
    url.searchParams.set('response_type', options.responseType ?? 'code');
    url.searchParams.set('client_id', String(options.clientId));
    url.searchParams.set('scope', scopes);
    url.searchParams.set('redirect_uri', options.redirectUri);
    if (options.state !== undefined) url.searchParams.set('state', options.state);
    if (options.nonce !== undefined) url.searchParams.set('nonce', options.nonce);
    if (options.prompt !== undefined) url.searchParams.set('prompt', options.prompt);
    if (challenge !== undefined) {
        url.searchParams.set('code_challenge', challenge);
        url.searchParams.set('code_challenge_method', 'S256');
    }
    if (options.extraParams) for (const [key, value] of Object.entries(options.extraParams)) if (value !== undefined) url.searchParams.set(key, value);
    return url.toString();
}

async function parseResponse<T>(response: Response): Promise<T> {
    const text = await response.text();
    let body: unknown;
    if (text.length > 0) {
        try {
            body = JSON.parse(text);
        } catch {
            body = text;
        }
    }
    if (!response.ok) {
        const data = isRecord(body) ? body : {};
        const error = typeof data.error === 'string' ? data.error : undefined;
        const errorDescription = typeof data.error_description === 'string' ? data.error_description : undefined;
        const code = typeof data.code === 'number' || typeof data.code === 'string' ? data.code : undefined;
        const message = errorDescription ?? error ?? (typeof data.message === 'string' ? data.message : undefined) ?? `Discord OAuth2 request failed with status ${response.status}`;
        throw new OAuth2Error(message, { status: response.status, code, error, errorDescription, body });
    }
    if (response.status === 204 || text.trim().length === 0) return undefined as T;
    return body as T;
}

async function requestForm<T>(url: string, form: URLSearchParams, fetchImpl: FetchLike, signal?: AbortSignal): Promise<T> {
    const init: RequestInit = {
        method: 'POST',
        headers: {
            'Content-Type': 'application/x-www-form-urlencoded',
            Accept: 'application/json',
        },
        body: form.toString(),
    };
    if (signal) init.signal = signal;
    const response = await fetchImpl(url, init);
    return parseResponse<T>(response);
}

function assertNonEmpty(value: string, name: string): void {
    if (typeof value !== 'string' || value.length === 0) throw new TypeError(`'${name}' must be a non-empty string`);
}

/**
 * Exchanges an authorization code for tokens via
 * `POST https://discord.com/api/oauth2/token`.
 *
 * Public clients use PKCE (`codeVerifier`, no `clientSecret`); confidential
 * clients pass `clientSecret` instead.
 */
export async function exchangeCode(options: ExchangeCodeOptions): Promise<OAuth2TokenResponse> {
    assertNonEmpty(options.code, 'code');
    assertNonEmpty(options.redirectUri, 'redirectUri');

    const form = new URLSearchParams();
    form.set('client_id', String(options.clientId));
    form.set('grant_type', 'authorization_code');
    form.set('code', options.code);
    form.set('redirect_uri', options.redirectUri);
    if (options.codeVerifier) form.set('code_verifier', options.codeVerifier);
    if (options.clientSecret) form.set('client_secret', options.clientSecret);
    const scopes = normalizeScopes(options.scopes);
    if (scopes !== undefined) form.set('scope', scopes);

    return requestForm<OAuth2TokenResponse>(DISCORD_TOKEN_URL, form, options.fetch ?? fetch);
}

/** Refreshes an access token via `POST https://discord.com/api/oauth2/token`. */
export async function refreshToken(options: RefreshTokenOptions): Promise<OAuth2TokenResponse> {
    assertNonEmpty(options.refreshToken, 'refreshToken');

    const form = new URLSearchParams();
    form.set('client_id', String(options.clientId));
    form.set('grant_type', 'refresh_token');
    form.set('refresh_token', options.refreshToken);
    if (options.clientSecret) form.set('client_secret', options.clientSecret);
    const scopes = normalizeScopes(options.scopes);
    if (scopes !== undefined) form.set('scope', scopes);

    return requestForm<OAuth2TokenResponse>(DISCORD_TOKEN_URL, form, options.fetch ?? fetch);
}

/** Revokes a token via `POST https://discord.com/api/oauth2/token/revoke`. */
export async function revokeToken(options: RevokeTokenOptions): Promise<void> {
    assertNonEmpty(options.token, 'token');

    const form = new URLSearchParams();
    form.set('client_id', String(options.clientId));
    form.set('token', options.token);
    if (options.clientSecret) form.set('client_secret', options.clientSecret);
    if (options.tokenTypeHint) form.set('token_type_hint', options.tokenTypeHint);

    await requestForm<void>(DISCORD_TOKEN_REVOKE_URL, form, options.fetch ?? fetch);
}

/** Fetches the user associated with a bearer access token (`GET /users/@me`). */
export async function fetchCurrentUser(accessToken: string, fetchImpl: FetchLike = fetch, signal?: AbortSignal): Promise<DiscordOAuth2User> {
    assertNonEmpty(accessToken, 'accessToken');

    const init: RequestInit = {
        method: 'GET',
        headers: {
            Authorization: `Bearer ${accessToken}`,
            Accept: 'application/json',
        },
    };
    if (signal) init.signal = signal;
    const response = await fetchImpl(DISCORD_ME_URL, init);
    return parseResponse<DiscordOAuth2User>(response);
}
