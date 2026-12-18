# discordpp-js

A Discord Social SDK client for Node.js built on the official **Discord Social SDK** (C++) via N-API.

Requires **Node.js 18+**

## Install

```bash
npm install discordpp-js
```

## Legacy rich-presence usage (`discord-rpc` style)

It exposes the core social surface used by games behind a typed TypeScript `Client`. A small legacy `discord-rpc` compatibility layer (`login`, `setActivity`, `clearActivity`, `isConnected`, `ready`) is available as `LegacyClient`, which is also exported as the default `RPC.Client`.

> [!NOTE]
> Although designed to be backward compatible with 'discord-rpc', social SDKs behave slightly differently if you intend to change the activity type. For example, by sett the activity something else other than 'playing', the image tooltip now will show as description of the card. So, double-check if you want to do so.
>

```js
import RPC from 'discordpp-js';

const client = new RPC.Client();

client.on('ready', () => console.log('connected'));

await client.login({ clientId: '123456789012345678' });

await client.setActivity({
    type: 'watching', // 'playing' | 'streaming' | 'listening' | 'watching' | 'competing' | 'custom'
    details: 'Watching a video',
    state: 'Some state',
    startTimestamp: Date.now(),
    largeImageKey: 'my-asset',
    largeImageText: 'tooltip',
    smallImageKey: 'small-asset',
    smallImageText: 'small tooltip',
    buttons: [{ label: 'Open', url: 'https://example.com' }],
});

client.clearActivity();
await client.destroy();
```

## Full Social SDK usage

```ts
import { Client, DiscordSDKError } from 'discordpp-js';

const client = new Client({
    applicationId: '123456789012345678',
    logSeverity: 'info',
});

client.on('statusChanged', event => console.log('status', event.status, event.error));
client.on('log', event => console.log(`[${event.severity}] ${event.message}`));
client.on('ready', () => console.log('SDK ready'));

client.connect();

await client.updateStatus('online');
await client.updateRichPresence({
    type: 'playing',
    details: 'In a match',
    state: 'Ranked',
    timestamps: { start: Date.now() },
    assets: { largeImage: 'game-logo', largeText: 'My Game' },
});

// Always release the native client when you are done.
await client.destroy();
```

Callback-style native SDK calls are wrapped in Promises that resolve with typed data, or reject with `DiscordSDKError` carrying the raw SDK `ClientResult` fields (`successful`, `errorType`, `errorCode`, `error`, `status`, `responseBody`, `retryable`, `retryAfter`).

### Presence and status

```ts
await client.updateStatus('dnd'); // 'online' | 'idle' | 'dnd' | 'invisible' | ...
await client.updateRichPresence({
    type: 'playing',
    name: 'My Game',
    details: 'Exploring',
    state: 'The starting area',
    party: { id: 'party-1', currentSize: 2, maxSize: 4 },
    secrets: { join: 'join-secret' },
    buttons: [{ label: 'Website', url: 'https://example.com' }],
});

client.clearRichPresence();
```

### OAuth2 and authentication (SDK flows)

```ts
const verifier = client.createAuthorizationCodeVerifier();

const auth = await client.authorize({
    clientId: '123456789012345678', // optional if set with setApplicationId()/login()
    scopes: ['identify', ...Client.getDefaultCommunicationScopes().split(' ')],
    codeChallenge: verifier.challenge,
    state: 'random-state',
});

const token = await client.getToken({
    applicationId: '123456789012345678',
    code: auth.code,
    codeVerifier: verifier.verifier,
    redirectUri: auth.redirectUri,
});

await client.updateToken(token.tokenType, token.accessToken);

// Device flow
const deviceToken = await client.getTokenFromDevice({
    clientId: '123456789012345678',
    scopes: Client.getDefaultPresenceScopes(),
});

// Refresh, revoke, and inspect
const refreshed = await client.refreshToken('123456789012345678', token.refreshToken);
await client.revokeToken('123456789012345678', refreshed.accessToken);
const me = await client.fetchCurrentUser(refreshed.tokenType, refreshed.accessToken);
console.log(me.id, me.name);
```

Auth-related events are also emitted:

```ts
client.on('authorizeRequest', () => console.log('authorize requested'));
client.on('authorizeDeviceScreenClosed', () => console.log('device screen closed'));
client.on('tokenExpiration', () => console.log('token expired'));
```

### Lobbies and guild channels

