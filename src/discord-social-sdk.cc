#include <napi.h>

#define DISCORDPP_IMPLEMENTATION
#include <discordpp.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace hao1337::discord {
using namespace Napi;

// Value helpers

namespace {

std::string ToLower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

std::optional<std::string> ReadStringField(const Object& object, const char* key) {
    if (!object.Has(key)) return std::nullopt;

    Value value = object.Get(key);
    if (!value.IsString()) return std::nullopt;

    std::string text = value.As<String>().Utf8Value();
    if (text.empty()) return std::nullopt;

    return text;
}

bool ReadBoolField(const Object& object, const char* key, bool& out) {
    if (!object.Has(key)) return false;

    Value value = object.Get(key);
    if (!value.IsBoolean()) return false;

    out = value.As<Boolean>().Value();
    return true;
}

bool ReadNumberField(const Object& object, const char* key, double& out) {
    if (!object.Has(key)) return false;

    Value value = object.Get(key);
    if (!value.IsNumber()) return false;

    const double raw = value.As<Number>().DoubleValue();
    if (!std::isfinite(raw)) return false;

    out = raw;
    return true;
}

bool ParseSnowflake(const Value& value, uint64_t& out) {
    if (value.IsBigInt()) {
        bool lossless = false;
        out = value.As<BigInt>().Uint64Value(&lossless);
        return lossless;
    }

    if (value.IsNumber()) {
        const double raw = value.As<Number>().DoubleValue();
        if (!std::isfinite(raw) || raw < 0.0 || raw != std::floor(raw)) return false;
        out = static_cast<uint64_t>(raw);
        return true;
    }

    if (value.IsString()) {
        const std::string text = value.As<String>().Utf8Value();
        if (text.empty()) return false;

        // Parse manually: the addon is compiled with Node's `_HAS_EXCEPTIONS=0`,
        // so std::stoull's error path would abort the process instead of throwing.
        uint64_t parsed = 0;
        for (const char ch : text) {
            if (ch < '0' || ch > '9') return false;
            const uint64_t digit = static_cast<uint64_t>(ch - '0');
            if (parsed > (std::numeric_limits<uint64_t>::max() - digit) / 10) return false;
            parsed = parsed * 10 + digit;
        }

        out = parsed;
        return true;
    }

    return false;
}

bool ReadIdField(const Object& object, const char* key, uint64_t& out) {
    if (!object.Has(key)) return false;
    return ParseSnowflake(object.Get(key), out);
}

bool ReadIdArg(const CallbackInfo& info, size_t index, const char* name, uint64_t& out) {
    if (index < info.Length() && ParseSnowflake(info[index], out)) return true;

    TypeError::New(info.Env(), std::string("'") + name + "' must be a Discord snowflake (string, number or bigint)")
        .ThrowAsJavaScriptException();
    return false;
}

bool ReadIntArg(const CallbackInfo& info, size_t index, const char* name, int32_t& out, int32_t fallback) {
    if (index >= info.Length() || info[index].IsUndefined() || info[index].IsNull()) {
        out = fallback;
        return true;
    }

    Value value = info[index];
    if (value.IsNumber()) {
        out = value.As<Number>().Int32Value();
        return true;
    }

    if (value.IsBigInt()) {
        bool lossless = false;
        out = static_cast<int32_t>(value.As<BigInt>().Int64Value(&lossless));
        return true;
    }

    TypeError::New(info.Env(), std::string("'") + name + "' must be a number").ThrowAsJavaScriptException();
    return false;
}

bool ReadDoubleArg(const CallbackInfo& info, size_t index, const char* name, double& out, double fallback) {
    if (index >= info.Length() || info[index].IsUndefined() || info[index].IsNull()) {
        out = fallback;
        return true;
    }

    if (info[index].IsNumber()) {
        out = info[index].As<Number>().DoubleValue();
        return true;
    }

    TypeError::New(info.Env(), std::string("'") + name + "' must be a number").ThrowAsJavaScriptException();
    return false;
}

bool ReadBoolArg(const CallbackInfo& info, size_t index, const char* name, bool& out, bool fallback) {
    if (index >= info.Length() || info[index].IsUndefined() || info[index].IsNull()) {
        out = fallback;
        return true;
    }

    if (info[index].IsBoolean()) {
        out = info[index].As<Boolean>().Value();
        return true;
    }

    TypeError::New(info.Env(), std::string("'") + name + "' must be a boolean").ThrowAsJavaScriptException();
    return false;
}

bool ReadStringArg(const CallbackInfo& info, size_t index, const char* name, std::string& out, bool required) {
    if (index >= info.Length() || info[index].IsUndefined() || info[index].IsNull()) {
        if (!required) return true;

        TypeError::New(info.Env(), std::string("'") + name + "' must be a string").ThrowAsJavaScriptException();
        return false;
    }

    if (info[index].IsString()) {
        out = info[index].As<String>().Utf8Value();
        return true;
    }

    TypeError::New(info.Env(), std::string("'") + name + "' must be a string").ThrowAsJavaScriptException();
    return false;
}

bool ReadObjectArg(const CallbackInfo& info, size_t index, const char* name, Object& out) {
    if (index < info.Length() && info[index].IsObject()) {
        out = info[index].As<Object>();
        return true;
    }

    TypeError::New(info.Env(), std::string("'") + name + "' must be an object").ThrowAsJavaScriptException();
    return false;
}

bool ReadFunctionArg(const CallbackInfo& info, size_t index, Function& out) {
    if (index < info.Length() && info[index].IsFunction()) {
        out = info[index].As<Function>();
        return true;
    }

    TypeError::New(info.Env(), "Expected a callback function").ThrowAsJavaScriptException();
    return false;
}

Napi::Value StrOrNull(Napi::Env env, const std::optional<std::string>& value) {
    if (!value || value->empty()) return env.Null();
    return String::New(env, *value);
}

Napi::Value IdToJs(Napi::Env env, uint64_t value) {
    return String::New(env, std::to_string(value));
}

Napi::Value OptIdToJs(Napi::Env env, const std::optional<uint64_t>& value) {
    if (!value) return env.Null();
    return IdToJs(env, *value);
}

Napi::Value IdArrayToJs(Napi::Env env, const std::vector<uint64_t>& values) {
    Array array = Array::New(env, values.size());
    for (size_t index = 0; index < values.size(); ++index) {
        array.Set(static_cast<uint32_t>(index), IdToJs(env, values[index]));
    }
    return array;
}

std::vector<uint64_t> ParseIdArray(const Value& value) {
    std::vector<uint64_t> values;
    if (!value.IsArray()) return values;

    const Array array = value.As<Array>();
    for (uint32_t index = 0; index < array.Length(); ++index) {
        uint64_t parsed = 0;
        if (ParseSnowflake(array.Get(index), parsed)) values.push_back(parsed);
    }

    return values;
}

std::unordered_map<std::string, std::string> ParseMetadata(const Value& value) {
    std::unordered_map<std::string, std::string> metadata;
    if (!value.IsObject()) return metadata;

    const Object object = value.As<Object>();
    const Array keys = object.GetPropertyNames();

    for (uint32_t index = 0; index < keys.Length(); ++index) {
        Value key = keys.Get(index);
        if (!key.IsString()) continue;

        Value entry = object.Get(key);
        if (!entry.IsString()) continue;

        metadata.emplace(key.As<String>().Utf8Value(), entry.As<String>().Utf8Value());
    }

    return metadata;
}

Napi::Value MetadataToJs(Napi::Env env, const std::unordered_map<std::string, std::string>& metadata) {
    Object object = Object::New(env);

    for (const auto& entry : metadata) {
        object.Set(entry.first, String::New(env, entry.second));
    }

    return object;
}

template <typename Enum>
struct EnumEntry {
    const char* name;
    Enum value;
};

template <typename Enum, size_t Count>
using EnumTable = std::array<EnumEntry<Enum>, Count>;

template <typename Enum, size_t Count>
bool ParseEnum(const Value& value, const EnumTable<Enum, Count>& table, Enum& out) {
    if (value.IsNumber()) {
        out = static_cast<Enum>(value.As<Number>().Int32Value());
        return true;
    }

    if (!value.IsString()) return false;

    const std::string name = ToLower(value.As<String>().Utf8Value());

    for (size_t index = 0; index < Count; ++index) {
        if (name == table[index].name) {
            out = table[index].value;
            return true;
        }
    }

    return false;
}

template <typename Enum, size_t Count>
std::string EnumToString(Enum value, const EnumTable<Enum, Count>& table) {
    for (size_t index = 0; index < Count; ++index) {
        if (table[index].value == value) return table[index].name;
    }

    return std::string();
}

constexpr EnumTable<discordpp::ActivityTypes, 9> kActivityTypes = {{
    {"playing", discordpp::ActivityTypes::Playing},
    {"streaming", discordpp::ActivityTypes::Streaming},
    {"listening", discordpp::ActivityTypes::Listening},
    {"watching", discordpp::ActivityTypes::Watching},
    {"custom", discordpp::ActivityTypes::CustomStatus},
    {"customstatus", discordpp::ActivityTypes::CustomStatus},
    {"competing", discordpp::ActivityTypes::Competing},
    {"hang", discordpp::ActivityTypes::HangStatus},
    {"hangstatus", discordpp::ActivityTypes::HangStatus},
}};

constexpr EnumTable<discordpp::StatusDisplayTypes, 3> kStatusDisplayTypes = {{
    {"name", discordpp::StatusDisplayTypes::Name},
    {"state", discordpp::StatusDisplayTypes::State},
    {"details", discordpp::StatusDisplayTypes::Details},
}};

constexpr EnumTable<discordpp::StatusType, 8> kStatusTypes = {{
    {"online", discordpp::StatusType::Online},
    {"offline", discordpp::StatusType::Offline},
    {"blocked", discordpp::StatusType::Blocked},
    {"idle", discordpp::StatusType::Idle},
    {"dnd", discordpp::StatusType::Dnd},
    {"invisible", discordpp::StatusType::Invisible},
    {"streaming", discordpp::StatusType::Streaming},
    {"unknown", discordpp::StatusType::Unknown},
}};

constexpr EnumTable<discordpp::AuthorizationTokenType, 2> kTokenTypes = {{
    {"user", discordpp::AuthorizationTokenType::User},
    {"bearer", discordpp::AuthorizationTokenType::Bearer},
}};

constexpr EnumTable<discordpp::LoggingSeverity, 5> kLoggingSeverities = {{
    {"verbose", discordpp::LoggingSeverity::Verbose},
    {"info", discordpp::LoggingSeverity::Info},
    {"warning", discordpp::LoggingSeverity::Warning},
    {"error", discordpp::LoggingSeverity::Error},
    {"none", discordpp::LoggingSeverity::None},
}};

constexpr EnumTable<discordpp::IntegrationType, 2> kIntegrationTypes = {{
    {"guildinstall", discordpp::IntegrationType::GuildInstall},
    {"userinstall", discordpp::IntegrationType::UserInstall},
}};

constexpr EnumTable<discordpp::RelationshipGroupType, 3> kRelationshipGroups = {{
    {"onlineplayinggame", discordpp::RelationshipGroupType::OnlinePlayingGame},
    {"onlineelsewhere", discordpp::RelationshipGroupType::OnlineElsewhere},
    {"offline", discordpp::RelationshipGroupType::Offline},
}};

constexpr EnumTable<discordpp::AuthenticationCodeChallengeMethod, 1> kChallengeMethods = {{
    {"s256", discordpp::AuthenticationCodeChallengeMethod::S256},
}};

std::string ClientStatusToString(discordpp::Client::Status status) {
    switch (status) {
        case discordpp::Client::Status::Disconnected: return "disconnected";
        case discordpp::Client::Status::Connecting: return "connecting";
        case discordpp::Client::Status::Connected: return "connected";
        case discordpp::Client::Status::Ready: return "ready";
        case discordpp::Client::Status::Reconnecting: return "reconnecting";
        case discordpp::Client::Status::Disconnecting: return "disconnecting";
        case discordpp::Client::Status::HttpWait: return "httpWait";
    }

    return "unknown";
}

std::string ClientErrorToString(discordpp::Client::Error error) {
    switch (error) {
        case discordpp::Client::Error::None: return "none";
        case discordpp::Client::Error::ConnectionFailed: return "connectionFailed";
        case discordpp::Client::Error::UnexpectedClose: return "unexpectedClose";
        case discordpp::Client::Error::ConnectionCanceled: return "connectionCanceled";
    }

    return "unknown";
}

std::string ErrorTypeToString(discordpp::ErrorType type) {
    switch (type) {
        case discordpp::ErrorType::None: return "none";
        case discordpp::ErrorType::NetworkError: return "networkError";
        case discordpp::ErrorType::HTTPError: return "httpError";
        case discordpp::ErrorType::ClientNotReady: return "clientNotReady";
        case discordpp::ErrorType::Disabled: return "disabled";
        case discordpp::ErrorType::ClientDestroyed: return "clientDestroyed";
        case discordpp::ErrorType::ValidationError: return "validationError";
        case discordpp::ErrorType::Aborted: return "aborted";
        case discordpp::ErrorType::AuthorizationFailed: return "authorizationFailed";
        case discordpp::ErrorType::RPCError: return "rpcError";
    }

    return "unknown";
}

std::string RelationshipTypeToString(discordpp::RelationshipType type) {
    switch (type) {
        case discordpp::RelationshipType::None: return "none";
        case discordpp::RelationshipType::Friend: return "friend";
        case discordpp::RelationshipType::Blocked: return "blocked";
        case discordpp::RelationshipType::PendingIncoming: return "pendingIncoming";
        case discordpp::RelationshipType::PendingOutgoing: return "pendingOutgoing";
        case discordpp::RelationshipType::Implicit: return "implicit";
        case discordpp::RelationshipType::Suggestion: return "suggestion";
    }

    return "unknown";
}

std::string ChannelTypeToString(discordpp::ChannelType type) {
    switch (type) {
        case discordpp::ChannelType::GuildText: return "guildText";
        case discordpp::ChannelType::Dm: return "dm";
        case discordpp::ChannelType::GuildVoice: return "guildVoice";
        case discordpp::ChannelType::GroupDm: return "groupDm";
        case discordpp::ChannelType::GuildCategory: return "guildCategory";
        case discordpp::ChannelType::GuildNews: return "guildNews";
        case discordpp::ChannelType::GuildStore: return "guildStore";
        case discordpp::ChannelType::GuildNewsThread: return "guildNewsThread";
        case discordpp::ChannelType::GuildPublicThread: return "guildPublicThread";
        case discordpp::ChannelType::GuildPrivateThread: return "guildPrivateThread";
        case discordpp::ChannelType::GuildStageVoice: return "guildStageVoice";
        case discordpp::ChannelType::GuildDirectory: return "guildDirectory";
        case discordpp::ChannelType::GuildForum: return "guildForum";
        case discordpp::ChannelType::GuildMedia: return "guildMedia";
        case discordpp::ChannelType::Lobby: return "lobby";
        case discordpp::ChannelType::EphemeralDm: return "ephemeralDm";
    }

    return "unknown";
}

std::string ActivityActionToString(discordpp::ActivityActionTypes type) {
    switch (type) {
        case discordpp::ActivityActionTypes::Invalid: return "invalid";
        case discordpp::ActivityActionTypes::Join: return "join";
        case discordpp::ActivityActionTypes::JoinRequest: return "joinRequest";
    }

    return "invalid";
}

std::string ContentTypeToString(discordpp::AdditionalContentType type) {
    switch (type) {
        case discordpp::AdditionalContentType::Other: return "other";
        case discordpp::AdditionalContentType::Attachment: return "attachment";
        case discordpp::AdditionalContentType::Poll: return "poll";
        case discordpp::AdditionalContentType::VoiceMessage: return "voiceMessage";
        case discordpp::AdditionalContentType::Thread: return "thread";
        case discordpp::AdditionalContentType::Embed: return "embed";
        case discordpp::AdditionalContentType::Sticker: return "sticker";
    }

    return "unknown";
}

std::string PartyPrivacyToString(discordpp::ActivityPartyPrivacy privacy) {
    return privacy == discordpp::ActivityPartyPrivacy::Public ? "public" : "private";
}

std::string StatusDisplayToString(discordpp::StatusDisplayTypes type) {
    switch (type) {
        case discordpp::StatusDisplayTypes::Name: return "name";
        case discordpp::StatusDisplayTypes::State: return "state";
        case discordpp::StatusDisplayTypes::Details: return "details";
    }

    return "name";
}

std::string VoiceInputModeToString(discordpp::VoiceInputModeType mode) {
    return mode == discordpp::VoiceInputModeType::PushToTalk ? "pushToTalk" : "voiceActivity";
}

std::string SpeakingStateToString(discordpp::DiscordClientGuildVoiceSpeakingState state) {
    switch (state) {
        case discordpp::DiscordClientGuildVoiceSpeakingState::Unavailable: return "unavailable";
        case discordpp::DiscordClientGuildVoiceSpeakingState::Silent: return "silent";
        case discordpp::DiscordClientGuildVoiceSpeakingState::Speaking: return "speaking";
    }

    return "unavailable";
}

std::string CallStatusToString(discordpp::Call::Status status) {
    switch (status) {
        case discordpp::Call::Status::Disconnected: return "disconnected";
        case discordpp::Call::Status::Joining: return "joining";
        case discordpp::Call::Status::Connecting: return "connecting";
        case discordpp::Call::Status::SignalingConnected: return "signalingConnected";
        case discordpp::Call::Status::Connected: return "connected";
        case discordpp::Call::Status::Reconnecting: return "reconnecting";
        case discordpp::Call::Status::Disconnecting: return "disconnecting";
    }

    return "unknown";
}

std::string ProviderTypeToString(discordpp::ExternalIdentityProviderType type) {
    switch (type) {
        case discordpp::ExternalIdentityProviderType::OIDC: return "oidc";
        case discordpp::ExternalIdentityProviderType::EpicOnlineServices: return "epicOnlineServices";
        case discordpp::ExternalIdentityProviderType::Steam: return "steam";
        case discordpp::ExternalIdentityProviderType::Unity: return "unity";
        case discordpp::ExternalIdentityProviderType::DiscordBot: return "discordBot";
        case discordpp::ExternalIdentityProviderType::None: return "none";
        case discordpp::ExternalIdentityProviderType::Unknown: return "unknown";
    }

    return "unknown";
}

discordpp::ActivityGamePlatforms ParsePlatforms(const Value& value) {
    using P = discordpp::ActivityGamePlatforms;

    if (value.IsNumber()) return static_cast<P>(value.As<Number>().Int32Value());
    if (!value.IsArray()) return static_cast<P>(0);

    int32_t mask = 0;
    const Array array = value.As<Array>();

    for (uint32_t index = 0; index < array.Length(); ++index) {
        Value entry = array.Get(index);
        if (entry.IsNumber()) {
            mask |= entry.As<Number>().Int32Value();
            continue;
        }

        if (!entry.IsString()) continue;

        const std::string name = ToLower(entry.As<String>().Utf8Value());
        if (name == "desktop") mask |= 1;
        else if (name == "xbox") mask |= 2;
        else if (name == "samsung") mask |= 4;
        else if (name == "ios") mask |= 8;
        else if (name == "android") mask |= 16;
        else if (name == "embedded") mask |= 32;
        else if (name == "ps4") mask |= 64;
        else if (name == "ps5") mask |= 128;
    }

    return static_cast<P>(mask);
}

discordpp::Activity ParseActivity(const Object& input) {
    discordpp::Activity activity;

    if (auto name = ReadStringField(input, "name")) activity.SetName(*name);

    if (input.Has("type")) {
        discordpp::ActivityTypes type = discordpp::ActivityTypes::Playing;
        if (ParseEnum(input.Get("type"), kActivityTypes, type)) activity.SetType(type);
    }

    if (input.Has("statusDisplayType")) {
        discordpp::StatusDisplayTypes display = discordpp::StatusDisplayTypes::Name;
        if (ParseEnum(input.Get("statusDisplayType"), kStatusDisplayTypes, display)) {
            activity.SetStatusDisplayType(display);
        }
    }

    if (auto details = ReadStringField(input, "details")) activity.SetDetails(*details);
    if (auto detailsUrl = ReadStringField(input, "detailsUrl")) activity.SetDetailsUrl(*detailsUrl);
    if (auto state = ReadStringField(input, "state")) activity.SetState(*state);
    if (auto stateUrl = ReadStringField(input, "stateUrl")) activity.SetStateUrl(*stateUrl);

    uint64_t applicationId = 0;
    if (ReadIdField(input, "applicationId", applicationId)) activity.SetApplicationId(applicationId);

    uint64_t parentApplicationId = 0;
    if (ReadIdField(input, "parentApplicationId", parentApplicationId)) {
        activity.SetParentApplicationId(parentApplicationId);
    }

    if (input.Has("supportedPlatforms")) {
        activity.SetSupportedPlatforms(ParsePlatforms(input.Get("supportedPlatforms")));
    }

    // Timestamps: supports `timestamps: { start, end }` and the flat
    // `startTimestamp` / `endTimestamp` aliases used by discord-rpc.
    discordpp::ActivityTimestamps timestamps;
    bool hasTimestamps = false;
    double number = 0.0;

    const Value timestampsValue = input.Get("timestamps");
    if (timestampsValue.IsObject()) {
        const Object nested = timestampsValue.As<Object>();

        if (ReadNumberField(nested, "start", number) && number > 0.0) {
            timestamps.SetStart(static_cast<uint64_t>(number));
            hasTimestamps = true;
        }

        if (ReadNumberField(nested, "end", number) && number > 0.0) {
            timestamps.SetEnd(static_cast<uint64_t>(number));
            hasTimestamps = true;
        }
    }

    if (ReadNumberField(input, "startTimestamp", number) && number > 0.0) {
        timestamps.SetStart(static_cast<uint64_t>(number));
        hasTimestamps = true;
    }

    if (ReadNumberField(input, "endTimestamp", number) && number > 0.0) {
        timestamps.SetEnd(static_cast<uint64_t>(number));
        hasTimestamps = true;
    }

    if (hasTimestamps) activity.SetTimestamps(timestamps);

    // Assets: supports `assets: { largeImage, ... }` and the flat
    // `largeImageKey` / `smallImageText` aliases used by discord-rpc.
    const Value assetsValue = input.Get("assets");
    const bool hasAssets = assetsValue.IsObject();
    const Object assetsObject = hasAssets ? assetsValue.As<Object>() : Object::New(input.Env());

    auto pickAsset = [&](const char* nestedKey, const char* flatKey) -> std::optional<std::string> {
        if (hasAssets) {
            if (auto value = ReadStringField(assetsObject, nestedKey)) return value;
        }

        return flatKey == nullptr ? std::nullopt : ReadStringField(input, flatKey);
    };

    const auto largeImage = pickAsset("largeImage", "largeImageKey");
    const auto largeText = pickAsset("largeText", "largeImageText");
    const auto largeUrl = pickAsset("largeUrl", nullptr);
    const auto smallImage = pickAsset("smallImage", "smallImageKey");
    const auto smallText = pickAsset("smallText", "smallImageText");
    const auto smallUrl = pickAsset("smallUrl", nullptr);
    const auto inviteCover = pickAsset("inviteCoverImage", nullptr);

    if (largeImage || largeText || largeUrl || smallImage || smallText || smallUrl || inviteCover) {
        discordpp::ActivityAssets assets;
        if (largeImage) assets.SetLargeImage(*largeImage);
        if (largeText) assets.SetLargeText(*largeText);
        if (largeUrl) assets.SetLargeUrl(*largeUrl);
        if (smallImage) assets.SetSmallImage(*smallImage);
        if (smallText) assets.SetSmallText(*smallText);
        if (smallUrl) assets.SetSmallUrl(*smallUrl);
        if (inviteCover) assets.SetInviteCoverImage(*inviteCover);
        activity.SetAssets(assets);
    }

    // Party: supports `party: { id, currentSize, maxSize, privacy }` plus the
    // discord-rpc shaped `partyId` / `partySize: [current, max]` aliases.
    discordpp::ActivityParty party;
    bool hasParty = false;

    const Value partyValue = input.Get("party");
    if (partyValue.IsObject()) {
        const Object nested = partyValue.As<Object>();

        if (auto id = ReadStringField(nested, "id")) {
            party.SetId(*id);
            hasParty = true;
        }

        int32_t size = 0;
        if (ReadNumberField(nested, "currentSize", number)) {
            size = static_cast<int32_t>(number);
            party.SetCurrentSize(size);
            hasParty = true;
        }

        if (ReadNumberField(nested, "maxSize", number)) {
            size = static_cast<int32_t>(number);
            party.SetMaxSize(size);
            hasParty = true;
        }

        if (nested.Has("privacy")) {
            const std::string privacy = ToLower(nested.Get("privacy").IsString()
                ? nested.Get("privacy").As<String>().Utf8Value()
                : std::string());
            if (privacy == "public") {
                party.SetPrivacy(discordpp::ActivityPartyPrivacy::Public);
            } else if (privacy == "private") {
                party.SetPrivacy(discordpp::ActivityPartyPrivacy::Private);
            }
            hasParty = true;
        }
    }

    if (auto id = ReadStringField(input, "partyId")) {
        party.SetId(*id);
        hasParty = true;
    }

    const Value partySize = input.Get("partySize");
    if (partySize.IsArray() && partySize.As<Array>().Length() >= 2) {
        const Array sizes = partySize.As<Array>();
        party.SetCurrentSize(sizes.Get(uint32_t{0}).As<Number>().Int32Value());
        party.SetMaxSize(sizes.Get(uint32_t{1}).As<Number>().Int32Value());
        hasParty = true;
    }

    if (hasParty) activity.SetParty(party);

    // Secrets: only `join` exists in the Social SDK.
    discordpp::ActivitySecrets secrets;
    bool hasSecrets = false;

    const Value secretsValue = input.Get("secrets");
    if (secretsValue.IsObject()) {
        if (auto join = ReadStringField(secretsValue.As<Object>(), "join")) {
            secrets.SetJoin(*join);
            hasSecrets = true;
        }
    }

    if (auto join = ReadStringField(input, "joinSecret")) {
        secrets.SetJoin(*join);
        hasSecrets = true;
    }

    if (hasSecrets) activity.SetSecrets(secrets);

    const Value buttonsValue = input.Get("buttons");
    if (buttonsValue.IsArray()) {
        const Array buttons = buttonsValue.As<Array>();

        for (uint32_t index = 0; index < buttons.Length() && index < 2; ++index) {
            Value entryValue = buttons.Get(index);
            if (!entryValue.IsObject()) continue;

            const Object entry = entryValue.As<Object>();
            const auto label = ReadStringField(entry, "label");
            const auto url = ReadStringField(entry, "url");
            if (!label || !url) continue;

            discordpp::ActivityButton button;
            button.SetLabel(*label);
            button.SetUrl(*url);
            activity.AddButton(button);
        }
    }

    return activity;
}

Napi::Value ActivityToJs(Napi::Env env, const discordpp::Activity& activity) {
    Object result = Object::New(env);

    result.Set("name", String::New(env, activity.Name()));
    result.Set("type", String::New(env, EnumToString(activity.Type(), kActivityTypes)));

    if (auto display = activity.StatusDisplayType()) {
        result.Set("statusDisplayType", String::New(env, StatusDisplayToString(*display)));
    }

    result.Set("details", StrOrNull(env, activity.Details()));
    result.Set("detailsUrl", StrOrNull(env, activity.DetailsUrl()));
    result.Set("state", StrOrNull(env, activity.State()));
    result.Set("stateUrl", StrOrNull(env, activity.StateUrl()));
    result.Set("applicationId", OptIdToJs(env, activity.ApplicationId()));
    result.Set("parentApplicationId", OptIdToJs(env, activity.ParentApplicationId()));
    result.Set("supportedPlatforms", Number::New(env, static_cast<int32_t>(activity.SupportedPlatforms())));

    if (auto assets = activity.Assets()) {
        Object out = Object::New(env);
        out.Set("largeImage", StrOrNull(env, assets->LargeImage()));
        out.Set("largeText", StrOrNull(env, assets->LargeText()));
        out.Set("largeUrl", StrOrNull(env, assets->LargeUrl()));
        out.Set("smallImage", StrOrNull(env, assets->SmallImage()));
        out.Set("smallText", StrOrNull(env, assets->SmallText()));
        out.Set("smallUrl", StrOrNull(env, assets->SmallUrl()));
        out.Set("inviteCoverImage", StrOrNull(env, assets->InviteCoverImage()));
        result.Set("assets", out);

        // discord-rpc compatible aliases.
        result.Set("largeImageKey", StrOrNull(env, assets->LargeImage()));
        result.Set("largeImageText", StrOrNull(env, assets->LargeText()));
        result.Set("smallImageKey", StrOrNull(env, assets->SmallImage()));
        result.Set("smallImageText", StrOrNull(env, assets->SmallText()));
    }

    if (auto timestamps = activity.Timestamps()) {
        Object out = Object::New(env);
        out.Set("start", timestamps->Start() > 0
            ? Napi::Value(Number::New(env, static_cast<double>(timestamps->Start())))
            : Napi::Value(env.Null()));
        out.Set("end", timestamps->End() > 0
            ? Napi::Value(Number::New(env, static_cast<double>(timestamps->End())))
            : Napi::Value(env.Null()));
        result.Set("timestamps", out);

        // discord-rpc compatible aliases.
        if (timestamps->Start() > 0) result.Set("startTimestamp", Number::New(env, static_cast<double>(timestamps->Start())));
        if (timestamps->End() > 0) result.Set("endTimestamp", Number::New(env, static_cast<double>(timestamps->End())));
    }

    if (auto party = activity.Party()) {
        Object out = Object::New(env);
        out.Set("id", String::New(env, party->Id()));
        out.Set("currentSize", Number::New(env, party->CurrentSize()));
        out.Set("maxSize", Number::New(env, party->MaxSize()));
        out.Set("privacy", String::New(env, PartyPrivacyToString(party->Privacy())));
        result.Set("party", out);

        // discord-rpc compatible aliases.
        result.Set("partyId", String::New(env, party->Id()));
        Array size = Array::New(env, 2);
        size.Set(uint32_t{0}, Number::New(env, party->CurrentSize()));
        size.Set(uint32_t{1}, Number::New(env, party->MaxSize()));
        result.Set("partySize", size);
    }

    if (auto secrets = activity.Secrets()) {
        Object out = Object::New(env);
        out.Set("join", String::New(env, secrets->Join()));
        result.Set("secrets", out);
        result.Set("joinSecret", String::New(env, secrets->Join()));
    }

    const std::vector<discordpp::ActivityButton> buttons = activity.GetButtons();
    Array buttonArray = Array::New(env, buttons.size());

    for (size_t index = 0; index < buttons.size(); ++index) {
        Object entry = Object::New(env);
        entry.Set("label", String::New(env, buttons[index].Label()));
        entry.Set("url", String::New(env, buttons[index].Url()));
        buttonArray.Set(static_cast<uint32_t>(index), entry);
    }

    result.Set("buttons", buttonArray);
    return result;
}

discordpp::ActivityInvite ParseActivityInvite(const Object& input) {
    discordpp::ActivityInvite invite;

    uint64_t id = 0;
    if (ReadIdField(input, "senderId", id)) invite.SetSenderId(id);
    if (ReadIdField(input, "channelId", id)) invite.SetChannelId(id);
    if (ReadIdField(input, "messageId", id)) invite.SetMessageId(id);
    if (ReadIdField(input, "applicationId", id)) invite.SetApplicationId(id);
    if (ReadIdField(input, "parentApplicationId", id)) invite.SetParentApplicationId(id);

    if (auto partyId = ReadStringField(input, "partyId")) invite.SetPartyId(*partyId);
    if (auto sessionId = ReadStringField(input, "sessionId")) invite.SetSessionId(*sessionId);

    Value type = input.Get("type");
    if (!type.IsUndefined()) {
        if (type.IsNumber()) {
            invite.SetType(static_cast<discordpp::ActivityActionTypes>(type.As<Number>().Int32Value()));
        } else if (type.IsString()) {
            const std::string name = ToLower(type.As<String>().Utf8Value());
            if (name == "join") {
                invite.SetType(discordpp::ActivityActionTypes::Join);
            } else if (name == "joinrequest" || name == "join_request") {
                invite.SetType(discordpp::ActivityActionTypes::JoinRequest);
            }
        }
    }

    return invite;
}

Napi::Value ActivityInviteToJs(Napi::Env env, const discordpp::ActivityInvite& invite) {
    Object result = Object::New(env);

    result.Set("senderId", IdToJs(env, invite.SenderId()));
    result.Set("channelId", IdToJs(env, invite.ChannelId()));
    result.Set("messageId", IdToJs(env, invite.MessageId()));
    result.Set("applicationId", IdToJs(env, invite.ApplicationId()));
    result.Set("parentApplicationId", IdToJs(env, invite.ParentApplicationId()));
    result.Set("partyId", String::New(env, invite.PartyId()));
    result.Set("sessionId", String::New(env, invite.SessionId()));
    result.Set("type", String::New(env, ActivityActionToString(invite.Type())));
    result.Set("isValid", Boolean::New(env, invite.IsValid()));

    return result;
}

Napi::Value UserToJs(Napi::Env env, const discordpp::UserHandle& user);
Napi::Value RelationshipToJs(Napi::Env env, const discordpp::RelationshipHandle& relationship);

Napi::Value UserToJs(Napi::Env env, const discordpp::UserHandle& user) {
    if (!user) return env.Null();

    Object result = Object::New(env);

    result.Set("id", IdToJs(env, user.Id()));
    result.Set("username", String::New(env, user.Username()));
    result.Set("displayName", String::New(env, user.DisplayName()));
    result.Set("globalName", StrOrNull(env, user.GlobalName()));
    result.Set("avatar", StrOrNull(env, user.Avatar()));
    result.Set("avatarUrl", String::New(env,
        user.AvatarUrl(discordpp::UserHandle::AvatarType::Png, discordpp::UserHandle::AvatarType::Png)));
    result.Set("status", String::New(env, EnumToString(user.Status(), kStatusTypes)));
    result.Set("isProvisional", Boolean::New(env, user.IsProvisional()));

    const discordpp::RelationshipHandle relationship = user.Relationship();
    result.Set("relationship", relationship ? RelationshipToJs(env, relationship) : Napi::Value(env.Null()));

    if (auto activity = user.GameActivity()) {
        result.Set("gameActivity", ActivityToJs(env, *activity));
    }

    const std::vector<discordpp::UserApplicationProfileHandle> profiles = user.UserApplicationProfiles();
    Array profileArray = Array::New(env, profiles.size());

    for (size_t index = 0; index < profiles.size(); ++index) {
        Object profile = Object::New(env);
        profile.Set("username", String::New(env, profiles[index].Username()));
        profile.Set("avatarHash", String::New(env, profiles[index].AvatarHash()));
        profile.Set("metadata", String::New(env, profiles[index].Metadata()));
        profile.Set("providerId", StrOrNull(env, profiles[index].ProviderId()));
        profile.Set("providerIssuedUserId", String::New(env, profiles[index].ProviderIssuedUserId()));
        profile.Set("providerType", String::New(env, ProviderTypeToString(profiles[index].ProviderType())));
        profileArray.Set(static_cast<uint32_t>(index), profile);
    }

    result.Set("userApplicationProfiles", profileArray);
    return result;
}

Napi::Value RelationshipToJs(Napi::Env env, const discordpp::RelationshipHandle& relationship) {
    if (!relationship) return env.Null();

    Object result = Object::New(env);
    result.Set("id", IdToJs(env, relationship.Id()));
    result.Set("discordType", String::New(env, RelationshipTypeToString(relationship.DiscordRelationshipType())));
    result.Set("gameType", String::New(env, RelationshipTypeToString(relationship.GameRelationshipType())));
    result.Set("isSpamRequest", Boolean::New(env, relationship.IsSpamRequest()));

    if (auto user = relationship.User()) {
        result.Set("user", UserToJs(env, *user));
    }

    return result;
}

template <typename T, typename Converter>
Napi::Value ToArray(Napi::Env env, const std::vector<T>& items, Converter convert) {
    Array array = Array::New(env, items.size());

    for (size_t index = 0; index < items.size(); ++index) {
        array.Set(static_cast<uint32_t>(index), convert(env, items[index]));
    }

    return array;
}

Napi::Value GuildMinimalToJs(Napi::Env env, const discordpp::GuildMinimal& guild) {
    Object result = Object::New(env);
    result.Set("id", IdToJs(env, guild.Id()));
    result.Set("name", String::New(env, guild.Name()));
    return result;
}

Napi::Value LinkedLobbyToJs(Napi::Env env, const discordpp::LinkedLobby& lobby) {
    Object result = Object::New(env);
    result.Set("applicationId", IdToJs(env, lobby.ApplicationId()));
    result.Set("lobbyId", IdToJs(env, lobby.LobbyId()));
    return result;
}

Napi::Value LinkedChannelToJs(Napi::Env env, const discordpp::LinkedChannel& channel) {
    Object result = Object::New(env);
    result.Set("id", IdToJs(env, channel.Id()));
    result.Set("name", String::New(env, channel.Name()));
    result.Set("guildId", IdToJs(env, channel.GuildId()));
    return result;
}

Napi::Value GuildChannelToJs(Napi::Env env, const discordpp::GuildChannel& channel) {
    Object result = Object::New(env);

    result.Set("id", IdToJs(env, channel.Id()));
    result.Set("name", String::New(env, channel.Name()));
    result.Set("type", String::New(env, ChannelTypeToString(channel.Type())));
    result.Set("position", Number::New(env, channel.Position()));
    result.Set("parentId", OptIdToJs(env, channel.ParentId()));
    result.Set("isLinkable", Boolean::New(env, channel.IsLinkable()));
    result.Set("isViewableAndWriteableByAllMembers",
        Boolean::New(env, channel.IsViewableAndWriteableByAllMembers()));

    if (auto linked = channel.LinkedLobby()) {
        result.Set("linkedLobby", LinkedLobbyToJs(env, *linked));
    }

    return result;
}

Napi::Value LobbyMemberToJs(Napi::Env env, const discordpp::LobbyMemberHandle& member);

Napi::Value LobbyMemberToJs(Napi::Env env, const discordpp::LobbyMemberHandle& member) {
    if (!member) return env.Null();

    Object result = Object::New(env);
    result.Set("id", IdToJs(env, member.Id()));
    result.Set("metadata", MetadataToJs(env, member.Metadata()));
    result.Set("connected", Boolean::New(env, member.Connected()));
    result.Set("canLinkLobby", Boolean::New(env, member.CanLinkLobby()));

    if (auto user = member.User()) {
        result.Set("user", UserToJs(env, *user));
    }

    return result;
}

Napi::Value LobbyToJs(Napi::Env env, const discordpp::LobbyHandle& lobby) {
    if (!lobby) return env.Null();

    Object result = Object::New(env);
    result.Set("id", IdToJs(env, lobby.Id()));
    result.Set("metadata", MetadataToJs(env, lobby.Metadata()));
    result.Set("memberIds", IdArrayToJs(env, lobby.LobbyMemberIds()));

    const std::vector<discordpp::LobbyMemberHandle> members = lobby.LobbyMembers();
    result.Set("members", ToArray(env, members, [](Napi::Env inner, const discordpp::LobbyMemberHandle& member) {
        return LobbyMemberToJs(inner, member);
    }));

    if (auto channel = lobby.LinkedChannel()) {
        result.Set("linkedChannel", LinkedChannelToJs(env, *channel));
    }

    return result;
}

Napi::Value AdditionalContentToJs(Napi::Env env, const discordpp::AdditionalContent& content) {
    Object result = Object::New(env);
    result.Set("type", String::New(env, ContentTypeToString(content.Type())));
    result.Set("title", StrOrNull(env, content.Title()));
    result.Set("count", Number::New(env, content.Count()));
    return result;
}

Napi::Value MessageToJs(Napi::Env env, const discordpp::MessageHandle& message) {
    if (!message) return env.Null();

    Object result = Object::New(env);

    result.Set("id", IdToJs(env, message.Id()));
    result.Set("content", String::New(env, message.Content()));
    result.Set("rawContent", String::New(env, message.RawContent()));
    result.Set("authorId", IdToJs(env, message.AuthorId()));
    result.Set("channelId", IdToJs(env, message.ChannelId()));
    result.Set("recipientId", IdToJs(env, message.RecipientId()));
    result.Set("sentTimestamp", Number::New(env, static_cast<double>(message.SentTimestamp())));
    result.Set("editedTimestamp", Number::New(env, static_cast<double>(message.EditedTimestamp())));
    result.Set("sentFromGame", Boolean::New(env, message.SentFromGame()));
    result.Set("metadata", MetadataToJs(env, message.Metadata()));
    result.Set("moderationMetadata", MetadataToJs(env, message.ModerationMetadata()));
    result.Set("applicationId", OptIdToJs(env, message.ApplicationId()));
    result.Set("additionalName", StrOrNull(env, message.AdditionalName()));

    if (auto disclosure = message.DisclosureType()) {
        result.Set("disclosureType", Number::New(env, static_cast<int32_t>(*disclosure)));
    }

    if (auto author = message.Author()) {
        result.Set("author", UserToJs(env, *author));
    }

    if (auto recipient = message.Recipient()) {
        result.Set("recipient", UserToJs(env, *recipient));
    }

    if (auto channel = message.Channel()) {
        Object channelObject = Object::New(env);
        channelObject.Set("id", IdToJs(env, channel->Id()));
        channelObject.Set("name", String::New(env, channel->Name()));
        channelObject.Set("type", String::New(env, ChannelTypeToString(channel->Type())));
        channelObject.Set("recipients", IdArrayToJs(env, channel->Recipients()));
        result.Set("channel", channelObject);
    }

    if (auto lobby = message.Lobby()) {
        result.Set("lobbyId", IdToJs(env, lobby->Id()));
    }

    if (auto content = message.AdditionalContent()) {
        result.Set("additionalContent", AdditionalContentToJs(env, *content));
    }

    return result;
}

Napi::Value ClientResultToJs(Napi::Env env, const discordpp::ClientResult& result) {
    Object object = Object::New(env);
    object.Set("successful", Boolean::New(env, result.Successful()));
    object.Set("errorType", String::New(env, ErrorTypeToString(result.Type())));
    object.Set("errorCode", Number::New(env, result.ErrorCode()));
    object.Set("error", String::New(env, result.Error()));
    object.Set("status", Number::New(env, static_cast<int32_t>(result.Status())));
    object.Set("responseBody", String::New(env, result.ResponseBody()));
    object.Set("retryable", Boolean::New(env, result.Retryable()));
    object.Set("retryAfter", Number::New(env, result.RetryAfter()));
    return object;
}

Napi::Value TokenResultToJs(Napi::Env env,
                            const discordpp::ClientResult& result,
                            const std::string& accessToken,
                            const std::string& refreshToken,
                            discordpp::AuthorizationTokenType tokenType,
                            int32_t expiresIn,
                            const std::string& scopes) {
    Object object = ClientResultToJs(env, result).As<Object>();
    object.Set("accessToken", String::New(env, accessToken));
    object.Set("refreshToken", String::New(env, refreshToken));
    object.Set("tokenType", String::New(env, EnumToString(tokenType, kTokenTypes)));
    object.Set("expiresIn", Number::New(env, expiresIn));
    object.Set("scopes", String::New(env, scopes));
    return object;
}

Napi::Value UserMessageSummaryToJs(Napi::Env env, const discordpp::UserMessageSummary& summary) {
    Object object = Object::New(env);
    object.Set("userId", IdToJs(env, summary.UserId()));
    object.Set("lastMessageId", IdToJs(env, summary.LastMessageId()));
    return object;
}

Napi::Value ChannelHandleToJs(Napi::Env env, const discordpp::ChannelHandle& channel) {
    Object object = Object::New(env);
    object.Set("id", IdToJs(env, channel.Id()));
    object.Set("name", String::New(env, channel.Name()));
    object.Set("type", String::New(env, ChannelTypeToString(channel.Type())));
    object.Set("recipients", IdArrayToJs(env, channel.Recipients()));
    return object;
}

}  // namespace

