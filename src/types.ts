
/** Snowflake IDs are serialized as decimal strings by the native addon. */
export type Id = string;

/** Inputs accept strings, safe numbers, or bigints (see `ParseSnowflake`). */
export type IdInput = string | number | bigint;

export type Metadata = Record<string, string>;

export type ActivityType = 'playing' | 'streaming' | 'listening' | 'watching' | 'competing' | 'custom' | 'customStatus' | 'hang' | 'hangStatus';

export type ActivityGamePlatform = 'desktop' | 'xbox' | 'samsung' | 'ios' | 'android' | 'embedded' | 'ps4' | 'ps5';

export type StatusDisplayType = 'name' | 'state' | 'details';

export type StatusType = 'online' | 'offline' | 'blocked' | 'idle' | 'dnd' | 'invisible' | 'streaming' | 'unknown';

export type TokenType = 'user' | 'bearer';

export type LoggingSeverity = 'verbose' | 'info' | 'warning' | 'error' | 'none';

export type IntegrationType = 'guildInstall' | 'userInstall';

export type ChallengeMethod = 's256';

export type RelationshipGroup = 'onlinePlayingGame' | 'onlineElsewhere' | 'offline';

export type ClientStatus = 'disconnected' | 'connecting' | 'connected' | 'ready' | 'reconnecting' | 'disconnecting' | 'httpWait';

export type ClientError = 'none' | 'connectionFailed' | 'unexpectedClose' | 'connectionCanceled' | 'unknown';

export type ErrorType = 'none' | 'networkError' | 'httpError' | 'clientNotReady' | 'disabled' | 'clientDestroyed' | 'validationError' | 'aborted' | 'authorizationFailed' | 'rpcError' | 'unknown';

export type RelationshipType = 'none' | 'friend' | 'blocked' | 'pendingIncoming' | 'pendingOutgoing' | 'implicit' | 'suggestion' | 'unknown';

export type ChannelType =
    | 'guildText'
    | 'dm'
    | 'guildVoice'
    | 'groupDm'
    | 'guildCategory'
    | 'guildNews'
    | 'guildStore'
    | 'guildNewsThread'
    | 'guildPublicThread'
    | 'guildPrivateThread'
    | 'guildStageVoice'
    | 'guildDirectory'
    | 'guildForum'
    | 'guildMedia'
    | 'lobby'
    | 'ephemeralDm'
    | 'unknown';

export type ActivityActionType = 'invalid' | 'join' | 'joinRequest';

export type AdditionalContentType = 'other' | 'attachment' | 'poll' | 'voiceMessage' | 'thread' | 'embed' | 'sticker' | 'unknown';

export type PartyPrivacy = 'public' | 'private';

export type ProviderType = 'oidc' | 'epicOnlineServices' | 'steam' | 'unity' | 'discordBot' | 'none' | 'unknown';

// #region Client results

export interface ClientResult {
    successful: boolean;
    errorType: ErrorType;
    errorCode: number;
    error: string;
    /** HTTP-style status code reported by the SDK. */
    status: number;
    responseBody: string;
    retryable: boolean;
    retryAfter: number;
}

export interface TokenResult extends ClientResult {
    accessToken: string;
    refreshToken: string;
    tokenType: TokenType;
    expiresIn: number;
    scopes: string;
}

// #endregion
// #region Activity / Rich Presence

export interface ActivityButton {
    label: string;
    url: string;
}

export interface ActivityAssets {
    largeImage?: string | null;
    largeText?: string | null;
    largeUrl?: string | null;
    smallImage?: string | null;
    smallText?: string | null;
    smallUrl?: string | null;
    inviteCoverImage?: string | null;
}

export interface ActivityTimestamps {
    start?: number | null;
    end?: number | null;
}

export interface ActivityParty {
    id?: string;
    currentSize?: number;
    maxSize?: number;
    privacy?: PartyPrivacy;
}

export interface ActivitySecrets {
    join?: string;
}

/**
 * Activity payload accepted by `updateRichPresence` / `setActivity`.
 *
 * Both the Social SDK nested shape (`assets`, `timestamps`, `party`,
 * `secrets`) and the flattened discord-rpc aliases (`largeImageKey`,
 * `startTimestamp`, `partyId`, `joinSecret`, ...) are supported.
 * Native `ActivityToJs` output fills both representations.
 */