```ts
const { lobbyId } = await client.createOrJoinLobbyWithMetadata(
    'lobby-secret',
    { mode: 'co-op' },       // lobby metadata
    { ready: 'true' },       // local member metadata
);

const lobby = client.getLobbyHandle(lobbyId);
console.log(lobby?.memberIds, lobby?.metadata);

await client.sendLobbyMessage(lobbyId, 'Hello from the game!');
const messages = await client.getLobbyMessagesWithLimit(lobbyId, 50);
console.log(messages);

// Link a guild channel to the lobby and create an invite.
const guilds = await client.getUserGuilds();
const channels = await client.getGuildChannels(guilds[0].id);
const channel = channels.find(entry => entry.isLinkable);

if (channel) await client.linkChannelToLobby(lobbyId, channel.id);
const { inviteUrl } = await client.joinLinkedLobbyGuild(lobbyId);
console.log(inviteUrl);

await client.unlinkChannelFromLobby(lobbyId);
await client.leaveLobby(lobbyId);
```

### Direct messages

```ts
const { messageId } = await client.sendUserMessage('234567890123456789', 'gg');

const history = await client.getUserMessagesWithLimit('234567890123456789', 25);
const summaries = await client.getUserMessageSummaries();

await client.editUserMessage('234567890123456789', messageId, 'gg wp');
await client.deleteUserMessage('234567890123456789', messageId);
```

Message events expose the message ID; use `getMessageHandle()` to read the full message:

```ts
client.on('messageCreated', ({ messageId }) => {
    const message = client.getMessageHandle(messageId);
    console.log(message?.authorId, message?.content);
});
```

### Friends and relationships

```ts
const currentUser = client.getCurrentUser();
const friends = client.getRelationshipsByGroup('onlinePlayingGame');
const matches = client.searchFriendsByUsername('alice');

await client.sendGameFriendRequestById('234567890123456789');
await client.acceptGameFriendRequest('234567890123456789');
await client.blockUser('345678901234567890');
await client.unblockUser('345678901234567890');
```

Available relationship groups are `onlinePlayingGame`, `onlineElsewhere`, and `offline`.

### Activity invites

```ts
client.on('activityInviteCreated', invite => {
    console.log('invite from', invite.senderId, invite.type);
});

await client.sendActivityInvite('234567890123456789', 'Join my game!');

const invite = /* ActivityInvite received from an event or the SDK */;
const { joinSecret } = await client.acceptActivityInvite(invite);
console.log('join with', joinSecret);

await client.sendActivityJoinRequestReply(invite);
```

### Error handling

```ts
try {
    await client.updateRichPresence({ type: 'playing', details: 'In a match' });
} catch (error) {
    if (error instanceof DiscordSDKError) {
        console.error({
            type: error.errorType,
            code: error.errorCode,
            status: error.status,
            retryable: error.retryable,
            retryAfter: error.retryAfter,
            body: error.responseBody,
        });
    } else {
        throw error;
    }
}
```

## Standalone OAuth2 helpers (`discordpp-js/oauth2`)

Dependency-free PKCE and Discord OAuth2 REST helpers that do not require the native addon:

```ts
import {
    generatePkce,
    createAuthorizationUrl,
    exchangeCode,
    refreshToken,
    revokeToken,
    fetchCurrentUser,
} from 'discordpp-js/oauth2';

const pkce = generatePkce();
const url = createAuthorizationUrl({
    clientId: '123456789012345678',
    redirectUri: 'http://127.0.0.1/callback',
    scopes: ['identify', 'openid', 'sdk.social_layer_presence'],
    state: 'random-state',
    codeChallenge: pkce.challenge,
});

// After the user is redirected back with ?code=...
const token = await exchangeCode({
    clientId: '123456789012345678',
    code: 'authorization-code',
    codeVerifier: pkce.verifier,
    redirectUri: 'http://127.0.0.1/callback',
});

const refreshed = await refreshToken({
    clientId: '123456789012345678',
    refreshToken: token.refresh_token!,
});

await revokeToken({
    clientId: '123456789012345678',
    token: refreshed.access_token,
});

const user = await fetchCurrentUser(refreshed.access_token);
```

The helpers also accept an injectable `fetch` implementation for testing or custom HTTP clients. Failed REST responses throw `OAuth2Error` with `status`, `code`, `error`, `errorDescription`, and the parsed `body`.

## Building from source

This repository ships a **win32-x64** prebuild under `prebuilds/win32-x64` (addon and `discord_partner_sdk.dll`).

If your platform has no prebuild, or you want to compile it yourself:

1. Download the **Discord Social SDK (C++)** from the Discord Developer Portal and extract it somewhere.
2. Point the native build at it and compile:

```powershell
$env:DISCORD_SOCIAL_SDK_PATH = "C:\libs\discord_social_sdk"
npm run rebuild
```

Set `DISCORD_SOCIAL_SDK_CL` to override the detected compiler, or `DISCORD_SOCIAL_SDK_PATH` / `DISCORD_SOCIAL_SDK_INCLUDE` so the database points at your SDK headers.