class CallbackSlot;

namespace {

std::mutex g_slotMutex;
std::vector<std::weak_ptr<CallbackSlot>> g_liveSlots;

}  // namespace

class CallbackSlot : public std::enable_shared_from_this<CallbackSlot> {
public:
    using Snapshot = std::function<Napi::Value(Napi::Env)>;

    ~CallbackSlot() { Release(); }

    void Reset(Napi::Env env, const char* name, const Napi::Value& value) {
        Release();

        if (value.IsEmpty() || !value.IsFunction()) return;

        {
            std::lock_guard<std::mutex> lock(mutex_);
            tsfn_ = std::make_shared<Napi::ThreadSafeFunction>(
                Napi::ThreadSafeFunction::New(env, value.As<Function>(), name, 0, 1));
            tsfn_->Unref(env);
        }

        Track();
    }

    void Send(Snapshot snapshot) {
        std::shared_ptr<Napi::ThreadSafeFunction> tsfn;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            tsfn = tsfn_;
        }
        if (!tsfn) return;

        struct Dispatch {
            std::shared_ptr<CallbackSlot> owner;
            Snapshot snapshot;
        };

        auto* boxed = new Dispatch{shared_from_this(), std::move(snapshot)};

        const napi_status status = tsfn->NonBlockingCall(
            boxed,
            [](Napi::Env env, Napi::Function jsCallback, Dispatch* data) {
                std::unique_ptr<Dispatch> owned(data);
                Napi::HandleScope scope(env);

                try {
                    Napi::Value payload = owned->snapshot(env);
                    jsCallback.Call({payload});
                } catch (...) {
                    // Never let a JS exception unwind through the SDK.
                }
            });

