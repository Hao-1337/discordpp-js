import { EventEmitter } from 'node:events';

import { DiscordSDKError } from './errors.js';
import { acquireCallbackPump, loadNative, releaseCallbackPump } from './native.js';
import type * as Native from './native.js';
import type * as Types from './types.js';

const DEFAULT_LOG_SEVERITY: Types.LoggingSeverity = 'info';

// #region Helpers

function normalizeScopes(scopes: string | readonly string[] | undefined, fallback: () => string): string {
    if (typeof scopes === 'string') return scopes;
    if (scopes) return scopes.join(' ');
    return fallback();
}

function invokeResult<TResult extends Types.ClientResult, TOutput>(
    native: Native.NativeClient | null,
    invoke: (native: Native.NativeClient, callback: (result: TResult) => void) => void,
    select: (result: TResult) => TOutput,
): Promise<TOutput> {
    return new Promise<TOutput>((resolve, reject) => {
        if (!native) return reject(new Error('Client has been destroyed'));
        try {
            invoke(native, result => {
                if (!result.successful) return reject(new DiscordSDKError(result));
                try {
                    resolve(select(result));
                } catch (error) {
                    reject(error);
                }
            });
        } catch (error) {
            reject(error);
        }
    });
}

function invokeVoid<TResult extends Types.ClientResult>(native: Native.NativeClient | null, invoke: (native: Native.NativeClient, callback: (result: TResult) => void) => void): Promise<void> {
    return invokeResult<TResult, void>(native, invoke, () => undefined);
}

// #endregion

/**
 * Discord Social SDK client. Camel-case methods mirror `src/discord-social-sdk.cc`;
 * callback setters are emitted as typed `EventEmitter` events.
 */
export class Client extends EventEmitter<Types.ClientEvents> {
    readonly #nativeClass: Native.NativeClientConstructor;
    #applicationId: Types.IdInput | undefined;
    protected nativeClient: Native.NativeClient | null;
    protected destroyed = false;
    protected loggedIn = false;

    constructor(options: Types.ClientOptions = {}) {
        super();
        const nativeModule = loadNative();
        this.#nativeClass = nativeModule.Client;
        this.nativeClient = new nativeModule.Client();
        this.#registerNativeEvents(this.nativeClient, options.logSeverity ?? DEFAULT_LOG_SEVERITY);
        acquireCallbackPump();
        if (options.applicationId !== undefined) this.setApplicationId(options.applicationId);
        if (options.httpRequestTimeout !== undefined) this.setHttpRequestTimeout(options.httpRequestTimeout);
        if (options.gameWindowPid !== undefined) this.setGameWindowPid(options.gameWindowPid);
    }

    // #region Static helpers

    static getVersionHash(): string {
        return loadNative().Client.getVersionHash();
    }

    static getVersionMajor(): number {
        return loadNative().Client.getVersionMajor();
    }

    static getVersionMinor(): number {
        return loadNative().Client.getVersionMinor();
    }

    static getVersionPatch(): number {
        return loadNative().Client.getVersionPatch();
    }

    static getDefaultPresenceScopes(): string {
        return loadNative().Client.getDefaultPresenceScopes();
    }

    static getDefaultCommunicationScopes(): string {
        return loadNative().Client.getDefaultCommunicationScopes();
    }

    static getDefaultAudioDeviceId(): string {
        return loadNative().Client.getDefaultAudioDeviceId();
    }

    // #endregion
    // #region Internals

