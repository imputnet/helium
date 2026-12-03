// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/gcm/autopush_driver.h"

#include <utility>

#include "base/base64url.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/no_destructor.h"
#include "base/strings/string_util.h"
#include "base/strings/string_view_util.h"
#include "base/task/sequenced_task_runner.h"
#include "base/uuid.h"
#include "chrome/browser/profiles/profile.h"
#include "components/fcm/base/fcm_backoff_policy.h"
#include "components/gcm_driver/common/gcm_message.h"
#include "components/gcm_driver/gcm_driver_constants.h"
#include "components/helium_services/helium_services_helpers.h"
#include "components/helium_services/pref_names.h"
#include "components/pref_registry/pref_registry_syncable.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/push_messaging/app_identifier.h"
#include "content/public/browser/network_service_instance.h"
#include "content/public/browser/storage_partition.h"
#include "net/traffic_annotation/network_traffic_annotation.h"

namespace gcm {

namespace {

// Holds the UAID, channel registrations and InstanceID data.
constexpr char kStatePref[] = "gcm.autopush";
constexpr char kServerKey[] = "server";
constexpr char kUaidKey[] = "uaid";
constexpr char kChannelsKey[] = "channels";
// Removed channels that the server hasn't confirmed forgetting yet.
constexpr char kUnregisterKey[] = "unregister";
constexpr char kInstanceIDsKey[] = "instance_ids";

constexpr char kAppIdKey[] = "app_id";
constexpr char kEntityKey[] = "entity";
constexpr char kEndpointKey[] = "endpoint";
constexpr char kIdKey[] = "id";
constexpr char kExtraKey[] = "extra";

// Wildcard used by InstanceIDHandler::DeleteAllTokensForApp().
constexpr char kWildcard[] = "*";

constexpr base::TimeDelta kPingInterval = base::Minutes(5);
constexpr base::TimeDelta kRequestTimeout = base::Seconds(10);

// Notification headers, as sent by autopush, mapped to the HTTP header names
// that GCMEncryptionProvider expects.
constexpr std::pair<const char*, const char*> kNotificationHeaders[] = {
    {"encoding", "content-encoding"},
    {"crypto_key", "crypto-key"},
    {"encryption", "encryption"},
};

constexpr net::NetworkTrafficAnnotationTag kTrafficAnnotation =
    net::DefineNetworkTrafficAnnotation("helium_web_push", R"(
        semantics {
          sender: "Helium Web Push"
          description:
            "Keeps a WebSocket connection to an autopush-compatible push "
            "server, which delivers end-to-end encrypted push messages to "
            "websites the user has allowed to send notifications."
          trigger:
            "A website subscribes to push messages, or the browser starts "
            "while at least one push subscription exists."
          data:
            "A random user agent ID issued by the push server, the random "
            "channel IDs of all push subscriptions, and the website's "
            "application server key when subscribing."
          destination: OTHER
          destination_other:
            "The Helium push server, or a push server chosen by the user."
        }
        policy {
          cookies_allowed: NO
          setting:
            "Can be disabled in Settings > Privacy and security > "
            "Helium services."
          policy_exception_justification: "Not implemented."
        })");

bool IsPushApp(const std::string& app_id) {
  return base::StartsWith(app_id, push_messaging::kAppIdentifierPrefix);
}

bool Matches(const std::string& pattern, const std::string* value) {
  return pattern == kWildcard || (value && *value == pattern);
}

}  // namespace

AutopushDriver::PendingRegistration::PendingRegistration() = default;
AutopushDriver::PendingRegistration::PendingRegistration(
    PendingRegistration&&) = default;
AutopushDriver::PendingRegistration&
AutopushDriver::PendingRegistration::operator=(PendingRegistration&&) = default;
AutopushDriver::PendingRegistration::~PendingRegistration() = default;

AutopushDriver::AutopushDriver(
    Profile* profile,
    const scoped_refptr<base::SequencedTaskRunner>& blocking_task_runner)
    : GCMDriver(profile->GetPath().Append(gcm_driver::kGCMStoreDirname),
                blocking_task_runner),
      profile_(profile),
      backoff_(&fcm::GetBackoffPolicy()),
      ping_timer_(FROM_HERE,
                  kPingInterval,
                  base::BindRepeating(&AutopushDriver::OnPingTimer,
                                      base::Unretained(this))) {
  registrar_.Init(prefs());
  auto on_prefs_changed = base::BindRepeating(&AutopushDriver::OnPrefsChanged,
                                              base::Unretained(this));
  helium::ConfigurePrefChangeRegistrarFor(prefs::kHeliumWebPushEnabled,
                                          registrar_, on_prefs_changed);
  registrar_.Add(prefs::kHeliumPushServer, on_prefs_changed);

  content::GetNetworkConnectionTracker()->AddNetworkConnectionObserver(this);
}

AutopushDriver::~AutopushDriver() = default;

// static
void AutopushDriver::RegisterProfilePrefs(
    user_prefs::PrefRegistrySyncable* registry) {
  registry->RegisterDictionaryPref(kStatePref);
}

void AutopushDriver::Shutdown() {
  content::GetNetworkConnectionTracker()->RemoveNetworkConnectionObserver(this);
  registrar_.RemoveAll();
  // Not called from a client callback, so the client can go away right now.
  client_.reset();
  Disconnect();
  GCMDriver::Shutdown();
}

void AutopushDriver::AddAppHandler(const std::string& app_id,
                                   GCMAppHandler* handler) {
  GCMDriver::AddAppHandler(app_id, handler);
  if (app_id == push_messaging::kAppIdentifierPrefix) {
    MaybeConnect();
  }
}

void AutopushDriver::ValidateRegistration(
    const std::string& app_id,
    const std::vector<std::string>& sender_ids,
    const std::string& registration_id,
    ValidateRegistrationCallback callback) {
  std::move(callback).Run(false);
}

void AutopushDriver::AddConnectionObserver(GCMConnectionObserver* observer) {}

void AutopushDriver::RemoveConnectionObserver(GCMConnectionObserver* observer) {
}

GCMClient* AutopushDriver::GetGCMClientForTesting() const {
  return nullptr;
}

bool AutopushDriver::IsStarted() const {
  return client_ != nullptr;
}

bool AutopushDriver::IsConnected() const {
  return hello_done_;
}

void AutopushDriver::GetGCMStatistics(GetGCMStatisticsCallback callback,
                                      ClearActivityLogs clear_logs) {
  std::move(callback).Run(GCMClient::GCMStatistics());
}

void AutopushDriver::SetGCMRecording(
    const GCMStatisticsRecordingCallback& callback,
    bool recording) {}

InstanceIDHandler* AutopushDriver::GetInstanceIDHandlerInternal() {
  return this;
}

void AutopushDriver::AddHeartbeatInterval(const std::string& scope,
                                          int interval_ms) {}

void AutopushDriver::RemoveHeartbeatInterval(const std::string& scope) {}

// Only InstanceID-based push subscriptions are supported, so the legacy GCM
// registration and messaging paths always report GCM as disabled.
GCMClient::Result AutopushDriver::EnsureStarted(
    GCMClient::StartMode start_mode) {
  return GCMClient::GCM_DISABLED;
}

void AutopushDriver::RegisterImpl(const std::string& app_id,
                                  const std::vector<std::string>& sender_ids) {}

void AutopushDriver::UnregisterImpl(const std::string& app_id) {}

void AutopushDriver::SendImpl(const std::string& app_id,
                              const std::string& receiver_id,
                              const OutgoingMessage& message) {}

void AutopushDriver::RecordDecryptionFailure(const std::string& app_id,
                                             fcm::FcmDecryptionResult result) {}

void AutopushDriver::GetToken(const std::string& app_id,
                              const std::string& authorized_entity,
                              const std::string& scope,
                              base::TimeDelta time_to_live,
                              GetTokenCallback callback) {
  if (!IsPushApp(app_id) || !helium::ShouldAccessPushService(*prefs())) {
    std::move(callback).Run(std::string(), GCMClient::GCM_DISABLED);
    return;
  }

  if (const std::string* channel_id =
          FindChannelID(app_id, authorized_entity)) {
    const std::string* endpoint =
        channels().FindDict(*channel_id)->FindString(kEndpointKey);
    std::move(callback).Run(*endpoint, GCMClient::SUCCESS);
    return;
  }

  for (const auto& [channel_id, pending] : pending_registrations_) {
    if (pending.app_id == app_id &&
        pending.authorized_entity == authorized_entity) {
      std::move(callback).Run(std::string(),
                              GCMClient::ASYNC_OPERATION_PENDING);
      return;
    }
  }

  const std::string channel_id =
      base::Uuid::GenerateRandomV4().AsLowercaseString();
  PendingRegistration& registration = pending_registrations_[channel_id];
  registration.app_id = app_id;
  registration.authorized_entity = authorized_entity;
  registration.callback = std::move(callback);

  if (hello_done_) {
    SendRegister(channel_id);
  } else {
    // Don't make the site wait for a reconnect backoff.
    reconnect_timer_.Stop();
    MaybeConnect();
  }
}

void AutopushDriver::ValidateToken(const std::string& app_id,
                                   const std::string& authorized_entity,
                                   const std::string& scope,
                                   const std::string& token,
                                   ValidateTokenCallback callback) {
  const std::string* channel_id = FindChannelID(app_id, authorized_entity);
  std::move(callback).Run(
      channel_id &&
      *channels().FindDict(*channel_id)->FindString(kEndpointKey) == token);
}

void AutopushDriver::DeleteToken(const std::string& app_id,
                                 const std::string& authorized_entity,
                                 const std::string& scope,
                                 DeleteTokenCallback callback) {
  std::vector<std::string> removed;
  for (const auto [channel_id, channel] : channels()) {
    const base::DictValue& dict = channel.GetDict();
    if (*dict.FindString(kAppIdKey) == app_id &&
        Matches(authorized_entity, dict.FindString(kEntityKey))) {
      removed.push_back(channel_id);
    }
  }

  for (const std::string& channel_id : removed) {
    ScopedDictPrefUpdate(prefs(), kStatePref)
        ->EnsureDict(kChannelsKey)
        ->Remove(channel_id);
    Unregister(channel_id);
  }

  if (!ShouldConnect()) {
    Disconnect();
  }

  std::move(callback).Run(GCMClient::SUCCESS);
}

void AutopushDriver::AddInstanceIDData(const std::string& app_id,
                                       const std::string& instance_id,
                                       const std::string& extra_data) {
  if (!IsPushApp(app_id)) {
    return;
  }

  ScopedDictPrefUpdate update(prefs(), kStatePref);
  update->EnsureDict(kInstanceIDsKey)
      ->Set(app_id, base::DictValue()
                        .Set(kIdKey, instance_id)
                        .Set(kExtraKey, extra_data));
}

void AutopushDriver::RemoveInstanceIDData(const std::string& app_id) {
  if (!IsPushApp(app_id)) {
    return;
  }

  ScopedDictPrefUpdate update(prefs(), kStatePref);
  update->EnsureDict(kInstanceIDsKey)->Remove(app_id);
}

void AutopushDriver::GetInstanceIDData(const std::string& app_id,
                                       GetInstanceIDDataCallback callback) {
  std::string instance_id;
  std::string extra_data;
  const base::DictValue* instance_ids =
      prefs()->GetDict(kStatePref).FindDict(kInstanceIDsKey);
  const base::DictValue* data =
      instance_ids ? instance_ids->FindDict(app_id) : nullptr;
  if (IsPushApp(app_id) && data) {
    if (const std::string* id = data->FindString(kIdKey)) {
      instance_id = *id;
    }
    if (const std::string* extra = data->FindString(kExtraKey)) {
      extra_data = *extra;
    }
  }

  // Posted, like other drivers do. It still runs before any InstanceID
  // operation queued after the InstanceID was created.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(std::move(callback), std::move(instance_id),
                                std::move(extra_data)));
}