        if (status != napi_ok) delete boxed;
    }

    void Release() {
        std::shared_ptr<Napi::ThreadSafeFunction> tsfn;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            tsfn = std::move(tsfn_);
        }
        if (tsfn) tsfn->Release();
    }

private:
    void Track() {
        std::lock_guard<std::mutex> lock(g_slotMutex);
        g_liveSlots.erase(
            std::remove_if(g_liveSlots.begin(), g_liveSlots.end(), [](const std::weak_ptr<CallbackSlot>& entry) { return entry.expired(); }),
            g_liveSlots.end());
        g_liveSlots.push_back(weak_from_this());
    }

    std::mutex mutex_;
    std::shared_ptr<Napi::ThreadSafeFunction> tsfn_;
};

void ReleaseAllCallbacks() {
    std::vector<std::shared_ptr<CallbackSlot>> slots;

    {
        std::lock_guard<std::mutex> lock(g_slotMutex);
        for (const auto& weak : g_liveSlots) {
            if (auto slot = weak.lock()) slots.push_back(slot);
        }
        g_liveSlots.clear();
    }

    for (const auto& slot : slots) slot->Release();
}

std::shared_ptr<CallbackSlot> MakeSlot(Napi::Env env, const char* name, const Napi::Value& value) {
    auto slot = std::make_shared<CallbackSlot>();
    slot->Reset(env, name, value);
    return slot;
}