    #requireNative(): Native.NativeClient {
        if (!this.nativeClient) throw new Error('Client has been destroyed');
        return this.nativeClient;
    }

    #registerNativeEvents(native: Native.NativeClient, logSeverity: Types.LoggingSeverity): void {
        native.setStatusChangedCallback(event => {
            this.emit('statusChanged', event);
            if (event.status === 'ready') this.emit('ready');
        });
        native.addLogCallback(event => this.emit('log', event), logSeverity);

        native.setActivityInviteCreatedCallback(invite => this.emit('activityInviteCreated', invite));
        native.setActivityInviteUpdatedCallback(invite => this.emit('activityInviteUpdated', invite));
        native.setActivityJoinCallback(event => this.emit('activityJoin', event));
        native.setActivityJoinWithApplicationCallback(event => this.emit('activityJoinWithApplication', event));

        native.setLobbyCreatedCallback(event => this.emit('lobbyCreated', event));
        native.setLobbyDeletedCallback(event => this.emit('lobbyDeleted', event));
        native.setLobbyUpdatedCallback(event => this.emit('lobbyUpdated', event));
        native.setLobbyMemberAddedCallback(event => this.emit('lobbyMemberAdded', event));
        native.setLobbyMemberRemovedCallback(event => this.emit('lobbyMemberRemoved', event));
        native.setLobbyMemberUpdatedCallback(event => this.emit('lobbyMemberUpdated', event));

        native.setRelationshipCreatedCallback(event => this.emit('relationshipCreated', event));
        native.setRelationshipDeletedCallback(event => this.emit('relationshipDeleted', event));
        native.setRelationshipGroupsUpdatedCallback(event => this.emit('relationshipGroupsUpdated', event));
        native.setUserUpdatedCallback(event => this.emit('userUpdated', event));

        native.setMessageCreatedCallback(event => this.emit('messageCreated', event));
        native.setMessageDeletedCallback(event => this.emit('messageDeleted', event));
        native.setMessageUpdatedCallback(event => this.emit('messageUpdated', event));

        native.registerAuthorizeRequestCallback(() => this.emit('authorizeRequest'));
        native.setAuthorizeDeviceScreenClosedCallback(() => this.emit('authorizeDeviceScreenClosed'));
        native.setTokenExpirationCallback(() => this.emit('tokenExpiration'));
    }

    // #endregion
    // #region Lifecycle / status / logging

    setApplicationId(applicationId: Types.IdInput): void {
        const native = this.#requireNative();
        this.#applicationId = applicationId;
        native.setApplicationId(applicationId);
    }

    connect(): void {
        this.#requireNative().connect();
    }

    disconnect(): void {
        this.loggedIn = false;
        this.#requireNative().disconnect();
    }

    /**
     * Releases the native client and stops this instance from keeping the
     * callback pump referenced. Idempotent.
     */
    async destroy(): Promise<void> {
        if (this.destroyed) return;
        this.destroyed = true;
        this.loggedIn = false;
        const native = this.nativeClient;
        this.nativeClient = null;
        if (native) {
            try {
                native.destroy();
            } catch {
                // Ignore cleanup errors during teardown.
            }
        }
        releaseCallbackPump();
        this.removeAllListeners();
    }

    getStatus(): Types.ClientStatus {
        return this.#requireNative().getStatus();
    }

    isAuthenticated(): boolean {
        return this.#requireNative().isAuthenticated();
    }

    setHttpRequestTimeout(timeoutInMilliseconds: number): void {
        this.#requireNative().setHttpRequestTimeout(timeoutInMilliseconds);
    }

    setGameWindowPid(pid: number): void {
        this.#requireNative().setGameWindowPid(pid);
    }

    setLogDir(path: string, minSeverity?: Types.LoggingSeverity): boolean {
        return this.#requireNative().setLogDir(path, minSeverity);
    }

    isDiscordAppInstalled(): Promise<boolean> {
        return new Promise<boolean>((resolve, reject) => {
            const native = this.nativeClient;
            if (!native) return reject(new Error('Client has been destroyed'));
            try {
                native.isDiscordAppInstalled(resolve);
            } catch (error) {
                reject(error);
            }
        });
    }

    openConnectedGamesSettingsInDiscord(): Promise<void> {
        return invokeVoid(this.nativeClient, (native, callback) => native.openConnectedGamesSettingsInDiscord(callback));
    }

    // #endregion
    // #region OAuth2 / auth (SDK flows)

    createAuthorizationCodeVerifier(): Types.AuthorizationCodeVerifier {
        return this.#requireNative().createAuthorizationCodeVerifier();
    }

    authorize(args: Types.AuthorizeArgs = {}): Promise<Types.AuthorizeResult> {
        return invokeResult<Native.NativeAuthorizeResult, Types.AuthorizeResult>(
            this.nativeClient,
            (native, callback) => {
                const clientId = args.clientId ?? this.#applicationId;
                if (clientId === undefined) throw new TypeError("authorize() requires 'clientId' (pass it in args or call setApplicationId()/login() first)");
                const scopes = normalizeScopes(args.scopes, () => this.#nativeClass.getDefaultPresenceScopes());
                native.authorize({ ...args, clientId, scopes }, callback);
            },
            result => ({ code: result.code, redirectUri: result.redirectUri }),
        );
    }

    abortAuthorize(): void {
        this.#requireNative().abortAuthorize();
    }

    getToken(params: Types.GetTokenParams): Promise<Types.TokenResult>;
    getToken(applicationId: Types.IdInput, code: string, codeVerifier: string, redirectUri: string): Promise<Types.TokenResult>;
    getToken(paramsOrApplicationId: Types.GetTokenParams | Types.IdInput, code?: string, codeVerifier?: string, redirectUri?: string): Promise<Types.TokenResult> {
        const params: Types.GetTokenParams =
            typeof paramsOrApplicationId === 'object' && paramsOrApplicationId !== null
                ? paramsOrApplicationId
                : { applicationId: paramsOrApplicationId, code: code ?? '', codeVerifier: codeVerifier ?? '', redirectUri: redirectUri ?? '' };

        return invokeResult<Types.TokenResult, Types.TokenResult>(
            this.nativeClient,
            (native, callback) => {
                const applicationId = params.applicationId ?? this.#applicationId;
                if (applicationId === undefined) throw new TypeError("getToken() requires 'applicationId' (pass it or call setApplicationId()/login() first)");
                native.getToken(applicationId, params.code, params.codeVerifier, params.redirectUri, callback);
            },
            result => result,
        );
    }

    getTokenFromDevice(args: Types.DeviceAuthorizationArgs = {}): Promise<Types.TokenResult> {
        return invokeResult<Types.TokenResult, Types.TokenResult>(
            this.nativeClient,
            (native, callback) => {
                const clientId = args.clientId ?? this.#applicationId;
                if (clientId === undefined) throw new TypeError("getTokenFromDevice() requires 'clientId' (pass it in args or call setApplicationId()/login() first)");
                const scopes = normalizeScopes(args.scopes, () => this.#nativeClass.getDefaultPresenceScopes());
                native.getTokenFromDevice({ ...args, clientId, scopes }, callback);
            },
            result => result,
        );
    }

    abortGetTokenFromDevice(): void {
        this.#requireNative().abortGetTokenFromDevice();
    }

    openAuthorizeDeviceScreen(clientId: Types.IdInput, userCode: string): void {
        this.#requireNative().openAuthorizeDeviceScreen(clientId, userCode);
    }

    closeAuthorizeDeviceScreen(): void {
        this.#requireNative().closeAuthorizeDeviceScreen();
    }

    updateToken(tokenType: Types.TokenType, token: string): Promise<void> {
        return invokeVoid(this.nativeClient, (native, callback) => native.updateToken(tokenType, token, callback));
    }

    refreshToken(applicationId: Types.IdInput, refreshToken: string): Promise<Types.TokenResult> {
        return invokeResult<Types.TokenResult, Types.TokenResult>(
            this.nativeClient,
            (native, callback) => native.refreshToken(applicationId, refreshToken, callback),
            result => result,
        );
    }

    revokeToken(applicationId: Types.IdInput, token: string): Promise<void> {
        return invokeVoid(this.nativeClient, (native, callback) => native.revokeToken(applicationId, token, callback));
    }

    exchangeChildToken(parentApplicationToken: string, childApplicationId: Types.IdInput): Promise<Types.TokenResult> {
        return invokeResult<Types.TokenResult, Types.TokenResult>(
            this.nativeClient,
            (native, callback) => native.exchangeChildToken(parentApplicationToken, childApplicationId, callback),
            result => result,
        );
    }

    fetchCurrentUser(tokenType: Types.TokenType, token: string): Promise<Types.FetchCurrentUserResult> {
        return invokeResult<Native.NativeFetchCurrentUserResult, Types.FetchCurrentUserResult>(
            this.nativeClient,
            (native, callback) => native.fetchCurrentUser(tokenType, token, callback),
            result => ({ id: result.id, name: result.name }),
        );
    }

    /** Re-registers the native authorize-request callback (forwarded as the `authorizeRequest` event). */
    registerAuthorizeRequestCallback(): void {
        this.#requireNative().registerAuthorizeRequestCallback(() => this.emit('authorizeRequest'));
    }

    removeAuthorizeRequestCallback(): void {
        this.#requireNative().removeAuthorizeRequestCallback();
    }

    // #endregion
    // #region Presence

    updateRichPresence(activity: Types.Activity): Promise<void> {
        return invokeVoid(this.nativeClient, (native, callback) => native.updateRichPresence(activity, callback));
    }

    clearRichPresence(): void {
        this.#requireNative().clearRichPresence();
    }

    updateStatus(status: Types.StatusType = 'online'): Promise<void> {
        return invokeVoid(this.nativeClient, (native, callback) => native.updateStatus(status, callback));
    }

    // #endregion
    // #region Invites / Game SDK

    sendActivityInvite(userId: Types.IdInput, content = ''): Promise<void> {
        return invokeVoid(this.nativeClient, (native, callback) => native.sendActivityInvite(userId, content, callback));
    }

    sendActivityJoinRequest(userId: Types.IdInput): Promise<void> {
        return invokeVoid(this.nativeClient, (native, callback) => native.sendActivityJoinRequest(userId, callback));
    }

    sendActivityJoinRequestReply(invite: Types.ActivityInvite | Types.ActivityInviteInput): Promise<void> {
        return invokeVoid(this.nativeClient, (native, callback) => native.sendActivityJoinRequestReply(invite, callback));
    }

    acceptActivityInvite(invite: Types.ActivityInvite | Types.ActivityInviteInput): Promise<Types.JoinSecretEvent> {
        return invokeResult<Native.NativeJoinSecretResult, Types.JoinSecretEvent>(
            this.nativeClient,
            (native, callback) => native.acceptActivityInvite(invite, callback),
            result => ({ joinSecret: result.joinSecret }),
        );
    }

    registerLaunchCommand(applicationId: Types.IdInput, command: string): boolean {
        return this.#requireNative().registerLaunchCommand(applicationId, command);
    }

    registerLaunchSteamApplication(applicationId: Types.IdInput, steamAppId: number): boolean {
        return this.#requireNative().registerLaunchSteamApplication(applicationId, steamAppId);
    }

    // #endregion
    // #region Lobbies / guild channels

    createOrJoinLobby(secret: string): Promise<Types.LobbyIdEvent> {
        return invokeResult<Types.LobbyIdEvent & Types.ClientResult, Types.LobbyIdEvent>(
            this.nativeClient,
            (native, callback) => native.createOrJoinLobby(secret, callback),
            result => ({ lobbyId: result.lobbyId }),
        );
    }

    createOrJoinLobbyWithMetadata(secret: string, lobbyMetadata: Types.Metadata = {}, memberMetadata: Types.Metadata = {}): Promise<Types.LobbyIdEvent> {
        return invokeResult<Types.LobbyIdEvent & Types.ClientResult, Types.LobbyIdEvent>(
            this.nativeClient,
            (native, callback) => native.createOrJoinLobbyWithMetadata(secret, lobbyMetadata, memberMetadata, callback),
            result => ({ lobbyId: result.lobbyId }),
        );
    }

    leaveLobby(lobbyId: Types.IdInput): Promise<void> {
        return invokeVoid(this.nativeClient, (native, callback) => native.leaveLobby(lobbyId, callback));
    }

    getLobbyHandle(lobbyId: Types.IdInput): Types.Lobby | null {
        return this.#requireNative().getLobbyHandle(lobbyId);
    }
    getLobbyIds(): Types.Id[] {
        return this.#requireNative().getLobbyIds();
    }

    linkChannelToLobby(lobbyId: Types.IdInput, channelId: Types.IdInput): Promise<void> {
        return invokeVoid(this.nativeClient, (native, callback) => native.linkChannelToLobby(lobbyId, channelId, callback));
    }

    unlinkChannelFromLobby(lobbyId: Types.IdInput): Promise<void> {
        return invokeVoid(this.nativeClient, (native, callback) => native.unlinkChannelFromLobby(lobbyId, callback));
    }

    getGuildChannels(guildId: Types.IdInput): Promise<Types.GuildChannel[]> {
        return invokeResult<Native.NativeGuildChannelsResult, Types.GuildChannel[]>(
            this.nativeClient,
            (native, callback) => native.getGuildChannels(guildId, callback),
            result => result.channels,
        );
    }

    getUserGuilds(): Promise<Types.GuildMinimal[]> {
        return invokeResult<Native.NativeGuildsResult, Types.GuildMinimal[]>(
            this.nativeClient,
            (native, callback) => native.getUserGuilds(callback),
            result => result.guilds,
        );
    }

    joinLinkedLobbyGuild(lobbyId: Types.IdInput): Promise<{ inviteUrl: string }> {
        return invokeResult<Native.NativeInviteUrlResult, { inviteUrl: string }>(
            this.nativeClient,
            (native, callback) => native.joinLinkedLobbyGuild(lobbyId, callback),
            result => ({ inviteUrl: result.inviteUrl }),
        );
    }

    // #endregion
    // #region Relationships / friends

    getCurrentUser(): Types.User | null {
        return this.#requireNative().getCurrentUser();
    }

    getUser(userId: Types.IdInput): Types.User | null {
        return this.#requireNative().getUser(userId);
    }

    getRelationships(): Types.Relationship[] {
        return this.#requireNative().getRelationships();
    }

    getRelationshipsByGroup(group?: Types.RelationshipGroup): Types.Relationship[] {
        return this.#requireNative().getRelationshipsByGroup(group);
    }

    getRelationshipHandle(userId: Types.IdInput): Types.Relationship | null {
        return this.#requireNative().getRelationshipHandle(userId);
    }

    searchFriendsByUsername(query: string): Types.User[] {
        return this.#requireNative().searchFriendsByUsername(query);
    }

    sendDiscordFriendRequest(username: string): Promise<void> {
        return invokeVoid(this.nativeClient, (native, callback) => native.sendDiscordFriendRequest(username, callback));
    }

    sendDiscordFriendRequestById(userId: Types.IdInput): Promise<void> {
        return invokeVoid(this.nativeClient, (native, callback) => native.sendDiscordFriendRequestById(userId, callback));
    }

    sendGameFriendRequest(username: string): Promise<void> {
        return invokeVoid(this.nativeClient, (native, callback) => native.sendGameFriendRequest(username, callback));
    }

    sendGameFriendRequestById(userId: Types.IdInput): Promise<void> {
        return invokeVoid(this.nativeClient, (native, callback) => native.sendGameFriendRequestById(userId, callback));
    }

    acceptDiscordFriendRequest(userId: Types.IdInput): Promise<void> {
        return invokeVoid(this.nativeClient, (native, callback) => native.acceptDiscordFriendRequest(userId, callback));
    }

    acceptGameFriendRequest(userId: Types.IdInput): Promise<void> {
        return invokeVoid(this.nativeClient, (native, callback) => native.acceptGameFriendRequest(userId, callback));
    }

    rejectDiscordFriendRequest(userId: Types.IdInput): Promise<void> {
        return invokeVoid(this.nativeClient, (native, callback) => native.rejectDiscordFriendRequest(userId, callback));
    }

    rejectGameFriendRequest(userId: Types.IdInput): Promise<void> {
        return invokeVoid(this.nativeClient, (native, callback) => native.rejectGameFriendRequest(userId, callback));
    }

    cancelDiscordFriendRequest(userId: Types.IdInput): Promise<void> {
        return invokeVoid(this.nativeClient, (native, callback) => native.cancelDiscordFriendRequest(userId, callback));
    }

    cancelGameFriendRequest(userId: Types.IdInput): Promise<void> {
        return invokeVoid(this.nativeClient, (native, callback) => native.cancelGameFriendRequest(userId, callback));
    }

    removeDiscordAndGameFriend(userId: Types.IdInput): Promise<void> {
        return invokeVoid(this.nativeClient, (native, callback) => native.removeDiscordAndGameFriend(userId, callback));
    }

    removeGameFriend(userId: Types.IdInput): Promise<void> {
        return invokeVoid(this.nativeClient, (native, callback) => native.removeGameFriend(userId, callback));
    }

    blockUser(userId: Types.IdInput): Promise<void> {
        return invokeVoid(this.nativeClient, (native, callback) => native.blockUser(userId, callback));
    }

    unblockUser(userId: Types.IdInput): Promise<void> {
        return invokeVoid(this.nativeClient, (native, callback) => native.unblockUser(userId, callback));
    }

    // #endregion
    // #region Messaging

    getChannelHandle(channelId: Types.IdInput): Types.ChannelHandle | null {
        return this.#requireNative().getChannelHandle(channelId);
    }

    getMessageHandle(messageId: Types.IdInput): Types.Message | null {
        return this.#requireNative().getMessageHandle(messageId);
    }

    sendUserMessage(recipientId: Types.IdInput, content: string): Promise<{ messageId: Types.Id }> {
        return invokeResult<Native.NativeMessageIdResult, { messageId: Types.Id }>(
            this.nativeClient,
            (native, callback) => native.sendUserMessage(recipientId, content, callback),
            result => ({ messageId: result.messageId }),
        );
    }

    sendUserMessageWithMetadata(recipientId: Types.IdInput, content: string, metadata: Types.Metadata): Promise<{ messageId: Types.Id }> {
        return invokeResult<Native.NativeMessageIdResult, { messageId: Types.Id }>(
            this.nativeClient,
            (native, callback) => native.sendUserMessageWithMetadata(recipientId, content, metadata, callback),
            result => ({ messageId: result.messageId }),
        );
    }

    sendLobbyMessage(lobbyId: Types.IdInput, content: string): Promise<{ messageId: Types.Id }> {
        return invokeResult<Native.NativeMessageIdResult, { messageId: Types.Id }>(
            this.nativeClient,
            (native, callback) => native.sendLobbyMessage(lobbyId, content, callback),
            result => ({ messageId: result.messageId }),
        );
    }

    sendLobbyMessageWithMetadata(lobbyId: Types.IdInput, content: string, metadata: Types.Metadata): Promise<{ messageId: Types.Id }> {
        return invokeResult<Native.NativeMessageIdResult, { messageId: Types.Id }>(
            this.nativeClient,
            (native, callback) => native.sendLobbyMessageWithMetadata(lobbyId, content, metadata, callback),
            result => ({ messageId: result.messageId }),
        );
    }

    getUserMessagesWithLimit(recipientId: Types.IdInput, limit: number): Promise<Types.Message[]> {
        return invokeResult<Native.NativeMessagesResult, Types.Message[]>(
            this.nativeClient,
            (native, callback) => native.getUserMessagesWithLimit(recipientId, limit, callback),
            result => result.messages,
        );
    }

    getLobbyMessagesWithLimit(lobbyId: Types.IdInput, limit: number): Promise<Types.Message[]> {
        return invokeResult<Native.NativeMessagesResult, Types.Message[]>(
            this.nativeClient,
            (native, callback) => native.getLobbyMessagesWithLimit(lobbyId, limit, callback),
            result => result.messages,
        );
    }

    getUserMessageSummaries(): Promise<Types.UserMessageSummary[]> {
        return invokeResult<Native.NativeMessageSummariesResult, Types.UserMessageSummary[]>(
            this.nativeClient,
            (native, callback) => native.getUserMessageSummaries(callback),
            result => result.summaries,
        );
    }

    editUserMessage(recipientId: Types.IdInput, messageId: Types.IdInput, content: string): Promise<void> {
        return invokeVoid(this.nativeClient, (native, callback) => native.editUserMessage(recipientId, messageId, content, callback));
    }

    deleteUserMessage(recipientId: Types.IdInput, messageId: Types.IdInput): Promise<void> {
        return invokeVoid(this.nativeClient, (native, callback) => native.deleteUserMessage(recipientId, messageId, callback));
    }

    canOpenMessageInDiscord(messageId: Types.IdInput): boolean {
        return this.#requireNative().canOpenMessageInDiscord(messageId);
    }

    openMessageInDiscord(messageId: Types.IdInput): Promise<void> {
        return invokeVoid(this.nativeClient, (native, callback) => native.openMessageInDiscord(messageId, callback));
    }

    setShowingChat(showingChat: boolean): void {
        this.#requireNative().setShowingChat(showingChat);
    }

    // #endregion
}

/**
 * Legacy discord-rpc style login/wrapper. Also exposed as the default
 * `RPC.Client` export for existing rich-presence consumers.
 */
export class LegacyClient extends Client {
    constructor();
    constructor(options?: { transport: 'websocket' | 'ipc' }) {
        super();
        void options;
    }

    async login(options: Types.LoginOptions): Promise<void> {
        if (!options || options.clientId === undefined || options.clientId === null) throw new TypeError('Login expects { clientId: string }');
        this.setApplicationId(options.clientId);
        this.loggedIn = true;
        queueMicrotask(() => {
            if (!this.destroyed) this.emit('ready');
        });
    }

    /** Legacy alias for `updateRichPresence()`. */
    setActivity(activity: Types.Activity): Promise<void> {
        return this.updateRichPresence(activity);
    }

    /** @deprecated Use `setActivity()` / `updateRichPresence()`. */
    updateActivity(activity: Types.Activity): Promise<void> {
        return this.updateRichPresence(activity);
    }

    /** Legacy alias for `clearRichPresence()`. */
    clearActivity(): void {
        if (this.nativeClient && !this.destroyed) this.nativeClient.clearRichPresence();
    }

    /** Legacy connection flag: true after `login()`, `connect()`, or a live status. */
    isConnected(): boolean {
        if (this.destroyed || !this.nativeClient) return false;
        if (this.loggedIn) return true;
        return this.nativeClient.getStatus() !== 'disconnected';
    }
}