export interface Activity {
    name?: string;
    type?: ActivityType | number;
    statusDisplayType?: StatusDisplayType | number;
    details?: string | null;
    detailsUrl?: string | null;
    state?: string | null;
    stateUrl?: string | null;
    applicationId?: IdInput;
    parentApplicationId?: IdInput;
    supportedPlatforms?: number | ActivityGamePlatform[];
    timestamps?: ActivityTimestamps;
    startTimestamp?: number;
    endTimestamp?: number;
    assets?: ActivityAssets;
    largeImageKey?: string | null;
    largeImageText?: string | null;
    smallImageKey?: string | null;
    smallImageText?: string | null;
    party?: ActivityParty;
    partyId?: string;
    partySize?: [number, number];
    secrets?: ActivitySecrets;
    joinSecret?: string;
    buttons?: ActivityButton[];
    /** Accepted by the legacy discord-rpc API; ignored by the SDK parser. */
    instance?: boolean;
}

// #endregion
// #region Invites / Game SDK

export interface ActivityInvite {
    senderId: Id;
    channelId: Id;
    messageId: Id;
    applicationId: Id;
    parentApplicationId: Id;
    partyId: string;
    sessionId: string;
    type: ActivityActionType;
    isValid: boolean;
}

export interface ActivityInviteInput {
    senderId?: IdInput;
    channelId?: IdInput;
    messageId?: IdInput;
    applicationId?: IdInput;
    parentApplicationId?: IdInput;
    partyId?: string;
    sessionId?: string;
    type?: ActivityActionType | 'join_request' | 'joinrequest' | number;
    isValid?: boolean;
}

// #endregion
// #region Users / relationships

export interface UserApplicationProfile {
    username: string;
    avatarHash: string;
    metadata: string;
    providerId: string | null;
    providerIssuedUserId: string;
    providerType: ProviderType;
}

export interface User {
    id: Id;
    username: string;
    displayName: string;
    globalName: string | null;
    avatar: string | null;
    avatarUrl: string;
    status: StatusType;
    isProvisional: boolean;
    relationship: Relationship | null;
    gameActivity?: Activity;
    userApplicationProfiles: UserApplicationProfile[];
}

export interface Relationship {
    id: Id;
    discordType: RelationshipType;
    gameType: RelationshipType;
    isSpamRequest: boolean;
    user?: User;
}

// #endregion
// #region Lobbies / guild channels

export interface GuildMinimal {
    id: Id;
    name: string;
}

export interface LinkedLobby {
    applicationId: Id;
    lobbyId: Id;
}

export interface LinkedChannel {
    id: Id;
    name: string;
    guildId: Id;
}

export interface GuildChannel {
    id: Id;
    name: string;
    type: ChannelType;
    position: number;
    parentId: Id | null;
    isLinkable: boolean;
    isViewableAndWriteableByAllMembers: boolean;
    linkedLobby?: LinkedLobby;
}

export interface LobbyMember {
    id: Id;
    metadata: Metadata;
    connected: boolean;
    canLinkLobby: boolean;
    user?: User;
}

export interface Lobby {
    id: Id;
    metadata: Metadata;
    memberIds: Id[];
    members: LobbyMember[];
    linkedChannel?: LinkedChannel;
}

// #endregion
// #region Messaging

export interface ChannelHandle {
    id: Id;
    name: string;
    type: ChannelType;
    recipients: Id[];
}

export interface AdditionalContent {
    type: AdditionalContentType;
    title: string | null;
    count: number;
}

export interface Message {
    id: Id;
    content: string;
    rawContent: string;
    authorId: Id;
    channelId: Id;
    recipientId: Id;
    sentTimestamp: number;
    editedTimestamp: number;
    sentFromGame: boolean;
    metadata: Metadata;
    moderationMetadata: Metadata;
    applicationId: Id | null;
    additionalName: string | null;
    disclosureType?: number;
    author?: User;
    recipient?: User;
    channel?: ChannelHandle;
    lobbyId?: Id;
    additionalContent?: AdditionalContent;
}

export interface UserMessageSummary {
    userId: Id;
    lastMessageId: Id;
}
// #endregion