Object MergeResult(Napi::Env env, const discordpp::ClientResult& result) {
    return ClientResultToJs(env, result).As<Object>();
}

discordpp::AuthorizationArgs ParseAuthorizationArgs(const Object& input) {
    discordpp::AuthorizationArgs args;

    uint64_t clientId = 0;
    if (ReadIdField(input, "clientId", clientId)) args.SetClientId(clientId);
    if (auto scopes = ReadStringField(input, "scopes")) args.SetScopes(*scopes);
    if (auto state = ReadStringField(input, "state")) args.SetState(*state);
    if (auto nonce = ReadStringField(input, "nonce")) args.SetNonce(*nonce);
    if (auto customScheme = ReadStringField(input, "customSchemeParam")) {
        args.SetCustomSchemeParam(*customScheme);
    }

    const Value challengeValue = input.Get("codeChallenge");
    if (challengeValue.IsObject()) {
        const Object challengeInput = challengeValue.As<Object>();
        discordpp::AuthorizationCodeChallenge challenge;

        if (challengeInput.Has("method")) {
            discordpp::AuthenticationCodeChallengeMethod method =
                discordpp::AuthenticationCodeChallengeMethod::S256;
            if (ParseEnum(challengeInput.Get("method"), kChallengeMethods, method)) {
                challenge.SetMethod(method);
            }
        }

        if (auto value = ReadStringField(challengeInput, "challenge")) challenge.SetChallenge(*value);
        args.SetCodeChallenge(challenge);
    }

    if (input.Has("integrationType")) {
        discordpp::IntegrationType type = discordpp::IntegrationType::GuildInstall;
        if (ParseEnum(input.Get("integrationType"), kIntegrationTypes, type)) {
            args.SetIntegrationType(type);
        }
    }

    return args;
}

discordpp::DeviceAuthorizationArgs ParseDeviceAuthorizationArgs(const Object& input) {
    discordpp::DeviceAuthorizationArgs args;

    uint64_t clientId = 0;
    if (ReadIdField(input, "clientId", clientId)) args.SetClientId(clientId);
    if (auto scopes = ReadStringField(input, "scopes")) args.SetScopes(*scopes);

    return args;
}

class DiscordClient : public Napi::ObjectWrap<DiscordClient> {
public:
    static Napi::Object Init(Napi::Env env, Napi::Object exports);

    explicit DiscordClient(const Napi::CallbackInfo& info) : Napi::ObjectWrap<DiscordClient>(info) {
        client_ = std::make_unique<discordpp::Client>();
    }

    ~DiscordClient() override {
        slots_.clear();
        client_.reset();
    }

private:
    // Persistent event slot: `client.setXxxCallback(fn)` -> `slots_["xxx"]`.
    std::shared_ptr<CallbackSlot> SetEventSlot(const char* name, const Napi::CallbackInfo& info, size_t index) {
        Napi::Env env = info.Env();
        const Napi::Value value = index < info.Length() ? info[index] : Napi::Value(env.Null());
        auto slot = MakeSlot(env, name, value);
        slots_[name] = slot;
        return slot;
    }

    // One-shot callback for methods whose SDK callback only carries a ClientResult.
    template <typename Invoke>
    Napi::Value InvokeResultCallback(const Napi::CallbackInfo& info, size_t callbackIndex, const char* name, Invoke invoke) {
        Function callback;
        if (!ReadFunctionArg(info, callbackIndex, callback)) return info.Env().Undefined();

        auto slot = MakeSlot(info.Env(), name, callback);

        invoke([slot](discordpp::ClientResult result) {
            slot->Send([result](Napi::Env env) { return ClientResultToJs(env, result); });
        });

        return info.Env().Undefined();
    }

    bool ReadTokenTypeArg(const Napi::CallbackInfo& info, size_t index, const char* name,
                          discordpp::AuthorizationTokenType& out) {
        std::string text;
        if (!ReadStringArg(info, index, name, text, true)) return false;

        if (!ParseEnum(String::New(info.Env(), text), kTokenTypes, out)) {
            TypeError::New(info.Env(), std::string("'") + name + "' must be 'user' or 'bearer'")
                .ThrowAsJavaScriptException();
            return false;
        }
        return true;
    }

    template <typename Invoke>
    Napi::Value InvokeTokenExchangeCallback(const Napi::CallbackInfo& info, size_t callbackIndex,
                                            const char* name, Invoke invoke) {
        Function callback;
        if (!ReadFunctionArg(info, callbackIndex, callback)) return info.Env().Undefined();

        auto slot = MakeSlot(info.Env(), name, callback);
        invoke([slot](discordpp::ClientResult result,
                      std::string accessToken,
                      std::string refreshToken,
                      discordpp::AuthorizationTokenType tokenType,
                      int32_t expiresIn,
                      std::string scopes) {
            slot->Send([result, accessToken, refreshToken, tokenType, expiresIn, scopes](Napi::Env env) {
                return TokenResultToJs(env, result, accessToken, refreshToken, tokenType, expiresIn, scopes);
            });
        });

        return info.Env().Undefined();
    }

    #pragma region lifecycle / status / logging

    Napi::Value SetApplicationId(const Napi::CallbackInfo& info) {
        uint64_t id = 0;
        if (!ReadIdArg(info, 0, "applicationId", id)) return info.Env().Undefined();
        client_->SetApplicationId(id);
        return info.Env().Undefined();
    }

    Napi::Value Connect(const Napi::CallbackInfo& info) {
        client_->Connect();
        return info.Env().Undefined();
    }

    Napi::Value Disconnect(const Napi::CallbackInfo& info) {
        if (client_) client_->Disconnect();
        return info.Env().Undefined();
    }

    Napi::Value Destroy(const Napi::CallbackInfo& info) {
        if (!client_) return info.Env().Undefined();

        for (auto& entry : slots_) {
            if (entry.second) entry.second->Release();
        }
        slots_.clear();

        try { client_->Disconnect(); } catch (...) { /* Ignore teardown errors. */ }
        client_.reset();
        return info.Env().Undefined();
    }

    Napi::Value GetStatus(const Napi::CallbackInfo& info) {
        return String::New(info.Env(), ClientStatusToString(client_->GetStatus()));
    }

    Napi::Value IsAuthenticated(const Napi::CallbackInfo& info) {
        return Boolean::New(info.Env(), client_->IsAuthenticated());
    }

    Napi::Value SetStatusChangedCallback(const Napi::CallbackInfo& info) {
        auto slot = SetEventSlot("statusChanged", info, 0);

        client_->SetStatusChangedCallback([slot](discordpp::Client::Status status,
                                                 discordpp::Client::Error error,
                                                 int32_t errorDetail) {
            slot->Send([status, error, errorDetail](Napi::Env env) {
                Object out = Object::New(env);
                out.Set("status", String::New(env, ClientStatusToString(status)));
                out.Set("error", String::New(env, ClientErrorToString(error)));
                out.Set("errorDetail", Number::New(env, errorDetail));
                return out;
            });
        });

        return info.Env().Undefined();
    }

    Napi::Value SetHttpRequestTimeout(const Napi::CallbackInfo& info) {
        int32_t timeout = 0;
        if (!ReadIntArg(info, 0, "timeoutInMilliseconds", timeout, 0)) return info.Env().Undefined();
        client_->SetHttpRequestTimeout(timeout);
        return info.Env().Undefined();
    }

    Napi::Value SetGameWindowPid(const Napi::CallbackInfo& info) {
        int32_t pid = 0;
        if (!ReadIntArg(info, 0, "pid", pid, 0)) return info.Env().Undefined();
        client_->SetGameWindowPid(pid);
        return info.Env().Undefined();
    }

    Napi::Value SetLogDir(const Napi::CallbackInfo& info) {
        std::string path;
        if (!ReadStringArg(info, 0, "path", path, true)) return info.Env().Undefined();

        discordpp::LoggingSeverity severity = discordpp::LoggingSeverity::Info;
        if (info.Length() > 1 && !info[1].IsUndefined() && !info[1].IsNull()) {
            ParseEnum(info[1], kLoggingSeverities, severity);
        }

        return Boolean::New(info.Env(), client_->SetLogDir(path, severity));
    }

    Napi::Value AddLogCallback(const Napi::CallbackInfo& info) {
        auto slot = SetEventSlot("log", info, 0);

        discordpp::LoggingSeverity severity = discordpp::LoggingSeverity::Info;
        if (info.Length() > 1 && !info[1].IsUndefined() && !info[1].IsNull()) {
            ParseEnum(info[1], kLoggingSeverities, severity);
        }

        client_->AddLogCallback(
            [slot](std::string message, discordpp::LoggingSeverity logSeverity) {
                slot->Send([message, logSeverity](Napi::Env env) {
                    Object out = Object::New(env);
                    out.Set("message", String::New(env, message));
                    out.Set("severity", String::New(env, EnumToString(logSeverity, kLoggingSeverities)));
                    return out;
                });
            },
            severity);

        return info.Env().Undefined();
    }

    Napi::Value IsDiscordAppInstalled(const Napi::CallbackInfo& info) {
        Function callback;
        if (!ReadFunctionArg(info, 0, callback)) return info.Env().Undefined();

        auto slot = MakeSlot(info.Env(), "isDiscordAppInstalled", callback);

        client_->IsDiscordAppInstalled([slot](bool installed) {
            slot->Send([installed](Napi::Env env) { return Boolean::New(env, installed); });
        });

        return info.Env().Undefined();
    }

    Napi::Value OpenConnectedGamesSettingsInDiscord(const Napi::CallbackInfo& info) {
        return InvokeResultCallback(info, 0, "openConnectedGamesSettings",
            [this](auto cb) { client_->OpenConnectedGamesSettingsInDiscord(cb); });
    }

