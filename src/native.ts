import { existsSync } from 'node:fs';
import { createRequire } from 'node:module';
import { delimiter, dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

import type * as Types from './types.js';

// #region Native callback results

export interface NativeAuthorizeResult extends Types.AuthorizeResult, Types.ClientResult {}
export interface NativeFetchCurrentUserResult extends Types.FetchCurrentUserResult, Types.ClientResult {}
export interface NativeJoinSecretResult extends Types.JoinSecretEvent, Types.ClientResult {}
export interface NativeInviteUrlResult extends Types.ClientResult {
    inviteUrl: string;
}
export interface NativeGuildChannelsResult extends Types.ClientResult {
    channels: Types.GuildChannel[];
}
export interface NativeGuildsResult extends Types.ClientResult {
    guilds: Types.GuildMinimal[];
}
export interface NativeMessageIdResult extends Types.ClientResult {
    messageId: Types.Id;
}
export interface NativeMessagesResult extends Types.ClientResult {
    messages: Types.Message[];
}
export interface NativeMessageSummariesResult extends Types.ClientResult {
    summaries: Types.UserMessageSummary[];
}

// #endregion

/**
 * Low-level callback-style API exposed by the native addon.
 * The public `Client` (see `client.ts`) wraps these in Promises and events.
 */
export interface NativeClient {
    // #region Lifecycle / status / logging

    setApplicationId(applicationId: Types.IdInput): void;
    connect(): void;
    disconnect(): void;
    destroy(): void;
    getStatus(): Types.ClientStatus;
    isAuthenticated(): boolean;
    setStatusChangedCallback(callback: (event: Types.StatusChangedEvent) => void): void;
    setHttpRequestTimeout(timeoutInMilliseconds: number): void;
    setGameWindowPid(pid: number): void;
    setLogDir(path: string, minSeverity?: Types.LoggingSeverity): boolean;
    addLogCallback(callback: (event: Types.LogEvent) => void, minSeverity?: Types.LoggingSeverity): void;
    isDiscordAppInstalled(callback: (installed: boolean) => void): void;
    openConnectedGamesSettingsInDiscord(callback: (result: Types.ClientResult) => void): void;

    // #endregion
    // #region Auth / OAuth2

    createAuthorizationCodeVerifier(): Types.AuthorizationCodeVerifier;
    authorize(args: Types.AuthorizeArgs, callback: (result: NativeAuthorizeResult) => void): void;
    abortAuthorize(): void;
    getToken(applicationId: Types.IdInput, code: string, codeVerifier: string, redirectUri: string, callback: (result: Types.TokenResult) => void): void;
    getTokenFromDevice(args: Types.DeviceAuthorizationArgs, callback: (result: Types.TokenResult) => void): void;
    abortGetTokenFromDevice(): void;
    openAuthorizeDeviceScreen(clientId: Types.IdInput, userCode: string): void;
    closeAuthorizeDeviceScreen(): void;
    updateToken(tokenType: Types.TokenType, token: string, callback: (result: Types.ClientResult) => void): void;
    refreshToken(applicationId: Types.IdInput, refreshToken: string, callback: (result: Types.TokenResult) => void): void;
    revokeToken(applicationId: Types.IdInput, token: string, callback: (result: Types.ClientResult) => void): void;
    exchangeChildToken(parentApplicationToken: string, childApplicationId: Types.IdInput, callback: (result: Types.TokenResult) => void): void;
    fetchCurrentUser(tokenType: Types.TokenType, token: string, callback: (result: NativeFetchCurrentUserResult) => void): void;
    registerAuthorizeRequestCallback(callback: () => void): void;
    removeAuthorizeRequestCallback(): void;
    setAuthorizeDeviceScreenClosedCallback(callback: () => void): void;
    setTokenExpirationCallback(callback: () => void): void;

    // #endregion
    // #region Presence

    updateRichPresence(activity: Types.Activity, callback: (result: Types.ClientResult) => void): void;
    clearRichPresence(): void;
    updateStatus(status: Types.StatusType, callback: (result: Types.ClientResult) => void): void;

    // #endregion
    // #region Invites / Game SDK

    sendActivityInvite(userId: Types.IdInput, content: string, callback: (result: Types.ClientResult) => void): void;
    sendActivityJoinRequest(userId: Types.IdInput, callback: (result: Types.ClientResult) => void): void;
    sendActivityJoinRequestReply(invite: Types.ActivityInviteInput, callback: (result: Types.ClientResult) => void): void;
    acceptActivityInvite(invite: Types.ActivityInviteInput, callback: (result: NativeJoinSecretResult) => void): void;
    registerLaunchCommand(applicationId: Types.IdInput, command: string): boolean;
    registerLaunchSteamApplication(applicationId: Types.IdInput, steamAppId: number): boolean;
    setActivityInviteCreatedCallback(callback: (invite: Types.ActivityInvite) => void): void;
    setActivityInviteUpdatedCallback(callback: (invite: Types.ActivityInvite) => void): void;
    setActivityJoinCallback(callback: (event: Types.JoinSecretEvent) => void): void;
    setActivityJoinWithApplicationCallback(callback: (event: { applicationId: Types.Id; joinSecret: string }) => void): void;

    // #endregion
    // #region Lobbies / guild channels

    createOrJoinLobby(secret: string, callback: (result: Types.LobbyIdEvent & Types.ClientResult) => void): void;
    createOrJoinLobbyWithMetadata(secret: string, lobbyMetadata: Types.Metadata, memberMetadata: Types.Metadata, callback: (result: Types.LobbyIdEvent & Types.ClientResult) => void): void;
    leaveLobby(lobbyId: Types.IdInput, callback: (result: Types.ClientResult) => void): void;
    getLobbyHandle(lobbyId: Types.IdInput): Types.Lobby | null;
    getLobbyIds(): Types.Id[];
    linkChannelToLobby(lobbyId: Types.IdInput, channelId: Types.IdInput, callback: (result: Types.ClientResult) => void): void;
    unlinkChannelFromLobby(lobbyId: Types.IdInput, callback: (result: Types.ClientResult) => void): void;
    getGuildChannels(guildId: Types.IdInput, callback: (result: NativeGuildChannelsResult) => void): void;
    getUserGuilds(callback: (result: NativeGuildsResult) => void): void;
    joinLinkedLobbyGuild(lobbyId: Types.IdInput, callback: (result: NativeInviteUrlResult) => void): void;
    setLobbyCreatedCallback(callback: (event: Types.LobbyIdEvent) => void): void;
    setLobbyDeletedCallback(callback: (event: Types.LobbyIdEvent) => void): void;
    setLobbyUpdatedCallback(callback: (event: Types.LobbyIdEvent) => void): void;
    setLobbyMemberAddedCallback(callback: (event: Types.LobbyMemberEvent) => void): void;
    setLobbyMemberRemovedCallback(callback: (event: Types.LobbyMemberEvent) => void): void;
    setLobbyMemberUpdatedCallback(callback: (event: Types.LobbyMemberEvent) => void): void;

    // #endregion
    // #region Relationships / friends

    getCurrentUser(): Types.User | null;
    getUser(userId: Types.IdInput): Types.User | null;
    getRelationships(): Types.Relationship[];
    getRelationshipsByGroup(group?: Types.RelationshipGroup): Types.Relationship[];
    getRelationshipHandle(userId: Types.IdInput): Types.Relationship | null;
    searchFriendsByUsername(query: string): Types.User[];
    sendDiscordFriendRequest(username: string, callback: (result: Types.ClientResult) => void): void;
    sendDiscordFriendRequestById(userId: Types.IdInput, callback: (result: Types.ClientResult) => void): void;
    sendGameFriendRequest(username: string, callback: (result: Types.ClientResult) => void): void;
    sendGameFriendRequestById(userId: Types.IdInput, callback: (result: Types.ClientResult) => void): void;
    acceptDiscordFriendRequest(userId: Types.IdInput, callback: (result: Types.ClientResult) => void): void;
    acceptGameFriendRequest(userId: Types.IdInput, callback: (result: Types.ClientResult) => void): void;
    rejectDiscordFriendRequest(userId: Types.IdInput, callback: (result: Types.ClientResult) => void): void;
    rejectGameFriendRequest(userId: Types.IdInput, callback: (result: Types.ClientResult) => void): void;
    cancelDiscordFriendRequest(userId: Types.IdInput, callback: (result: Types.ClientResult) => void): void;
    cancelGameFriendRequest(userId: Types.IdInput, callback: (result: Types.ClientResult) => void): void;
    removeDiscordAndGameFriend(userId: Types.IdInput, callback: (result: Types.ClientResult) => void): void;
    removeGameFriend(userId: Types.IdInput, callback: (result: Types.ClientResult) => void): void;
    blockUser(userId: Types.IdInput, callback: (result: Types.ClientResult) => void): void;
    unblockUser(userId: Types.IdInput, callback: (result: Types.ClientResult) => void): void;
    setRelationshipCreatedCallback(callback: (event: Types.RelationshipUpdateEvent) => void): void;
    setRelationshipDeletedCallback(callback: (event: Types.RelationshipUpdateEvent) => void): void;
    setRelationshipGroupsUpdatedCallback(callback: (event: Types.UserEvent) => void): void;
    setUserUpdatedCallback(callback: (event: Types.UserEvent) => void): void;

    // #endregion
    // #region Messaging

    getChannelHandle(channelId: Types.IdInput): Types.ChannelHandle | null;
    getMessageHandle(messageId: Types.IdInput): Types.Message | null;
    sendUserMessage(recipientId: Types.IdInput, content: string, callback: (result: NativeMessageIdResult) => void): void;
    sendUserMessageWithMetadata(recipientId: Types.IdInput, content: string, metadata: Types.Metadata, callback: (result: NativeMessageIdResult) => void): void;
    sendLobbyMessage(lobbyId: Types.IdInput, content: string, callback: (result: NativeMessageIdResult) => void): void;
    sendLobbyMessageWithMetadata(lobbyId: Types.IdInput, content: string, metadata: Types.Metadata, callback: (result: NativeMessageIdResult) => void): void;
    getUserMessagesWithLimit(recipientId: Types.IdInput, limit: number, callback: (result: NativeMessagesResult) => void): void;
    getLobbyMessagesWithLimit(lobbyId: Types.IdInput, limit: number, callback: (result: NativeMessagesResult) => void): void;
    getUserMessageSummaries(callback: (result: NativeMessageSummariesResult) => void): void;
    editUserMessage(recipientId: Types.IdInput, messageId: Types.IdInput, content: string, callback: (result: Types.ClientResult) => void): void;
    deleteUserMessage(recipientId: Types.IdInput, messageId: Types.IdInput, callback: (result: Types.ClientResult) => void): void;
    canOpenMessageInDiscord(messageId: Types.IdInput): boolean;
    openMessageInDiscord(messageId: Types.IdInput, callback: (result: Types.ClientResult) => void): void;
    setShowingChat(showingChat: boolean): void;
    setMessageCreatedCallback(callback: (event: Types.MessageEvent) => void): void;
    setMessageDeletedCallback(callback: (event: Types.MessageDeletedEvent) => void): void;
    setMessageUpdatedCallback(callback: (event: Types.MessageEvent) => void): void;

    // #endregion
}

export interface NativeClientConstructor {
    new (): NativeClient;
    getVersionHash(): string;
    getVersionMajor(): number;
    getVersionMinor(): number;
    getVersionPatch(): number;
    getDefaultPresenceScopes(): string;
    getDefaultCommunicationScopes(): string;
    getDefaultAudioDeviceId(): string;
}

export interface NativeModule {
    Client: NativeClientConstructor;
    runCallbacks(): void;
}

const require = createRequire(import.meta.url);
const addonFileName = 'discord-social-sdk.node';
const platformDir = `${process.platform}-${process.arch}`;
const moduleDir = dirname(fileURLToPath(import.meta.url));
const packageRoot = resolve(moduleDir, '..');
const searchDirs = [resolve(packageRoot, 'prebuilds', platformDir), resolve(packageRoot, 'build', 'Release'), resolve(moduleDir, 'prebuilds', platformDir), resolve(moduleDir, 'build', 'Release')];

let nativeModule: NativeModule | null = null;

/**
 * Loads the native addon on first use. Keeping this lazy lets pure TypeScript
 * modules (for example the standalone `oauth2` helpers) be imported on
 * platforms where no prebuilt binary is available yet.
 */
export function loadNative(): NativeModule {
    if (nativeModule) return nativeModule;

    let loadError: unknown = null;
    for (const dir of searchDirs) {
        const addonPath = resolve(dir, addonFileName);
        if (!existsSync(addonPath)) continue;

        try {
            const currentPath = process.env.PATH ?? '';
            if (!currentPath.split(delimiter).includes(dir)) process.env.PATH = `${dir}${delimiter}${currentPath}`;
            nativeModule = require(addonPath) as NativeModule;
            return nativeModule;
        } catch (error) {
            loadError = error;
        }
    }

    const reason = loadError instanceof Error ? loadError.message : 'no prebuilt binary found';
    throw new Error(`Failed to load the native addon for ${platformDir}. ` + 'Run "npm run rebuild" with the Discord Social SDK available to build it from source. ' + `Original error: ${reason}`);
}

let callbackPumpTimer: NodeJS.Timeout | null = null;
let activeClients = 0;

function startCallbackPump(): void {
    if (callbackPumpTimer) return;
    callbackPumpTimer = setInterval(() => loadNative().runCallbacks(), 10);
    callbackPumpTimer.unref();
}

/** Starts/refs the SDK callback pump for a new native client instance. */
export function acquireCallbackPump(): void {
    startCallbackPump();
    activeClients += 1;
    callbackPumpTimer?.ref();
}

/** Releases the callback pump; once no clients remain it stops polling. */
export function releaseCallbackPump(): void {
    activeClients = Math.max(0, activeClients - 1);
    if (activeClients === 0 && callbackPumpTimer) {
        clearInterval(callbackPumpTimer);
        callbackPumpTimer = null;
    }
}