void AutopushDriver::OnMessage(std::vector<uint8_t> message) {
  std::optional<base::DictValue> dict = base::JSONReader::ReadDict(
      base::as_string_view(message), base::JSON_PARSE_RFC);
  if (!dict) {
    OnConnectionLost();
    return;
  }

  if (hello_done_) {
    timeout_timer_.Stop();
    ping_timer_.Reset();
  }

  const std::string* type = dict->FindString("messageType");
  if (!type) {
    // Ping reply.
    return;
  }

  if (*type == "hello") {
    HandleHello(*dict);
  } else if (!hello_done_) {
    OnConnectionLost();
  } else if (*type == "register") {
    HandleRegister(*dict);
  } else if (*type == "unregister") {
    HandleUnregister(*dict);
  } else if (*type == "notification") {
    HandleNotification(*dict);
  }
}

void AutopushDriver::OnConnectionError(const std::string& message,
                                       int net_error,
                                       int response_code) {
  OnConnectionLost();
}

void AutopushDriver::OnDropChannel(bool was_clean,
                                   uint16_t code,
                                   const std::string& reason,
                                   std::optional<base::TimeDelta> elapsed) {
  OnConnectionLost();
}

void AutopushDriver::OnError(const std::string& message) {
  OnConnectionLost();
}

