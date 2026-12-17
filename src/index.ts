import { LegacyClient } from './client.js';

export { Client, LegacyClient } from './client.js';
export { DiscordSDKError } from './errors.js';
export * from './types.js';
export * from './oauth2.js';
export * as oauth2 from './oauth2.js';

/** Default export kept compatible with the old `discord-rpc`-style API. */
const RPC = { Client: LegacyClient };

export default RPC;
