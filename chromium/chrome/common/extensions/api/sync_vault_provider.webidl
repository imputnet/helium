// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

// Lets an extension store the browser's end-to-end encrypted sync vaults.
// The browser sends requests as events; the provider answers each one with
// respond(), using the request's requestId.

enum SyncVaultProviderError {
  "AUTH_REQUIRED",
  "NOT_FOUND",
  "CONFLICT",
  "NETWORK_ERROR",
  "TEMPORARY_ERROR",
  "QUOTA_EXCEEDED",
  "ACCESS_DENIED",
  "INVALID_DATA",
  "UNSUPPORTED",
  "ABORTED"
};

enum ProviderState {
  "READY",
  "AUTH_REQUIRED",
  "OFFLINE",
  "QUOTA_EXCEEDED"
};

// Progress of a configure request, which may involve the user, such as
// signing in. A request stays open until it is answered without a state, or
// with READY. CONFIGURING times out like other requests; while the provider
// waits for the user, the browser neither times out the request nor keeps the
// provider's service worker alive.
enum ProviderConfigurationState {
  "CONFIGURING",
  "PENDING_USER_ACTION",
  "READY"
};

// Sent for configure and list vaults requests.
dictionary ProviderRequest {
  required long requestId;
};

// Creation is idempotent by vaultUuid.
dictionary CreateVaultRequest {
  required long requestId;
  required DOMString vaultUuid;
  required DOMString displayName;
};

dictionary ReadObjectRequest {
  required long requestId;
  required DOMString vaultUuid;
  required DOMString objectId;
  required long maxBytes;
};

dictionary WriteObjectRequest {
  required long requestId;
  required DOMString vaultUuid;
  required DOMString objectId;
  required ArrayBuffer data;
  // Missing means write only if absent. Present means replace only if the
  // object's current revision matches; otherwise fail with CONFLICT.
  DOMString expectedRevision;
  // Present for immutable objects, which are deleted by epoch.
  long retentionEpoch;
};

// Delete the objects whose retentionEpoch is below minimumRetainedEpoch.
dictionary CollectEpochsRequest {
  required long requestId;
  required DOMString vaultUuid;
  required long minimumRetainedEpoch;
};

// Wrap the 32-byte vault key with the user's account, and respond with
// keyEnvelope. Sent only after the user agrees.
dictionary WrapKeyRequest {
  required long requestId;
  required DOMString vaultUuid;
  required ArrayBuffer vaultKey;
};

// Unwrap a keyEnvelope from an earlier wrap request, and respond with
// vaultKey.
dictionary UnwrapKeyRequest {
  required long requestId;
  required DOMString vaultUuid;
  required ArrayBuffer keyEnvelope;
};

dictionary VaultInfo {
  required DOMString displayName;
  required DOMString vaultUuid;
};

// The fields for the request being answered: configurationState for
// configure, vaults for list vaults, data
// and revision for read object, revision for write object, keyEnvelope for
// wrap key, and vaultKey for unwrap key.
dictionary ProviderSuccess {
  ProviderConfigurationState configurationState;
  sequence<VaultInfo> vaults;
  ArrayBuffer data;
  DOMString revision;
  ArrayBuffer keyEnvelope;
  ArrayBuffer vaultKey;
};

dictionary ProviderFailure {
  required SyncVaultProviderError error;
  DOMString message;
};

// Exactly one of success and failure must be present.
dictionary ProviderResponse {
  required long requestId;
  ProviderSuccess success;
  ProviderFailure failure;
};

// The browser no longer needs the answer to a request.
dictionary RequestCancellation {
  required long requestId;
};

// Tells the browser that a vault may have been changed by another device.
dictionary VaultChange {
  required DOMString vaultUuid;
};

dictionary ProviderStateChange {
  required ProviderState state;
};

callback ProviderRequestListener = undefined (ProviderRequest request);
callback CreateVaultRequestListener = undefined (CreateVaultRequest request);
callback ReadObjectRequestListener = undefined (ReadObjectRequest request);
callback WriteObjectRequestListener = undefined (WriteObjectRequest request);
callback CollectEpochsRequestListener = undefined (CollectEpochsRequest request);
callback WrapKeyRequestListener = undefined (WrapKeyRequest request);
callback UnwrapKeyRequestListener = undefined (UnwrapKeyRequest request);
callback CancelRequestListener = undefined (RequestCancellation cancellation);

interface ProviderRequestEvent : ExtensionEvent {
  static undefined addListener(ProviderRequestListener listener);
  static undefined removeListener(ProviderRequestListener listener);
  static boolean hasListener(ProviderRequestListener listener);
};

interface CreateVaultRequestEvent : ExtensionEvent {
  static undefined addListener(CreateVaultRequestListener listener);
  static undefined removeListener(CreateVaultRequestListener listener);
  static boolean hasListener(CreateVaultRequestListener listener);
};

interface ReadObjectRequestEvent : ExtensionEvent {
  static undefined addListener(ReadObjectRequestListener listener);
  static undefined removeListener(ReadObjectRequestListener listener);
  static boolean hasListener(ReadObjectRequestListener listener);
};

interface WriteObjectRequestEvent : ExtensionEvent {
  static undefined addListener(WriteObjectRequestListener listener);
  static undefined removeListener(WriteObjectRequestListener listener);
  static boolean hasListener(WriteObjectRequestListener listener);
};

interface CollectEpochsRequestEvent : ExtensionEvent {
  static undefined addListener(CollectEpochsRequestListener listener);
  static undefined removeListener(CollectEpochsRequestListener listener);
  static boolean hasListener(CollectEpochsRequestListener listener);
};

interface WrapKeyRequestEvent : ExtensionEvent {
  static undefined addListener(WrapKeyRequestListener listener);
  static undefined removeListener(WrapKeyRequestListener listener);
  static boolean hasListener(WrapKeyRequestListener listener);
};

interface UnwrapKeyRequestEvent : ExtensionEvent {
  static undefined addListener(UnwrapKeyRequestListener listener);
  static undefined removeListener(UnwrapKeyRequestListener listener);
  static boolean hasListener(UnwrapKeyRequestListener listener);
};

interface CancelRequestEvent : ExtensionEvent {
  static undefined addListener(CancelRequestListener listener);
  static undefined removeListener(CancelRequestListener listener);
  static boolean hasListener(CancelRequestListener listener);
};

interface SyncVaultProvider {
  static Promise<undefined> respond(ProviderResponse response);
  static Promise<undefined> notifyVaultChanged(VaultChange change);
  static Promise<undefined> notifyProviderStateChanged(
      ProviderStateChange change);

  static attribute ProviderRequestEvent onConfigureRequested;
  static attribute ProviderRequestEvent onListVaultsRequested;
  static attribute CreateVaultRequestEvent onCreateVaultRequested;
  static attribute ReadObjectRequestEvent onReadObjectRequested;
  static attribute WriteObjectRequestEvent onWriteObjectRequested;
  static attribute CollectEpochsRequestEvent onCollectEpochsRequested;
  static attribute WrapKeyRequestEvent onWrapKeyRequested;
  static attribute UnwrapKeyRequestEvent onUnwrapKeyRequested;
  static attribute CancelRequestEvent onCancelRequested;
};

partial interface Browser {
  static attribute SyncVaultProvider syncVaultProvider;
};