void AutopushDriver::OnClose() {
  OnConnectionLost();
}

void AutopushDriver::OnConnectionChanged(
    net::NetworkChangeNotifier::ConnectionType type) {
  if (type == net::NetworkChangeNotifier::CONNECTION_NONE) {
    return;
  }

  backoff_.Reset();
  if (hello_done_) {
    // The socket may not have survived the network change.
    OnPingTimer();
  } else if (reconnect_timer_.IsRunning()) {
    reconnect_timer_.Stop();
    MaybeConnect();
  }
}

PrefService* AutopushDriver::prefs() const {
  return profile_->GetPrefs();
}

const base::DictValue& AutopushDriver::channels() const {
  static const base::NoDestructor<base::DictValue> kEmpty;
  const base::DictValue* channels =
      prefs()->GetDict(kStatePref).FindDict(kChannelsKey);
  return channels ? *channels : *kEmpty;
}

const std::string* AutopushDriver::FindChannelID(
    const std::string& app_id,
    const std::string& authorized_entity) const {
  for (const auto [channel_id, channel] : channels()) {
    const base::DictValue& dict = channel.GetDict();
    if (*dict.FindString(kAppIdKey) == app_id &&
        *dict.FindString(kEntityKey) == authorized_entity) {
      return &channel_id;
    }
  }
  return nullptr;
}