    #pragma endregion
    #pragma region statics

    static Napi::Value GetVersionHash(const Napi::CallbackInfo& info) {
        return String::New(info.Env(), discordpp::Client::GetVersionHash());
    }

    static Napi::Value GetVersionMajor(const Napi::CallbackInfo& info) {
        return Number::New(info.Env(), discordpp::Client::GetVersionMajor());
    }

    static Napi::Value GetVersionMinor(const Napi::CallbackInfo& info) {
        return Number::New(info.Env(), discordpp::Client::GetVersionMinor());
    }

    static Napi::Value GetVersionPatch(const Napi::CallbackInfo& info) {
        return Number::New(info.Env(), discordpp::Client::GetVersionPatch());
    }

    static Napi::Value GetDefaultPresenceScopes(const Napi::CallbackInfo& info) {
        return String::New(info.Env(), discordpp::Client::GetDefaultPresenceScopes());
    }

    static Napi::Value GetDefaultCommunicationScopes(const Napi::CallbackInfo& info) {
        return String::New(info.Env(), discordpp::Client::GetDefaultCommunicationScopes());
    }

    static Napi::Value GetDefaultAudioDeviceId(const Napi::CallbackInfo& info) {
        return String::New(info.Env(), discordpp::Client::GetDefaultAudioDeviceId());
    }

    #pragma endregion
    #pragma region auth (OAuth2)

    Napi::Value CreateAuthorizationCodeVerifier(const Napi::CallbackInfo& info) {
        const discordpp::AuthorizationCodeVerifier verifier = client_->CreateAuthorizationCodeVerifier();
        const discordpp::AuthorizationCodeChallenge challenge = verifier.Challenge();

        Object out = Object::New(info.Env());
        out.Set("verifier", String::New(info.Env(), verifier.Verifier()));

        Object challengeOut = Object::New(info.Env());
        challengeOut.Set("method", String::New(info.Env(), EnumToString(challenge.Method(), kChallengeMethods)));
        challengeOut.Set("challenge", String::New(info.Env(), challenge.Challenge()));
        out.Set("challenge", challengeOut);

        return out;
    }

    Napi::Value Authorize(const Napi::CallbackInfo& info) {
        Object input;
        if (!ReadObjectArg(info, 0, "args", input)) return info.Env().Undefined();

        Function callback;
        if (!ReadFunctionArg(info, 1, callback)) return info.Env().Undefined();

        const discordpp::AuthorizationArgs args = ParseAuthorizationArgs(input);
        auto slot = MakeSlot(info.Env(), "authorize", callback);

        client_->Authorize(args, [slot](discordpp::ClientResult result,
                                        std::string code,
                                        std::string redirectUri) {
            slot->Send([result, code, redirectUri](Napi::Env env) {
                Object out = MergeResult(env, result);
                out.Set("code", String::New(env, code));
                out.Set("redirectUri", String::New(env, redirectUri));
                return out;
            });
        });

        return info.Env().Undefined();
    }

    Napi::Value AbortAuthorize(const Napi::CallbackInfo& info) {
        client_->AbortAuthorize();
        return info.Env().Undefined();
    }

    Napi::Value GetToken(const Napi::CallbackInfo& info) {
        uint64_t applicationId = 0;
        if (!ReadIdArg(info, 0, "applicationId", applicationId)) return info.Env().Undefined();

        std::string code;
        if (!ReadStringArg(info, 1, "code", code, true)) return info.Env().Undefined();

        std::string codeVerifier;
        if (!ReadStringArg(info, 2, "codeVerifier", codeVerifier, true)) return info.Env().Undefined();

        std::string redirectUri;
        if (!ReadStringArg(info, 3, "redirectUri", redirectUri, true)) return info.Env().Undefined();

        return InvokeTokenExchangeCallback(info, 4, "getToken",
            [this, applicationId, code, codeVerifier, redirectUri](auto cb) {
                client_->GetToken(applicationId, code, codeVerifier, redirectUri, cb);
            });
    }

    Napi::Value GetTokenFromDevice(const Napi::CallbackInfo& info) {
        Object input;
        if (!ReadObjectArg(info, 0, "args", input)) return info.Env().Undefined();

        const discordpp::DeviceAuthorizationArgs args = ParseDeviceAuthorizationArgs(input);

        return InvokeTokenExchangeCallback(info, 1, "getTokenFromDevice",
            [this, args](auto cb) { client_->GetTokenFromDevice(args, cb); });
    }

    Napi::Value AbortGetTokenFromDevice(const Napi::CallbackInfo& info) {
        client_->AbortGetTokenFromDevice();
        return info.Env().Undefined();
    }

    Napi::Value OpenAuthorizeDeviceScreen(const Napi::CallbackInfo& info) {
        uint64_t clientId = 0;
        if (!ReadIdArg(info, 0, "clientId", clientId)) return info.Env().Undefined();

        std::string userCode;
        if (!ReadStringArg(info, 1, "userCode", userCode, true)) return info.Env().Undefined();

        client_->OpenAuthorizeDeviceScreen(clientId, userCode);
        return info.Env().Undefined();
    }

    Napi::Value CloseAuthorizeDeviceScreen(const Napi::CallbackInfo& info) {
        client_->CloseAuthorizeDeviceScreen();
        return info.Env().Undefined();
    }

    Napi::Value UpdateToken(const Napi::CallbackInfo& info) {
        discordpp::AuthorizationTokenType tokenType = discordpp::AuthorizationTokenType::User;
        if (!ReadTokenTypeArg(info, 0, "tokenType", tokenType)) return info.Env().Undefined();

        std::string token;
        if (!ReadStringArg(info, 1, "token", token, true)) return info.Env().Undefined();

        return InvokeResultCallback(info, 2, "updateToken",
            [this, tokenType, token](auto cb) { client_->UpdateToken(tokenType, token, cb); });
    }

    Napi::Value RefreshToken(const Napi::CallbackInfo& info) {
        uint64_t applicationId = 0;
        if (!ReadIdArg(info, 0, "applicationId", applicationId)) return info.Env().Undefined();

        std::string refreshToken;
        if (!ReadStringArg(info, 1, "refreshToken", refreshToken, true)) return info.Env().Undefined();

        return InvokeTokenExchangeCallback(info, 2, "refreshToken",
            [this, applicationId, refreshToken](auto cb) {
                client_->RefreshToken(applicationId, refreshToken, cb);
            });
    }

    Napi::Value RevokeToken(const Napi::CallbackInfo& info) {
        uint64_t applicationId = 0;
        if (!ReadIdArg(info, 0, "applicationId", applicationId)) return info.Env().Undefined();

        std::string token;
        if (!ReadStringArg(info, 1, "token", token, true)) return info.Env().Undefined();

        return InvokeResultCallback(info, 2, "revokeToken",
            [this, applicationId, token](auto cb) { client_->RevokeToken(applicationId, token, cb); });
    }

    Napi::Value ExchangeChildToken(const Napi::CallbackInfo& info) {
        std::string parentApplicationToken;
        if (!ReadStringArg(info, 0, "parentApplicationToken", parentApplicationToken, true)) {
            return info.Env().Undefined();
        }

        uint64_t childApplicationId = 0;
        if (!ReadIdArg(info, 1, "childApplicationId", childApplicationId)) return info.Env().Undefined();

        Function callback;
        if (!ReadFunctionArg(info, 2, callback)) return info.Env().Undefined();

        auto slot = MakeSlot(info.Env(), "exchangeChildToken", callback);
        client_->ExchangeChildToken(parentApplicationToken, childApplicationId,
            [slot](discordpp::ClientResult result,
                   std::string accessToken,
                   discordpp::AuthorizationTokenType tokenType,
                   int32_t expiresIn,
                   std::string scopes) {
                slot->Send([result, accessToken, tokenType, expiresIn, scopes](Napi::Env env) {
                    return TokenResultToJs(env, result, accessToken, std::string(),
                                           tokenType, expiresIn, scopes);
                });
            });

        return info.Env().Undefined();
    }

    Napi::Value FetchCurrentUser(const Napi::CallbackInfo& info) {
        discordpp::AuthorizationTokenType tokenType = discordpp::AuthorizationTokenType::User;
        if (!ReadTokenTypeArg(info, 0, "tokenType", tokenType)) return info.Env().Undefined();

        std::string token;
        if (!ReadStringArg(info, 1, "token", token, true)) return info.Env().Undefined();

        Function callback;
        if (!ReadFunctionArg(info, 2, callback)) return info.Env().Undefined();

        auto slot = MakeSlot(info.Env(), "fetchCurrentUser", callback);
        client_->FetchCurrentUser(tokenType, token,
            [slot](discordpp::ClientResult result, uint64_t id, std::string name) {
                slot->Send([result, id, name](Napi::Env env) {
                    Object out = MergeResult(env, result);
                    out.Set("id", IdToJs(env, id));
                    out.Set("name", String::New(env, name));
                    return out;
                });
            });

        return info.Env().Undefined();
    }

    Napi::Value RegisterAuthorizeRequestCallback(const Napi::CallbackInfo& info) {
        auto slot = SetEventSlot("authorizeRequest", info, 0);

        client_->RegisterAuthorizeRequestCallback([slot]() {
            slot->Send([](Napi::Env env) { return env.Undefined(); });
        });

        return info.Env().Undefined();
    }

    Napi::Value RemoveAuthorizeRequestCallback(const Napi::CallbackInfo& info) {
        client_->RemoveAuthorizeRequestCallback();
        auto it = slots_.find("authorizeRequest");
        if (it != slots_.end()) {
            if (it->second) it->second->Release();
            slots_.erase(it);
        }
        return info.Env().Undefined();
    }

    Napi::Value SetAuthorizeDeviceScreenClosedCallback(const Napi::CallbackInfo& info) {
        auto slot = SetEventSlot("authorizeDeviceScreenClosed", info, 0);

        client_->SetAuthorizeDeviceScreenClosedCallback([slot]() {
            slot->Send([](Napi::Env env) { return env.Undefined(); });
        });

        return info.Env().Undefined();
    }

    Napi::Value SetTokenExpirationCallback(const Napi::CallbackInfo& info) {
        auto slot = SetEventSlot("tokenExpiration", info, 0);

        client_->SetTokenExpirationCallback([slot]() {
            slot->Send([](Napi::Env env) { return env.Undefined(); });
        });

        return info.Env().Undefined();
    }

    #pragma endregion
    #pragma region presence

    Napi::Value UpdateRichPresence(const Napi::CallbackInfo& info) {
        Object input;
        if (!ReadObjectArg(info, 0, "activity", input)) return info.Env().Undefined();

        discordpp::Activity activity = ParseActivity(input);

        return InvokeResultCallback(info, 1, "updateRichPresence",
            [this, activity](auto cb) { client_->UpdateRichPresence(activity, cb); });
    }

    Napi::Value ClearRichPresence(const Napi::CallbackInfo& info) {
        client_->ClearRichPresence();
        return info.Env().Undefined();
    }

    Napi::Value UpdateStatus(const Napi::CallbackInfo& info) {
        discordpp::StatusType status = discordpp::StatusType::Online;

        if (info.Length() > 0 && !info[0].IsUndefined() && !info[0].IsNull()) {
            if (!ParseEnum(info[0], kStatusTypes, status)) {
                TypeError::New(info.Env(), "'status' must be a status name or number").ThrowAsJavaScriptException();
                return info.Env().Undefined();
            }
        }

        return InvokeResultCallback(info, 1, "updateStatus",
            [this, status](auto cb) { client_->SetOnlineStatus(status, cb); });
    }

    #pragma endregion
    #pragma region invites (Game SDK parity)

    Napi::Value SendActivityInvite(const Napi::CallbackInfo& info) {
        uint64_t userId = 0;
        if (!ReadIdArg(info, 0, "userId", userId)) return info.Env().Undefined();

        std::string content;
        if (!ReadStringArg(info, 1, "content", content, false)) return info.Env().Undefined();

        return InvokeResultCallback(info, 2, "sendActivityInvite",
            [this, userId, content](auto cb) { client_->SendActivityInvite(userId, content, cb); });
    }

    Napi::Value SendActivityJoinRequest(const Napi::CallbackInfo& info) {
        uint64_t userId = 0;
        if (!ReadIdArg(info, 0, "userId", userId)) return info.Env().Undefined();

        return InvokeResultCallback(info, 1, "sendActivityJoinRequest",
            [this, userId](auto cb) { client_->SendActivityJoinRequest(userId, cb); });
    }

    Napi::Value SendActivityJoinRequestReply(const Napi::CallbackInfo& info) {
        Object input;
        if (!ReadObjectArg(info, 0, "invite", input)) return info.Env().Undefined();

        discordpp::ActivityInvite invite = ParseActivityInvite(input);

        return InvokeResultCallback(info, 1, "sendActivityJoinRequestReply",
            [this, invite](auto cb) { client_->SendActivityJoinRequestReply(invite, cb); });
    }

    Napi::Value AcceptActivityInvite(const Napi::CallbackInfo& info) {
        Object input;
        if (!ReadObjectArg(info, 0, "invite", input)) return info.Env().Undefined();

        Function callback;
        if (!ReadFunctionArg(info, 1, callback)) return info.Env().Undefined();

        discordpp::ActivityInvite invite = ParseActivityInvite(input);
        auto slot = MakeSlot(info.Env(), "acceptActivityInvite", callback);

        client_->AcceptActivityInvite(invite, [slot](discordpp::ClientResult result, std::string joinSecret) {
            slot->Send([result, joinSecret](Napi::Env env) {
                Object out = MergeResult(env, result);
                out.Set("joinSecret", String::New(env, joinSecret));
                return out;
            });
        });

        return info.Env().Undefined();
    }

    Napi::Value RegisterLaunchCommand(const Napi::CallbackInfo& info) {
        uint64_t applicationId = 0;
        if (!ReadIdArg(info, 0, "applicationId", applicationId)) return info.Env().Undefined();

        std::string command;
        if (!ReadStringArg(info, 1, "command", command, true)) return info.Env().Undefined();

        return Boolean::New(info.Env(), client_->RegisterLaunchCommand(applicationId, command));
    }

