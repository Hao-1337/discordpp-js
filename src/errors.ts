import type * as Types from './types.js';

/**
 * Error thrown/rejected when a Discord Social SDK callback returns an
 * unsuccessful `ClientResult`.
 *
 * The raw result fields are copied onto the error instance (and kept under
 * `result`) so callers can inspect `errorType`, `errorCode`, HTTP `status`,
 * `responseBody`, `retryable`, and `retryAfter`.
 */
export class DiscordSDKError extends Error {
    readonly successful: false = false;
    readonly result: Types.ClientResult;
    readonly errorType: Types.ErrorType;
    readonly errorCode: number;
    readonly error: string;
    readonly status: number;
    readonly responseBody: string;
    readonly retryable: boolean;
    readonly retryAfter: number;

    constructor(result: Types.ClientResult) {
        super(result.error || `Discord SDK request failed (${result.errorType})`);
        this.name = 'DiscordSDKError';
        this.result = result;
        this.errorType = result.errorType;
        this.errorCode = result.errorCode;
        this.error = result.error;
        this.status = result.status;
        this.responseBody = result.responseBody;
        this.retryable = result.retryable;
        this.retryAfter = result.retryAfter;
        Object.setPrototypeOf(this, new.target.prototype);
    }
}