bool AutopushDriver::ShouldConnect() const {
  return helium::ShouldAccessPushService(*prefs()) &&
         app_handlers().contains(push_messaging::kAppIdentifierPrefix) &&
         (!channels().empty() || !pending_registrations_.empty());
}

void AutopushDriver::MaybeConnect() {
  if (client_ || reconnect_timer_.IsRunning()) {
    return;
  }

  if (helium::ShouldAccessPushService(*prefs())) {
    // Registrations from a different server are useless, so drop them. Sites
    // will see their subscription disappear and can subscribe again.
    const std::string server = helium::GetPushServiceURL(*prefs()).spec();
    const std::string* stored_server =
        prefs()->GetDict(kStatePref).FindString(kServerKey);
    if (!stored_server || *stored_server != server) {
      ScopedDictPrefUpdate update(prefs(), kStatePref);
      update->Set(kServerKey, server);
      update->Remove(kUaidKey);
      update->Remove(kChannelsKey);
      update->Remove(kUnregisterKey);
    }
  }

  if (ShouldConnect()) {
    Connect();
  } else {
    Disconnect();
  }
}

void AutopushDriver::Connect() {
  server_url_ = helium::GetPushServiceURL(*prefs());
  client_ = std::make_unique<streaming_client::StreamingWebSocketClient>(
      server_url_,
      base::BindRepeating(
          &content::StoragePartition::GetNetworkContext,
          base::Unretained(profile_->GetDefaultStoragePartition())),
      kTrafficAnnotation, this, network::mojom::WebSocketMessageType::TEXT);

  base::ListValue channel_ids;
  for (const auto [channel_id, channel] : channels()) {
    channel_ids.Append(channel_id);
  }

  base::DictValue hello = base::DictValue()
                              .Set("messageType", "hello")
                              .Set("use_webpush", true)
                              .Set("channelIDs", std::move(channel_ids));
  if (const std::string* uaid =
          prefs()->GetDict(kStatePref).FindString(kUaidKey)) {
    hello.Set("uaid", *uaid);
  }

  // Sending connects the client, and the hello is sent once it's open.
  Send(std::move(hello));
  timeout_timer_.Start(FROM_HERE, kRequestTimeout, this,
                       &AutopushDriver::OnConnectionLost);
}