    Napi::Value RegisterLaunchSteamApplication(const Napi::CallbackInfo& info) {
        uint64_t applicationId = 0;
        if (!ReadIdArg(info, 0, "applicationId", applicationId)) return info.Env().Undefined();

        int32_t steamAppId = 0;
        if (!ReadIntArg(info, 1, "steamAppId", steamAppId, 0)) return info.Env().Undefined();

        return Boolean::New(info.Env(),
            client_->RegisterLaunchSteamApplication(applicationId, static_cast<uint32_t>(steamAppId)));
    }

    Napi::Value SetActivityInviteCreatedCallback(const Napi::CallbackInfo& info) {
        auto slot = SetEventSlot("activityInviteCreated", info, 0);

        client_->SetActivityInviteCreatedCallback([slot](discordpp::ActivityInvite invite) {
            slot->Send([invite](Napi::Env env) { return ActivityInviteToJs(env, invite); });
        });

        return info.Env().Undefined();
    }

    Napi::Value SetActivityInviteUpdatedCallback(const Napi::CallbackInfo& info) {
        auto slot = SetEventSlot("activityInviteUpdated", info, 0);

        client_->SetActivityInviteUpdatedCallback([slot](discordpp::ActivityInvite invite) {
            slot->Send([invite](Napi::Env env) { return ActivityInviteToJs(env, invite); });
        });

        return info.Env().Undefined();
    }

    Napi::Value SetActivityJoinCallback(const Napi::CallbackInfo& info) {
        auto slot = SetEventSlot("activityJoin", info, 0);

        client_->SetActivityJoinCallback([slot](std::string joinSecret) {
            slot->Send([joinSecret](Napi::Env env) {
                Object out = Object::New(env);
                out.Set("joinSecret", String::New(env, joinSecret));
                return out;
            });
        });

        return info.Env().Undefined();
    }

    Napi::Value SetActivityJoinWithApplicationCallback(const Napi::CallbackInfo& info) {
        auto slot = SetEventSlot("activityJoinWithApplication", info, 0);

        client_->SetActivityJoinWithApplicationCallback([slot](uint64_t applicationId, std::string joinSecret) {
            slot->Send([applicationId, joinSecret](Napi::Env env) {
                Object out = Object::New(env);
                out.Set("applicationId", IdToJs(env, applicationId));
                out.Set("joinSecret", String::New(env, joinSecret));
                return out;
            });
        });

        return info.Env().Undefined();
    }

    #pragma endregion
    #pragma region lobbies

    template <typename Register>
    Napi::Value SetLobbyIdEvent(const Napi::CallbackInfo& info, const char* name, Register reg) {
        auto slot = SetEventSlot(name, info, 0);
        reg([slot](uint64_t lobbyId) {
            slot->Send([lobbyId](Napi::Env env) {
                Object out = Object::New(env);
                out.Set("lobbyId", IdToJs(env, lobbyId));
                return out;
            });
        });
        return info.Env().Undefined();
    }

    template <typename Register>
    Napi::Value SetLobbyMemberEvent(const Napi::CallbackInfo& info, const char* name, Register reg) {
        auto slot = SetEventSlot(name, info, 0);
        reg([slot](uint64_t lobbyId, uint64_t memberId) {
            slot->Send([lobbyId, memberId](Napi::Env env) {
                Object out = Object::New(env);
                out.Set("lobbyId", IdToJs(env, lobbyId));
                out.Set("memberId", IdToJs(env, memberId));
                return out;
            });
        });
        return info.Env().Undefined();
    }

    Napi::Value CreateOrJoinLobby(const Napi::CallbackInfo& info) {
        std::string secret;
        if (!ReadStringArg(info, 0, "secret", secret, true)) return info.Env().Undefined();

        Function callback;
        if (!ReadFunctionArg(info, 1, callback)) return info.Env().Undefined();

        auto slot = MakeSlot(info.Env(), "createOrJoinLobby", callback);

        client_->CreateOrJoinLobby(secret, [slot](discordpp::ClientResult result, uint64_t lobbyId) {
            slot->Send([result, lobbyId](Napi::Env env) {
                Object out = MergeResult(env, result);
                out.Set("lobbyId", IdToJs(env, lobbyId));
                return out;
            });
        });

        return info.Env().Undefined();
    }

    Napi::Value CreateOrJoinLobbyWithMetadata(const Napi::CallbackInfo& info) {
        std::string secret;
        if (!ReadStringArg(info, 0, "secret", secret, true)) return info.Env().Undefined();

        Object lobbyMetadata;
        if (!ReadObjectArg(info, 1, "lobbyMetadata", lobbyMetadata)) return info.Env().Undefined();

        Object memberMetadata;
        if (!ReadObjectArg(info, 2, "memberMetadata", memberMetadata)) return info.Env().Undefined();

        Function callback;
        if (!ReadFunctionArg(info, 3, callback)) return info.Env().Undefined();

        const auto parsedLobbyMetadata = ParseMetadata(lobbyMetadata);
        const auto parsedMemberMetadata = ParseMetadata(memberMetadata);
        auto slot = MakeSlot(info.Env(), "createOrJoinLobbyWithMetadata", callback);

        client_->CreateOrJoinLobbyWithMetadata(
            secret, parsedLobbyMetadata, parsedMemberMetadata,
            [slot](discordpp::ClientResult result, uint64_t lobbyId) {
                slot->Send([result, lobbyId](Napi::Env env) {
                    Object out = MergeResult(env, result);
                    out.Set("lobbyId", IdToJs(env, lobbyId));
                    return out;
                });
            });

        return info.Env().Undefined();
    }

    Napi::Value LeaveLobby(const Napi::CallbackInfo& info) {
        uint64_t lobbyId = 0;
        if (!ReadIdArg(info, 0, "lobbyId", lobbyId)) return info.Env().Undefined();

        return InvokeResultCallback(info, 1, "leaveLobby",
            [this, lobbyId](auto cb) { client_->LeaveLobby(lobbyId, cb); });
    }

    Napi::Value GetLobbyHandle(const Napi::CallbackInfo& info) {
        uint64_t lobbyId = 0;
        if (!ReadIdArg(info, 0, "lobbyId", lobbyId)) return info.Env().Undefined();

        if (auto lobby = client_->GetLobbyHandle(lobbyId)) return LobbyToJs(info.Env(), *lobby);
        return info.Env().Null();
    }

    Napi::Value GetLobbyIds(const Napi::CallbackInfo& info) {
        return IdArrayToJs(info.Env(), client_->GetLobbyIds());
    }

    Napi::Value LinkChannelToLobby(const Napi::CallbackInfo& info) {
        uint64_t lobbyId = 0;
        if (!ReadIdArg(info, 0, "lobbyId", lobbyId)) return info.Env().Undefined();

        uint64_t channelId = 0;
        if (!ReadIdArg(info, 1, "channelId", channelId)) return info.Env().Undefined();

        return InvokeResultCallback(info, 2, "linkChannelToLobby",
            [this, lobbyId, channelId](auto cb) { client_->LinkChannelToLobby(lobbyId, channelId, cb); });
    }

    Napi::Value UnlinkChannelFromLobby(const Napi::CallbackInfo& info) {
        uint64_t lobbyId = 0;
        if (!ReadIdArg(info, 0, "lobbyId", lobbyId)) return info.Env().Undefined();

        return InvokeResultCallback(info, 1, "unlinkChannelFromLobby",
            [this, lobbyId](auto cb) { client_->UnlinkChannelFromLobby(lobbyId, cb); });
    }

    Napi::Value GetGuildChannels(const Napi::CallbackInfo& info) {
        uint64_t guildId = 0;
        if (!ReadIdArg(info, 0, "guildId", guildId)) return info.Env().Undefined();

        Function callback;
        if (!ReadFunctionArg(info, 1, callback)) return info.Env().Undefined();

        auto slot = MakeSlot(info.Env(), "getGuildChannels", callback);

        client_->GetGuildChannels(guildId,
            [slot](discordpp::ClientResult result, std::vector<discordpp::GuildChannel> channels) {
                slot->Send([result, channels](Napi::Env env) {
                    Object out = MergeResult(env, result);
                    out.Set("channels", ToArray(env, channels,
                        [](Napi::Env inner, const discordpp::GuildChannel& channel) {
                            return GuildChannelToJs(inner, channel);
                        }));
                    return out;
                });
            });

        return info.Env().Undefined();
    }

    Napi::Value GetUserGuilds(const Napi::CallbackInfo& info) {
        Function callback;
        if (!ReadFunctionArg(info, 0, callback)) return info.Env().Undefined();

        auto slot = MakeSlot(info.Env(), "getUserGuilds", callback);

        client_->GetUserGuilds([slot](discordpp::ClientResult result,
                                      std::vector<discordpp::GuildMinimal> guilds) {
            slot->Send([result, guilds](Napi::Env env) {
                Object out = MergeResult(env, result);
                out.Set("guilds", ToArray(env, guilds,
                    [](Napi::Env inner, const discordpp::GuildMinimal& guild) {
                        return GuildMinimalToJs(inner, guild);
                    }));
                return out;
            });
        });

        return info.Env().Undefined();
    }

    Napi::Value JoinLinkedLobbyGuild(const Napi::CallbackInfo& info) {
        uint64_t lobbyId = 0;
        if (!ReadIdArg(info, 0, "lobbyId", lobbyId)) return info.Env().Undefined();

        Function callback;
        if (!ReadFunctionArg(info, 1, callback)) return info.Env().Undefined();

        auto slot = MakeSlot(info.Env(), "joinLinkedLobbyGuild", callback);

        client_->JoinLinkedLobbyGuild(lobbyId, []() {},
            [slot](discordpp::ClientResult result, std::string inviteUrl) {
                slot->Send([result, inviteUrl](Napi::Env env) {
                    Object out = MergeResult(env, result);
                    out.Set("inviteUrl", String::New(env, inviteUrl));
                    return out;
                });
            });

        return info.Env().Undefined();
    }

    Napi::Value SetLobbyCreatedCallback(const Napi::CallbackInfo& info) {
        return SetLobbyIdEvent(info, "lobbyCreated",
            [this](auto cb) { client_->SetLobbyCreatedCallback(cb); });
    }

    Napi::Value SetLobbyDeletedCallback(const Napi::CallbackInfo& info) {
        return SetLobbyIdEvent(info, "lobbyDeleted",
            [this](auto cb) { client_->SetLobbyDeletedCallback(cb); });
    }

    Napi::Value SetLobbyUpdatedCallback(const Napi::CallbackInfo& info) {
        return SetLobbyIdEvent(info, "lobbyUpdated",
            [this](auto cb) { client_->SetLobbyUpdatedCallback(cb); });
    }

    Napi::Value SetLobbyMemberAddedCallback(const Napi::CallbackInfo& info) {
        return SetLobbyMemberEvent(info, "lobbyMemberAdded",
            [this](auto cb) { client_->SetLobbyMemberAddedCallback(cb); });
    }

    Napi::Value SetLobbyMemberRemovedCallback(const Napi::CallbackInfo& info) {
        return SetLobbyMemberEvent(info, "lobbyMemberRemoved",
            [this](auto cb) { client_->SetLobbyMemberRemovedCallback(cb); });
    }

    Napi::Value SetLobbyMemberUpdatedCallback(const Napi::CallbackInfo& info) {
        return SetLobbyMemberEvent(info, "lobbyMemberUpdated",
            [this](auto cb) { client_->SetLobbyMemberUpdatedCallback(cb); });
    }

    #pragma endregion
    #pragma region messaging 

    template <typename Invoke>
    Napi::Value InvokeSendMessageCallback(const Napi::CallbackInfo& info, size_t callbackIndex,
                                          const char* name, Invoke invoke) {
        Function callback;
        if (!ReadFunctionArg(info, callbackIndex, callback)) return info.Env().Undefined();

        auto slot = MakeSlot(info.Env(), name, callback);
        invoke([slot](discordpp::ClientResult result, uint64_t messageId) {
            slot->Send([result, messageId](Napi::Env env) {
                Object out = MergeResult(env, result);
                out.Set("messageId", IdToJs(env, messageId));
                return out;
            });
        });

        return info.Env().Undefined();
    }

    template <typename Invoke>
    Napi::Value InvokeMessagesCallback(const Napi::CallbackInfo& info, size_t callbackIndex,
                                       const char* name, Invoke invoke) {
        Function callback;
        if (!ReadFunctionArg(info, callbackIndex, callback)) return info.Env().Undefined();

        auto slot = MakeSlot(info.Env(), name, callback);
        invoke([slot](discordpp::ClientResult result,
                      std::vector<discordpp::MessageHandle> messages) {
            slot->Send([result, messages](Napi::Env env) {
                Object out = MergeResult(env, result);
                out.Set("messages", ToArray(env, messages,
                    [](Napi::Env inner, const discordpp::MessageHandle& message) {
                        return MessageToJs(inner, message);
                    }));
                return out;
            });
        });

        return info.Env().Undefined();
    }

    Napi::Value GetChannelHandle(const Napi::CallbackInfo& info) {
        uint64_t channelId = 0;
        if (!ReadIdArg(info, 0, "channelId", channelId)) return info.Env().Undefined();

        if (auto channel = client_->GetChannelHandle(channelId)) {
            return ChannelHandleToJs(info.Env(), *channel);
        }
        return info.Env().Null();
    }

    Napi::Value GetMessageHandle(const Napi::CallbackInfo& info) {
        uint64_t messageId = 0;
        if (!ReadIdArg(info, 0, "messageId", messageId)) return info.Env().Undefined();

        if (auto message = client_->GetMessageHandle(messageId)) {
            return MessageToJs(info.Env(), *message);
        }
        return info.Env().Null();
    }

    Napi::Value SendUserMessage(const Napi::CallbackInfo& info) {
        uint64_t recipientId = 0;
        if (!ReadIdArg(info, 0, "recipientId", recipientId)) return info.Env().Undefined();

        std::string content;
        if (!ReadStringArg(info, 1, "content", content, true)) return info.Env().Undefined();

        return InvokeSendMessageCallback(info, 2, "sendUserMessage",
            [this, recipientId, content](auto cb) {
                client_->SendUserMessage(recipientId, content, cb);
            });
    }