// #region OAuth2 (SDK client methods)
export interface AuthorizationCodeChallenge {
    method: ChallengeMethod;
    challenge: string;
}

export interface AuthorizationCodeVerifier {
    verifier: string;
    challenge: AuthorizationCodeChallenge;
}

export interface AuthorizeArgs {
    /** Defaults to the application id set with `setApplicationId()` / `login()`. */
    clientId?: IdInput;
    /** Space-separated string or an array joined with spaces. Defaults to presence scopes. */
    scopes?: string | readonly string[];
    state?: string;
    nonce?: string;
    customSchemeParam?: string;
    codeChallenge?: AuthorizationCodeChallenge;
    integrationType?: IntegrationType;
}

export interface DeviceAuthorizationArgs {
    /** Defaults to the application id set with `setApplicationId()` / `login()`. */
    clientId?: IdInput;
    /** Space-separated string or an array joined with spaces. Defaults to presence scopes. */
    scopes?: string | readonly string[];
}

export interface GetTokenParams {
    /** Defaults to the application id set with `setApplicationId()` / `login()`. */
    applicationId?: IdInput;
    code: string;
    codeVerifier: string;
    redirectUri: string;
}

export interface AuthorizeResult {
    code: string;
    redirectUri: string;
}

export interface FetchCurrentUserResult {
    id: Id;
    name: string;
}
// #endregion

// #region Events
export interface StatusChangedEvent {
    status: ClientStatus;
    error: ClientError;
    errorDetail: number;
}

export interface LogEvent {
    message: string;
    severity: LoggingSeverity;
}

export interface JoinSecretEvent {
    joinSecret: string;
}

export interface JoinWithApplicationEvent {
    applicationId: Id;
    joinSecret: string;
}

export interface LobbyIdEvent {
    lobbyId: Id;
}

export interface LobbyMemberEvent {
    lobbyId: Id;
    memberId: Id;
}

export interface RelationshipUpdateEvent {
    userId: Id;
    isDiscordRelationshipUpdate: boolean;
}

export interface UserEvent {
    userId: Id;
}

export interface MessageEvent {
    messageId: Id;
}

export interface MessageDeletedEvent {
    messageId: Id;
    channelId: Id;
}

/** Event payloads emitted by `Client`. */
export interface ClientEvents {
    /** Legacy discord-rpc compatibility event; also emitted when status becomes `ready`. */
    ready: [];
    statusChanged: [StatusChangedEvent];
    log: [LogEvent];
    activityInviteCreated: [ActivityInvite];
    activityInviteUpdated: [ActivityInvite];
    activityJoin: [JoinSecretEvent];
    activityJoinWithApplication: [JoinWithApplicationEvent];
    lobbyCreated: [LobbyIdEvent];
    lobbyDeleted: [LobbyIdEvent];
    lobbyUpdated: [LobbyIdEvent];
    lobbyMemberAdded: [LobbyMemberEvent];
    lobbyMemberRemoved: [LobbyMemberEvent];
    lobbyMemberUpdated: [LobbyMemberEvent];
    relationshipCreated: [RelationshipUpdateEvent];
    relationshipDeleted: [RelationshipUpdateEvent];
    relationshipGroupsUpdated: [UserEvent];
    userUpdated: [UserEvent];
    messageCreated: [MessageEvent];
    messageDeleted: [MessageDeletedEvent];
    messageUpdated: [MessageEvent];
    authorizeRequest: [];
    authorizeDeviceScreenClosed: [];
    tokenExpiration: [];
}
// #endregion

// #region Client / legacy options
/** Options accepted by the TypeScript `Client` constructor. */
export interface ClientOptions {
    applicationId?: IdInput;
    /** Minimum severity forwarded through the `log` event. Defaults to `info`. */
    logSeverity?: LoggingSeverity;
    /** Sets the SDK's HTTP request timeout in milliseconds. */
    httpRequestTimeout?: number;
    /** PID of the game window for the Discord overlay. */
    gameWindowPid?: number;
}

/** Legacy discord-rpc `login()` option shape. */
export interface LoginOptions {
    clientId: IdInput;
    /** IDK */
    scope?: string[];
}
// #endregion