void AutopushDriver::Disconnect() {
  reconnect_timer_.Stop();
  timeout_timer_.Stop();
  ping_timer_.Stop();
  hello_done_ = false;

  if (client_) {
    client_->Close();
    // This may be called from within a client callback.
    base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
        FROM_HERE, std::move(client_));
  }

  auto pending = std::move(pending_registrations_);
  pending_registrations_.clear();
  for (auto& [channel_id, registration] : pending) {
    std::move(registration.callback)
        .Run(std::string(), GCMClient::NETWORK_ERROR);
  }
}

void AutopushDriver::OnConnectionLost() {
  Disconnect();
  if (!ShouldConnect()) {
    return;
  }

  backoff_.InformOfRequest(false);
  reconnect_timer_.Start(
      FROM_HERE, backoff_.GetTimeUntilRelease(),
      base::BindOnce(&AutopushDriver::MaybeConnect, base::Unretained(this)));
}

void AutopushDriver::OnPrefsChanged() {
  if (helium::ShouldAccessPushService(*prefs()) && client_ &&
      helium::GetPushServiceURL(*prefs()) == server_url_) {
    return;
  }

  Disconnect();
  backoff_.Reset();
  MaybeConnect();
}

void AutopushDriver::OnPingTimer() {
  if (Send(base::DictValue())) {
    timeout_timer_.Start(FROM_HERE, kRequestTimeout, this,
                         &AutopushDriver::OnConnectionLost);
  }
}

bool AutopushDriver::Send(base::DictValue message) {
  std::optional<std::string> json = base::WriteJson(message);
  // A failed write reports the error synchronously, which disconnects.
  client_->Send(std::vector<uint8_t>(json->begin(), json->end()));
  return client_ != nullptr;
}

bool AutopushDriver::SendRegister(const std::string& channel_id) {
  // The authorized entity is the base64url-encoded application server key.
  const std::string& key =
      pending_registrations_.at(channel_id).authorized_entity;
  if (!Send(base::DictValue()
                .Set("messageType", "register")
                .Set("channelID", channel_id)
                .Set("key", key))) {
    return false;
  }

  // The connection can stay alive while the server never answers this.
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(&AutopushDriver::OnRegisterTimeout,
                     weak_ptr_factory_.GetWeakPtr(), channel_id),
      kRequestTimeout);
  return true;
}

bool AutopushDriver::SendUnregister(const std::string& channel_id) {
  return Send(base::DictValue()
                  .Set("messageType", "unregister")
                  .Set("channelID", channel_id));
}

void AutopushDriver::Unregister(const std::string& channel_id) {
  // Servers like Mozilla's keep a channel until it's unregistered, even if a
  // later hello leaves it out, so keep retrying until the server confirms it.
  const base::ListValue* pending =
      prefs()->GetDict(kStatePref).FindList(kUnregisterKey);
  if (!pending || !pending->contains(channel_id)) {
    ScopedDictPrefUpdate(prefs(), kStatePref)
        ->EnsureList(kUnregisterKey)
        ->Append(channel_id);
  }

  if (hello_done_) {
    SendUnregister(channel_id);
  }
}

void AutopushDriver::OnRegisterTimeout(const std::string& channel_id) {
  auto registration = pending_registrations_.extract(channel_id);
  if (registration.empty()) {
    return;
  }

  std::move(registration.mapped().callback)
      .Run(std::string(), GCMClient::SERVER_ERROR);
  if (!ShouldConnect()) {
    Disconnect();
  }
}