    Napi::Value SendUserMessageWithMetadata(const Napi::CallbackInfo& info) {
        uint64_t recipientId = 0;
        if (!ReadIdArg(info, 0, "recipientId", recipientId)) return info.Env().Undefined();

        std::string content;
        if (!ReadStringArg(info, 1, "content", content, true)) return info.Env().Undefined();

        Object metadata;
        if (!ReadObjectArg(info, 2, "metadata", metadata)) return info.Env().Undefined();

        const auto parsedMetadata = ParseMetadata(metadata);

        return InvokeSendMessageCallback(info, 3, "sendUserMessageWithMetadata",
            [this, recipientId, content, parsedMetadata](auto cb) {
                client_->SendUserMessageWithMetadata(recipientId, content, parsedMetadata, cb);
            });
    }

    Napi::Value SendLobbyMessage(const Napi::CallbackInfo& info) {
        uint64_t lobbyId = 0;
        if (!ReadIdArg(info, 0, "lobbyId", lobbyId)) return info.Env().Undefined();

        std::string content;
        if (!ReadStringArg(info, 1, "content", content, true)) return info.Env().Undefined();

        return InvokeSendMessageCallback(info, 2, "sendLobbyMessage",
            [this, lobbyId, content](auto cb) {
                client_->SendLobbyMessage(lobbyId, content, cb);
            });
    }

    Napi::Value SendLobbyMessageWithMetadata(const Napi::CallbackInfo& info) {
        uint64_t lobbyId = 0;
        if (!ReadIdArg(info, 0, "lobbyId", lobbyId)) return info.Env().Undefined();

        std::string content;
        if (!ReadStringArg(info, 1, "content", content, true)) return info.Env().Undefined();

        Object metadata;
        if (!ReadObjectArg(info, 2, "metadata", metadata)) return info.Env().Undefined();

        const auto parsedMetadata = ParseMetadata(metadata);

        return InvokeSendMessageCallback(info, 3, "sendLobbyMessageWithMetadata",
            [this, lobbyId, content, parsedMetadata](auto cb) {
                client_->SendLobbyMessageWithMetadata(lobbyId, content, parsedMetadata, cb);
            });
    }

    Napi::Value GetUserMessagesWithLimit(const Napi::CallbackInfo& info) {
        uint64_t recipientId = 0;
        if (!ReadIdArg(info, 0, "recipientId", recipientId)) return info.Env().Undefined();

        int32_t limit = 0;
        if (!ReadIntArg(info, 1, "limit", limit, 0)) return info.Env().Undefined();

        return InvokeMessagesCallback(info, 2, "getUserMessagesWithLimit",
            [this, recipientId, limit](auto cb) {
                client_->GetUserMessagesWithLimit(recipientId, limit, cb);
            });
    }

    Napi::Value GetLobbyMessagesWithLimit(const Napi::CallbackInfo& info) {
        uint64_t lobbyId = 0;
        if (!ReadIdArg(info, 0, "lobbyId", lobbyId)) return info.Env().Undefined();

        int32_t limit = 0;
        if (!ReadIntArg(info, 1, "limit", limit, 0)) return info.Env().Undefined();

        return InvokeMessagesCallback(info, 2, "getLobbyMessagesWithLimit",
            [this, lobbyId, limit](auto cb) {
                client_->GetLobbyMessagesWithLimit(lobbyId, limit, cb);
            });
    }

    Napi::Value GetUserMessageSummaries(const Napi::CallbackInfo& info) {
        Function callback;
        if (!ReadFunctionArg(info, 0, callback)) return info.Env().Undefined();

        auto slot = MakeSlot(info.Env(), "getUserMessageSummaries", callback);
        client_->GetUserMessageSummaries(
            [slot](discordpp::ClientResult result,
                   std::vector<discordpp::UserMessageSummary> summaries) {
                slot->Send([result, summaries](Napi::Env env) {
                    Object out = MergeResult(env, result);
                    out.Set("summaries", ToArray(env, summaries,
                        [](Napi::Env inner, const discordpp::UserMessageSummary& summary) {
                            return UserMessageSummaryToJs(inner, summary);
                        }));
                    return out;
                });
            });

        return info.Env().Undefined();
    }

    Napi::Value EditUserMessage(const Napi::CallbackInfo& info) {
        uint64_t recipientId = 0;
        if (!ReadIdArg(info, 0, "recipientId", recipientId)) return info.Env().Undefined();

        uint64_t messageId = 0;
        if (!ReadIdArg(info, 1, "messageId", messageId)) return info.Env().Undefined();

        std::string content;
        if (!ReadStringArg(info, 2, "content", content, true)) return info.Env().Undefined();

        return InvokeResultCallback(info, 3, "editUserMessage",
            [this, recipientId, messageId, content](auto cb) {
                client_->EditUserMessage(recipientId, messageId, content, cb);
            });
    }

    Napi::Value DeleteUserMessage(const Napi::CallbackInfo& info) {
        uint64_t recipientId = 0;
        if (!ReadIdArg(info, 0, "recipientId", recipientId)) return info.Env().Undefined();

        uint64_t messageId = 0;
        if (!ReadIdArg(info, 1, "messageId", messageId)) return info.Env().Undefined();

        return InvokeResultCallback(info, 2, "deleteUserMessage",
            [this, recipientId, messageId](auto cb) {
                client_->DeleteUserMessage(recipientId, messageId, cb);
            });
    }

    Napi::Value CanOpenMessageInDiscord(const Napi::CallbackInfo& info) {
        uint64_t messageId = 0;
        if (!ReadIdArg(info, 0, "messageId", messageId)) return info.Env().Undefined();

        return Boolean::New(info.Env(), client_->CanOpenMessageInDiscord(messageId));
    }

    Napi::Value OpenMessageInDiscord(const Napi::CallbackInfo& info) {
        uint64_t messageId = 0;
        if (!ReadIdArg(info, 0, "messageId", messageId)) return info.Env().Undefined();

        return InvokeResultCallback(info, 1, "openMessageInDiscord",
            [this, messageId](auto cb) {
                client_->OpenMessageInDiscord(messageId, []() {}, cb);
            });
    }

    Napi::Value SetShowingChat(const Napi::CallbackInfo& info) {
        bool showing = false;
        if (!ReadBoolArg(info, 0, "showingChat", showing, false)) return info.Env().Undefined();

        client_->SetShowingChat(showing);
        return info.Env().Undefined();
    }

    Napi::Value SetMessageCreatedCallback(const Napi::CallbackInfo& info) {
        auto slot = SetEventSlot("messageCreated", info, 0);

        client_->SetMessageCreatedCallback([slot](uint64_t messageId) {
            slot->Send([messageId](Napi::Env env) {
                Object out = Object::New(env);
                out.Set("messageId", IdToJs(env, messageId));
                return out;
            });
        });

        return info.Env().Undefined();
    }

    Napi::Value SetMessageDeletedCallback(const Napi::CallbackInfo& info) {
        auto slot = SetEventSlot("messageDeleted", info, 0);

        client_->SetMessageDeletedCallback([slot](uint64_t messageId, uint64_t channelId) {
            slot->Send([messageId, channelId](Napi::Env env) {
                Object out = Object::New(env);
                out.Set("messageId", IdToJs(env, messageId));
                out.Set("channelId", IdToJs(env, channelId));
                return out;
            });
        });

        return info.Env().Undefined();
    }

    Napi::Value SetMessageUpdatedCallback(const Napi::CallbackInfo& info) {
        auto slot = SetEventSlot("messageUpdated", info, 0);

        client_->SetMessageUpdatedCallback([slot](uint64_t messageId) {
            slot->Send([messageId](Napi::Env env) {
                Object out = Object::New(env);
                out.Set("messageId", IdToJs(env, messageId));
                return out;
            });
        });

        return info.Env().Undefined();
    }

    #pragma endregion
    #pragma region friends / relationships

    template <typename Invoke>
    Napi::Value InvokeUserRelationshipMethod(const Napi::CallbackInfo& info, size_t callbackIndex, const char* name, Invoke invoke) {
        uint64_t userId = 0;
        if (!ReadIdArg(info, 0, "userId", userId)) return info.Env().Undefined();

        Function callback;
        if (!ReadFunctionArg(info, callbackIndex, callback)) return info.Env().Undefined();

        auto slot = MakeSlot(info.Env(), name, callback);

        invoke(userId, [slot](discordpp::ClientResult result) {
            slot->Send([result](Napi::Env env) { return ClientResultToJs(env, result); });
        });

        return info.Env().Undefined();
    }

    Napi::Value GetCurrentUser(const Napi::CallbackInfo& info) {
        Napi::Env env = info.Env();
        if (auto user = client_->GetCurrentUserV2()) return UserToJs(env, *user);
        return env.Null();
    }

    Napi::Value GetUser(const Napi::CallbackInfo& info) {
        uint64_t userId = 0;
        if (!ReadIdArg(info, 0, "userId", userId)) return info.Env().Undefined();

        if (auto user = client_->GetUser(userId)) return UserToJs(info.Env(), *user);
        return info.Env().Null();
    }

    Napi::Value GetRelationships(const Napi::CallbackInfo& info) {
        const std::vector<discordpp::RelationshipHandle> relationships = client_->GetRelationships();

        return ToArray(info.Env(), relationships,
            [](Napi::Env env, const discordpp::RelationshipHandle& relationship) {
                return RelationshipToJs(env, relationship);
            });
    }

    Napi::Value GetRelationshipsByGroup(const Napi::CallbackInfo& info) {
        discordpp::RelationshipGroupType group = discordpp::RelationshipGroupType::OnlinePlayingGame;

        if (info.Length() > 0 && !info[0].IsUndefined() && !info[0].IsNull()) {
            if (!ParseEnum(info[0], kRelationshipGroups, group)) {
                TypeError::New(info.Env(), "'group' must be a relationship group name").ThrowAsJavaScriptException();
                return info.Env().Undefined();
            }
        }

        const std::vector<discordpp::RelationshipHandle> relationships =
            client_->GetRelationshipsByGroup(group);

        return ToArray(info.Env(), relationships,
            [](Napi::Env env, const discordpp::RelationshipHandle& relationship) {
                return RelationshipToJs(env, relationship);
            });
    }

    Napi::Value GetRelationshipHandle(const Napi::CallbackInfo& info) {
        uint64_t userId = 0;
        if (!ReadIdArg(info, 0, "userId", userId)) return info.Env().Undefined();

        return RelationshipToJs(info.Env(), client_->GetRelationshipHandle(userId));
    }

    Napi::Value SearchFriendsByUsername(const Napi::CallbackInfo& info) {
        std::string query;
        if (!ReadStringArg(info, 0, "query", query, true)) return info.Env().Undefined();

        const std::vector<discordpp::UserHandle> users = client_->SearchFriendsByUsername(query);

        return ToArray(info.Env(), users, [](Napi::Env env, const discordpp::UserHandle& user) {
            return UserToJs(env, user);
        });
    }

    Napi::Value SendDiscordFriendRequest(const Napi::CallbackInfo& info) {
        std::string username;
        if (!ReadStringArg(info, 0, "username", username, true)) return info.Env().Undefined();

        return InvokeResultCallback(info, 1, "sendDiscordFriendRequest",
            [this, username](auto cb) { client_->SendDiscordFriendRequest(username, cb); });
    }

    Napi::Value SendDiscordFriendRequestById(const Napi::CallbackInfo& info) {
        return InvokeUserRelationshipMethod(info, 1, "sendDiscordFriendRequestById",
            [this](uint64_t userId, auto cb) { client_->SendDiscordFriendRequestById(userId, cb); });
    }

    Napi::Value SendGameFriendRequest(const Napi::CallbackInfo& info) {
        std::string username;
        if (!ReadStringArg(info, 0, "username", username, true)) return info.Env().Undefined();

        return InvokeResultCallback(info, 1, "sendGameFriendRequest",
            [this, username](auto cb) { client_->SendGameFriendRequest(username, cb); });
    }

    Napi::Value SendGameFriendRequestById(const Napi::CallbackInfo& info) {
        return InvokeUserRelationshipMethod(info, 1, "sendGameFriendRequestById",
            [this](uint64_t userId, auto cb) { client_->SendGameFriendRequestById(userId, cb); });
    }

    Napi::Value AcceptDiscordFriendRequest(const Napi::CallbackInfo& info) {
        return InvokeUserRelationshipMethod(info, 1, "acceptDiscordFriendRequest",
            [this](uint64_t userId, auto cb) { client_->AcceptDiscordFriendRequest(userId, cb); });
    }

    Napi::Value AcceptGameFriendRequest(const Napi::CallbackInfo& info) {
        return InvokeUserRelationshipMethod(info, 1, "acceptGameFriendRequest",
            [this](uint64_t userId, auto cb) { client_->AcceptGameFriendRequest(userId, cb); });
    }

    Napi::Value RejectDiscordFriendRequest(const Napi::CallbackInfo& info) {
        return InvokeUserRelationshipMethod(info, 1, "rejectDiscordFriendRequest",
            [this](uint64_t userId, auto cb) { client_->RejectDiscordFriendRequest(userId, cb); });
    }

    Napi::Value RejectGameFriendRequest(const Napi::CallbackInfo& info) {
        return InvokeUserRelationshipMethod(info, 1, "rejectGameFriendRequest",
            [this](uint64_t userId, auto cb) { client_->RejectGameFriendRequest(userId, cb); });
    }

    Napi::Value CancelDiscordFriendRequest(const Napi::CallbackInfo& info) {
        return InvokeUserRelationshipMethod(info, 1, "cancelDiscordFriendRequest",
            [this](uint64_t userId, auto cb) { client_->CancelDiscordFriendRequest(userId, cb); });
    }

    Napi::Value CancelGameFriendRequest(const Napi::CallbackInfo& info) {
        return InvokeUserRelationshipMethod(info, 1, "cancelGameFriendRequest",
            [this](uint64_t userId, auto cb) { client_->CancelGameFriendRequest(userId, cb); });
    }

    Napi::Value RemoveDiscordAndGameFriend(const Napi::CallbackInfo& info) {
        return InvokeUserRelationshipMethod(info, 1, "removeDiscordAndGameFriend",
            [this](uint64_t userId, auto cb) { client_->RemoveDiscordAndGameFriend(userId, cb); });
    }

    Napi::Value RemoveGameFriend(const Napi::CallbackInfo& info) {
        return InvokeUserRelationshipMethod(info, 1, "removeGameFriend",
            [this](uint64_t userId, auto cb) { client_->RemoveGameFriend(userId, cb); });
    }

    Napi::Value BlockUser(const Napi::CallbackInfo& info) {
        return InvokeUserRelationshipMethod(info, 1, "blockUser",
            [this](uint64_t userId, auto cb) { client_->BlockUser(userId, cb); });
    }

    Napi::Value UnblockUser(const Napi::CallbackInfo& info) {
        return InvokeUserRelationshipMethod(info, 1, "unblockUser",
            [this](uint64_t userId, auto cb) { client_->UnblockUser(userId, cb); });
    }

    Napi::Value SetRelationshipCreatedCallback(const Napi::CallbackInfo& info) {
        auto slot = SetEventSlot("relationshipCreated", info, 0);

        client_->SetRelationshipCreatedCallback([slot](uint64_t userId, bool isDiscordRelationshipUpdate) {
            slot->Send([userId, isDiscordRelationshipUpdate](Napi::Env env) {
                Object out = Object::New(env);
                out.Set("userId", IdToJs(env, userId));
                out.Set("isDiscordRelationshipUpdate", Boolean::New(env, isDiscordRelationshipUpdate));
                return out;
            });
        });

        return info.Env().Undefined();
    }

    Napi::Value SetRelationshipDeletedCallback(const Napi::CallbackInfo& info) {
        auto slot = SetEventSlot("relationshipDeleted", info, 0);

        client_->SetRelationshipDeletedCallback([slot](uint64_t userId, bool isDiscordRelationshipUpdate) {
            slot->Send([userId, isDiscordRelationshipUpdate](Napi::Env env) {
                Object out = Object::New(env);
                out.Set("userId", IdToJs(env, userId));
                out.Set("isDiscordRelationshipUpdate", Boolean::New(env, isDiscordRelationshipUpdate));
                return out;
            });
        });

        return info.Env().Undefined();
    }

    Napi::Value SetRelationshipGroupsUpdatedCallback(const Napi::CallbackInfo& info) {
        auto slot = SetEventSlot("relationshipGroupsUpdated", info, 0);

        client_->SetRelationshipGroupsUpdatedCallback([slot](uint64_t userId) {
            slot->Send([userId](Napi::Env env) {
                Object out = Object::New(env);
                out.Set("userId", IdToJs(env, userId));
                return out;
            });
        });

        return info.Env().Undefined();
    }

    Napi::Value SetUserUpdatedCallback(const Napi::CallbackInfo& info) {
        auto slot = SetEventSlot("userUpdated", info, 0);

        client_->SetUserUpdatedCallback([slot](uint64_t userId) {
            slot->Send([userId](Napi::Env env) {
                Object out = Object::New(env);
                out.Set("userId", IdToJs(env, userId));
                return out;
            });
        });

        return info.Env().Undefined();
    }

    #pragma endregion
    // __MEMBERS__

    std::unique_ptr<discordpp::Client> client_;
    std::unordered_map<std::string, std::shared_ptr<CallbackSlot>> slots_;
};

Napi::Object DiscordClient::Init(Napi::Env env, Napi::Object exports) {
    Napi::Function func = DefineClass(env, "Client", {
        InstanceMethod("setApplicationId", &DiscordClient::SetApplicationId),
        InstanceMethod("connect", &DiscordClient::Connect),
        InstanceMethod("disconnect", &DiscordClient::Disconnect),
        InstanceMethod("destroy", &DiscordClient::Destroy),
        InstanceMethod("getStatus", &DiscordClient::GetStatus),
        InstanceMethod("isAuthenticated", &DiscordClient::IsAuthenticated),
        InstanceMethod("setStatusChangedCallback", &DiscordClient::SetStatusChangedCallback),
        InstanceMethod("setHttpRequestTimeout", &DiscordClient::SetHttpRequestTimeout),
        InstanceMethod("setGameWindowPid", &DiscordClient::SetGameWindowPid),
        InstanceMethod("setLogDir", &DiscordClient::SetLogDir),
        InstanceMethod("addLogCallback", &DiscordClient::AddLogCallback),
        InstanceMethod("isDiscordAppInstalled", &DiscordClient::IsDiscordAppInstalled),
        InstanceMethod("openConnectedGamesSettingsInDiscord", &DiscordClient::OpenConnectedGamesSettingsInDiscord),

        InstanceMethod("createAuthorizationCodeVerifier", &DiscordClient::CreateAuthorizationCodeVerifier),
        InstanceMethod("authorize", &DiscordClient::Authorize),
        InstanceMethod("abortAuthorize", &DiscordClient::AbortAuthorize),
        InstanceMethod("getToken", &DiscordClient::GetToken),
        InstanceMethod("getTokenFromDevice", &DiscordClient::GetTokenFromDevice),
        InstanceMethod("abortGetTokenFromDevice", &DiscordClient::AbortGetTokenFromDevice),
        InstanceMethod("openAuthorizeDeviceScreen", &DiscordClient::OpenAuthorizeDeviceScreen),
        InstanceMethod("closeAuthorizeDeviceScreen", &DiscordClient::CloseAuthorizeDeviceScreen),
        InstanceMethod("updateToken", &DiscordClient::UpdateToken),
        InstanceMethod("refreshToken", &DiscordClient::RefreshToken),
        InstanceMethod("revokeToken", &DiscordClient::RevokeToken),
        InstanceMethod("exchangeChildToken", &DiscordClient::ExchangeChildToken),
        InstanceMethod("fetchCurrentUser", &DiscordClient::FetchCurrentUser),
        InstanceMethod("registerAuthorizeRequestCallback", &DiscordClient::RegisterAuthorizeRequestCallback),
        InstanceMethod("removeAuthorizeRequestCallback", &DiscordClient::RemoveAuthorizeRequestCallback),
        InstanceMethod("setAuthorizeDeviceScreenClosedCallback", &DiscordClient::SetAuthorizeDeviceScreenClosedCallback),
        InstanceMethod("setTokenExpirationCallback", &DiscordClient::SetTokenExpirationCallback),

        InstanceMethod("updateRichPresence", &DiscordClient::UpdateRichPresence),
        InstanceMethod("clearRichPresence", &DiscordClient::ClearRichPresence),
        InstanceMethod("updateStatus", &DiscordClient::UpdateStatus),

        InstanceMethod("sendActivityInvite", &DiscordClient::SendActivityInvite),
        InstanceMethod("sendActivityJoinRequest", &DiscordClient::SendActivityJoinRequest),
        InstanceMethod("sendActivityJoinRequestReply", &DiscordClient::SendActivityJoinRequestReply),
        InstanceMethod("acceptActivityInvite", &DiscordClient::AcceptActivityInvite),
        InstanceMethod("registerLaunchCommand", &DiscordClient::RegisterLaunchCommand),
        InstanceMethod("registerLaunchSteamApplication", &DiscordClient::RegisterLaunchSteamApplication),
        InstanceMethod("setActivityInviteCreatedCallback", &DiscordClient::SetActivityInviteCreatedCallback),
        InstanceMethod("setActivityInviteUpdatedCallback", &DiscordClient::SetActivityInviteUpdatedCallback),
        InstanceMethod("setActivityJoinCallback", &DiscordClient::SetActivityJoinCallback),
        InstanceMethod("setActivityJoinWithApplicationCallback", &DiscordClient::SetActivityJoinWithApplicationCallback),

        InstanceMethod("createOrJoinLobby", &DiscordClient::CreateOrJoinLobby),
        InstanceMethod("createOrJoinLobbyWithMetadata", &DiscordClient::CreateOrJoinLobbyWithMetadata),
        InstanceMethod("leaveLobby", &DiscordClient::LeaveLobby),
        InstanceMethod("getLobbyHandle", &DiscordClient::GetLobbyHandle),
        InstanceMethod("getLobbyIds", &DiscordClient::GetLobbyIds),
        InstanceMethod("linkChannelToLobby", &DiscordClient::LinkChannelToLobby),
        InstanceMethod("unlinkChannelFromLobby", &DiscordClient::UnlinkChannelFromLobby),
        InstanceMethod("getGuildChannels", &DiscordClient::GetGuildChannels),
        InstanceMethod("getUserGuilds", &DiscordClient::GetUserGuilds),
        InstanceMethod("joinLinkedLobbyGuild", &DiscordClient::JoinLinkedLobbyGuild),
        InstanceMethod("setLobbyCreatedCallback", &DiscordClient::SetLobbyCreatedCallback),
        InstanceMethod("setLobbyDeletedCallback", &DiscordClient::SetLobbyDeletedCallback),
        InstanceMethod("setLobbyUpdatedCallback", &DiscordClient::SetLobbyUpdatedCallback),
        InstanceMethod("setLobbyMemberAddedCallback", &DiscordClient::SetLobbyMemberAddedCallback),
        InstanceMethod("setLobbyMemberRemovedCallback", &DiscordClient::SetLobbyMemberRemovedCallback),
        InstanceMethod("setLobbyMemberUpdatedCallback", &DiscordClient::SetLobbyMemberUpdatedCallback),

        InstanceMethod("getCurrentUser", &DiscordClient::GetCurrentUser),
        InstanceMethod("getUser", &DiscordClient::GetUser),
        InstanceMethod("getRelationships", &DiscordClient::GetRelationships),
        InstanceMethod("getRelationshipsByGroup", &DiscordClient::GetRelationshipsByGroup),
        InstanceMethod("getRelationshipHandle", &DiscordClient::GetRelationshipHandle),
        InstanceMethod("searchFriendsByUsername", &DiscordClient::SearchFriendsByUsername),
        InstanceMethod("sendDiscordFriendRequest", &DiscordClient::SendDiscordFriendRequest),
        InstanceMethod("sendDiscordFriendRequestById", &DiscordClient::SendDiscordFriendRequestById),
        InstanceMethod("sendGameFriendRequest", &DiscordClient::SendGameFriendRequest),
        InstanceMethod("sendGameFriendRequestById", &DiscordClient::SendGameFriendRequestById),
        InstanceMethod("acceptDiscordFriendRequest", &DiscordClient::AcceptDiscordFriendRequest),
        InstanceMethod("acceptGameFriendRequest", &DiscordClient::AcceptGameFriendRequest),
        InstanceMethod("rejectDiscordFriendRequest", &DiscordClient::RejectDiscordFriendRequest),
        InstanceMethod("rejectGameFriendRequest", &DiscordClient::RejectGameFriendRequest),
        InstanceMethod("cancelDiscordFriendRequest", &DiscordClient::CancelDiscordFriendRequest),
        InstanceMethod("cancelGameFriendRequest", &DiscordClient::CancelGameFriendRequest),
        InstanceMethod("removeDiscordAndGameFriend", &DiscordClient::RemoveDiscordAndGameFriend),
        InstanceMethod("removeGameFriend", &DiscordClient::RemoveGameFriend),
        InstanceMethod("blockUser", &DiscordClient::BlockUser),
        InstanceMethod("unblockUser", &DiscordClient::UnblockUser),
        InstanceMethod("setRelationshipCreatedCallback", &DiscordClient::SetRelationshipCreatedCallback),
        InstanceMethod("setRelationshipDeletedCallback", &DiscordClient::SetRelationshipDeletedCallback),
        InstanceMethod("setRelationshipGroupsUpdatedCallback", &DiscordClient::SetRelationshipGroupsUpdatedCallback),
        InstanceMethod("setUserUpdatedCallback", &DiscordClient::SetUserUpdatedCallback),

        InstanceMethod("getChannelHandle", &DiscordClient::GetChannelHandle),
        InstanceMethod("getMessageHandle", &DiscordClient::GetMessageHandle),
        InstanceMethod("sendUserMessage", &DiscordClient::SendUserMessage),
        InstanceMethod("sendUserMessageWithMetadata", &DiscordClient::SendUserMessageWithMetadata),
        InstanceMethod("sendLobbyMessage", &DiscordClient::SendLobbyMessage),
        InstanceMethod("sendLobbyMessageWithMetadata", &DiscordClient::SendLobbyMessageWithMetadata),
        InstanceMethod("getUserMessagesWithLimit", &DiscordClient::GetUserMessagesWithLimit),
        InstanceMethod("getLobbyMessagesWithLimit", &DiscordClient::GetLobbyMessagesWithLimit),
        InstanceMethod("getUserMessageSummaries", &DiscordClient::GetUserMessageSummaries),
        InstanceMethod("editUserMessage", &DiscordClient::EditUserMessage),
        InstanceMethod("deleteUserMessage", &DiscordClient::DeleteUserMessage),
        InstanceMethod("canOpenMessageInDiscord", &DiscordClient::CanOpenMessageInDiscord),
        InstanceMethod("openMessageInDiscord", &DiscordClient::OpenMessageInDiscord),
        InstanceMethod("setShowingChat", &DiscordClient::SetShowingChat),
        InstanceMethod("setMessageCreatedCallback", &DiscordClient::SetMessageCreatedCallback),
        InstanceMethod("setMessageDeletedCallback", &DiscordClient::SetMessageDeletedCallback),
        InstanceMethod("setMessageUpdatedCallback", &DiscordClient::SetMessageUpdatedCallback),

        StaticMethod("getVersionHash", &DiscordClient::GetVersionHash),
        StaticMethod("getVersionMajor", &DiscordClient::GetVersionMajor),
        StaticMethod("getVersionMinor", &DiscordClient::GetVersionMinor),
        StaticMethod("getVersionPatch", &DiscordClient::GetVersionPatch),
        StaticMethod("getDefaultPresenceScopes", &DiscordClient::GetDefaultPresenceScopes),
        StaticMethod("getDefaultCommunicationScopes", &DiscordClient::GetDefaultCommunicationScopes),
        StaticMethod("getDefaultAudioDeviceId", &DiscordClient::GetDefaultAudioDeviceId),
    });

    exports.Set("Client", func);
    return exports;
}

}  // namespace hao1337::discord

Napi::Object InitDiscordSocialSdk(Napi::Env env, Napi::Object exports) {
    hao1337::discord::DiscordClient::Init(env, exports);

    exports.Set("runCallbacks", Napi::Function::New(env, [](const Napi::CallbackInfo& info) -> Napi::Value {
        discordpp::RunCallbacks();
        return info.Env().Undefined();
    }));

    return exports;
}

NODE_API_MODULE(discord_social_sdk, InitDiscordSocialSdk)