void AutopushDriver::HandleHello(const base::DictValue& message) {
  const std::string* uaid = message.FindString("uaid");
  if (hello_done_ || message.FindInt("status") != 200 || !uaid ||
      uaid->empty()) {
    OnConnectionLost();
    return;
  }

  const std::string* old_uaid =
      prefs()->GetDict(kStatePref).FindString(kUaidKey);
  if (old_uaid && *old_uaid != *uaid) {
    // The server doesn't know us anymore, so our channels are gone too.
    ScopedDictPrefUpdate(prefs(), kStatePref)->Remove(kChannelsKey);
    ScopedDictPrefUpdate(prefs(), kStatePref)->Remove(kUnregisterKey);
  }
  ScopedDictPrefUpdate(prefs(), kStatePref)->Set(kUaidKey, *uaid);

  hello_done_ = true;
  timeout_timer_.Stop();
  backoff_.InformOfRequest(true);

  if (!ShouldConnect()) {
    Disconnect();
    return;
  }

  ping_timer_.Reset();

  if (const base::ListValue* unregister =
          prefs()->GetDict(kStatePref).FindList(kUnregisterKey)) {
    // Copied, since the list can change while sending.
    for (const base::Value& channel_id : unregister->Clone()) {
      if (!SendUnregister(channel_id.GetString())) {
        return;
      }
    }
  }

  // Sending can disconnect, which clears pending_registrations_.
  std::vector<std::string> channel_ids;
  for (const auto& [channel_id, registration] : pending_registrations_) {
    channel_ids.push_back(channel_id);
  }
  for (const std::string& channel_id : channel_ids) {
    if (!SendRegister(channel_id)) {
      return;
    }
  }
}

void AutopushDriver::HandleRegister(const base::DictValue& message) {
  const std::string* channel_id = message.FindString("channelID");
  if (!channel_id) {
    return;
  }

  auto it = pending_registrations_.find(base::ToLowerASCII(*channel_id));
  if (it == pending_registrations_.end()) {
    return;
  }

  const std::string pending_id = it->first;
  PendingRegistration registration = std::move(it->second);
  pending_registrations_.erase(it);

  const std::string* endpoint = message.FindString("pushEndpoint");
  if (message.FindInt("status") != 200 || !endpoint ||
      !GURL(*endpoint).is_valid()) {
    std::move(registration.callback)
        .Run(std::string(), GCMClient::SERVER_ERROR);
    if (!ShouldConnect()) {
      Disconnect();
    }
    return;
  }

  ScopedDictPrefUpdate(prefs(), kStatePref)
      ->EnsureDict(kChannelsKey)
      ->Set(pending_id, base::DictValue()
                            .Set(kAppIdKey, registration.app_id)
                            .Set(kEntityKey, registration.authorized_entity)
                            .Set(kEndpointKey, *endpoint));

  std::move(registration.callback).Run(*endpoint, GCMClient::SUCCESS);
}

void AutopushDriver::HandleUnregister(const base::DictValue& message) {
  if (message.FindInt("status") != 200) {
    return;
  }

  if (const std::string* channel_id = message.FindString("channelID")) {
    ScopedDictPrefUpdate(prefs(), kStatePref)
        ->EnsureList(kUnregisterKey)
        ->EraseValue(base::Value(base::ToLowerASCII(*channel_id)));
  }
}

void AutopushDriver::HandleNotification(const base::DictValue& message) {
  const std::string* channel_id = message.FindString("channelID");
  const std::string* version = message.FindString("version");
  if (!channel_id || !version) {
    return;
  }

  const std::string normalized_id = base::ToLowerASCII(*channel_id);
  const base::DictValue* channel = channels().FindDict(normalized_id);
  if (channel) {
    IncomingMessage incoming;
    incoming.sender_id = *channel->FindString(kEntityKey);
    incoming.message_id = *version;

    const std::string* data = message.FindString("data");
    if (data && !base::Base64UrlDecode(
                    *data, base::Base64UrlDecodePolicy::IGNORE_PADDING,
                    &incoming.raw_data)) {
      return;
    }

    if (const base::DictValue* headers = message.FindDict("headers")) {
      for (const auto& [from, to] : kNotificationHeaders) {
        if (const std::string* value = headers->FindString(from)) {
          incoming.data[to] = *value;
        }
      }
    }

    DispatchMessage(*channel->FindString(kAppIdKey), incoming);
  }

  if (!Send(base::DictValue()
                .Set("messageType", "ack")
                .Set("updates",
                     base::ListValue().Append(base::DictValue()
                                                  .Set("channelID", *channel_id)
                                                  .Set("version", *version)
                                                  .Set("code", 100))))) {
    return;
  }

  if (!channel) {
    // A channel we no longer have, so stop the server from delivering to it.
    Unregister(normalized_id);
  }
}

}  // namespace gcm
