// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "third_party/blink/renderer/core/dom/helium_selector_token_collector.h"

#include <iterator>
#include <tuple>

#include "base/auto_reset.h"
#include "third_party/blink/public/platform/task_type.h"
#include "third_party/blink/renderer/bindings/core/v8/v8_binding_for_core.h"
#include "third_party/blink/renderer/bindings/core/v8/v8_script_runner.h"
#include "third_party/blink/renderer/core/dom/document.h"
#include "third_party/blink/renderer/core/dom/element.h"
#include "third_party/blink/renderer/core/dom/element_traversal.h"
#include "third_party/blink/renderer/core/dom/space_split_string.h"
#include "third_party/blink/renderer/core/frame/local_dom_window.h"
#include "third_party/blink/renderer/core/html_names.h"
#include "third_party/blink/renderer/platform/bindings/script_state.h"
#include "third_party/blink/renderer/platform/bindings/v8_binding.h"
#include "third_party/blink/renderer/platform/heap/persistent.h"
#include "third_party/blink/renderer/platform/weborigin/security_origin.h"
#include "third_party/blink/renderer/platform/wtf/functional.h"
#include "v8/include/v8-container.h"
#include "v8/include/v8-function-callback.h"
#include "v8/include/v8-function.h"
#include "v8/include/v8-local-handle.h"
#include "v8/include/v8-object.h"

namespace blink {

namespace {

bool g_active = false;
constexpr wtf_size_t kMaxRetainedNames = 1 << 18;
constexpr size_t kMaxRetainedBytes = 4 << 20;
constexpr wtf_size_t kMaxPendingNames = 1 << 16;
constexpr size_t kMaxPendingBytes = 1 << 20;
constexpr wtf_size_t kMaxBatchNames = 1 << 14;
constexpr char kUBlockOriginComponentId[] = "blockjmkbacgjkknlgpkjjiijinjdanf";

}  // namespace

const char HeliumSelectorTokenCollector::kSupplementName[] =
    "HeliumSelectorTokenCollector";

HeliumSelectorTokenCollector::HeliumSelectorTokenCollector(Document& document)
    : Supplement<Document>(document),
      ExecutionContextLifecycleObserver(document.GetExecutionContext()) {}

void HeliumSelectorTokenCollector::Trace(Visitor* visitor) const {
  visitor->Trace(script_state_);
  visitor->Trace(callback_);
  Supplement<Document>::Trace(visitor);
  ExecutionContextLifecycleObserver::Trace(visitor);
}

void HeliumSelectorTokenCollector::ContextDestroyed() {
  Stop();
}

void HeliumSelectorTokenCollector::DidChangeClass(Element& element,
                                                  const AtomicString& value) {
  if (HeliumSelectorTokenCollector* collector = ActiveFor(element)) {
    collector->AddClassValue(value);
  }
}

void HeliumSelectorTokenCollector::DidChangeId(Element& element,
                                               const AtomicString& value) {
  if (HeliumSelectorTokenCollector* collector = ActiveFor(element)) {
    collector->AddId(value);
  }
}

void HeliumSelectorTokenCollector::DidInsertElement(Element& element) {
  if (!g_active ||
      (!element.HasID() && !element.HasClass() && !element.IsSVGElement())) {
    return;
  }

  if (HeliumSelectorTokenCollector* collector = ActiveFor(element)) {
    collector->AddElement(element);
  }
}

HeliumSelectorTokenCollector* HeliumSelectorTokenCollector::ActiveFor(
    Element& element) {
  if (!g_active || !element.IsInDocumentTree()) {
    return nullptr;
  }

  auto* collector = Supplement<Document>::From<HeliumSelectorTokenCollector>(
      element.GetDocument());
  return collector && collector->script_state_ ? collector : nullptr;
}

void HeliumSelectorTokenCollector::InstallIfAllowed(
    ScriptState* script_state,
    const SecurityOrigin* origin) {
  if (!origin || origin->Protocol() != "chrome-extension" ||
      origin->Host() != kUBlockOriginComponentId) {
    return;
  }

  v8::Isolate* isolate = script_state->GetIsolate();
  v8::Local<v8::Context> context = script_state->GetContext();
  v8::Local<v8::Function> function;
  if (!v8::Function::New(context, &Observe, v8::Local<v8::Value>(), 1,
                         v8::ConstructorBehavior::kThrow)
           .ToLocal(&function)) {
    return;
  }

  std::ignore = context->Global()->DefineOwnProperty(
      context, V8AtomicString(isolate, "heliumObserveSelectorTokens"), function,
      v8::DontEnum);
}

void HeliumSelectorTokenCollector::Observe(
    const v8::FunctionCallbackInfo<v8::Value>& info) {
  ScriptState* script_state = ScriptState::ForCurrentRealm(info);
  LocalDOMWindow* window = ToLocalDOMWindow(script_state);
  if (!window || !window->document()) {
    return;
  }

  Document& document = *window->document();
  auto* collector =
      Supplement<Document>::From<HeliumSelectorTokenCollector>(document);
  if (info.Length() < 1 || !info[0]->IsFunction()) {
    if (collector) {
      collector->Stop();
    }

    return;
  }

  if (!collector) {
    collector = MakeGarbageCollected<HeliumSelectorTokenCollector>(document);
    Supplement<Document>::ProvideTo(document, collector);
  }

  collector->Start(script_state, info[0].As<v8::Function>());
}

void HeliumSelectorTokenCollector::Start(ScriptState* script_state,
                                         v8::Local<v8::Function> callback) {
  Stop();
  g_active = true;
  script_state_ = script_state;
  callback_.Reset(script_state->GetIsolate(), callback);
  ScanDocument();
}

void HeliumSelectorTokenCollector::Stop() {
  script_state_ = nullptr;
  callback_.Reset();
  ForgetHistory();
  ClearPending();
  rescan_ = false;
}

void HeliumSelectorTokenCollector::ScanDocument() {
  base::AutoReset<bool> scanning(&scanning_, true);
  for (Element& element :
       ElementTraversal::DescendantsOf(*GetSupplementable())) {
    AddElement(element);
  }
}

void HeliumSelectorTokenCollector::AddElement(const Element& element) {
  if (element.HasID()) {
    AddId(element.GetIdAttribute());
  }

  if (element.IsSVGElement()) {
    AddClassValue(element.getAttribute(html_names::kClassAttr));
  } else if (element.HasClass()) {
    AddClassValue(element.GetClassAttribute());
  }
}

void HeliumSelectorTokenCollector::AddClassValue(const AtomicString& value) {
  if (value.empty() || rescan_) {
    return;
  }

  ForgetHistoryIfFull();
  if (!seen_class_values_.insert(value).is_new_entry) {
    return;
  }

  retained_bytes_ += value.CharactersSizeInBytes();
  SpaceSplitString classes(value);
  for (const AtomicString& name : classes) {
    if (seen_classes_.insert(name).is_new_entry) {
      retained_bytes_ += name.CharactersSizeInBytes();
      Queue(name, false);
    }
  }

  ScheduleDelivery();
}

void HeliumSelectorTokenCollector::AddId(const AtomicString& value) {
  if (value.empty() || rescan_) {
    return;
  }

  ForgetHistoryIfFull();
  if (!seen_ids_.insert(value).is_new_entry) {
    return;
  }

  retained_bytes_ += value.CharactersSizeInBytes();
  Queue(value, true);
  ScheduleDelivery();
}

void HeliumSelectorTokenCollector::Queue(const AtomicString& name, bool is_id) {
  if (rescan_) {
    return;
  }

  const size_t bytes = name.CharactersSizeInBytes();
  pending_.push_back(PendingName{name, is_id});
  pending_bytes_ += bytes;
  if (scanning_) {
    ++scan_backlog_;
    scan_backlog_bytes_ += bytes;
    return;
  }

  if (pending_.size() - scan_backlog_ < kMaxPendingNames &&
      pending_bytes_ - scan_backlog_bytes_ < kMaxPendingBytes) {
    return;
  }

  ClearPending();
  rescan_ = true;
}

void HeliumSelectorTokenCollector::ClearPending() {
  pending_.clear();
  pending_bytes_ = 0;
  scan_backlog_ = 0;
  scan_backlog_bytes_ = 0;
}

void HeliumSelectorTokenCollector::ForgetHistoryIfFull() {
  if (seen_class_values_.size() + seen_classes_.size() + seen_ids_.size() <
          kMaxRetainedNames &&
      retained_bytes_ < kMaxRetainedBytes) {
    return;
  }

  ForgetHistory();
}

void HeliumSelectorTokenCollector::ForgetHistory() {
  seen_class_values_.clear();
  seen_classes_.clear();
  seen_ids_.clear();
  retained_bytes_ = 0;
}

void HeliumSelectorTokenCollector::ScheduleDelivery() {
  if (delivery_scheduled_ || (pending_.empty() && !rescan_)) {
    return;
  }

  delivery_scheduled_ = true;
  GetSupplementable()
      ->GetTaskRunner(TaskType::kInternalDefault)
      ->PostTask(FROM_HERE, BindOnce(&HeliumSelectorTokenCollector::Deliver,
                                     WrapWeakPersistent(this)));
}

void HeliumSelectorTokenCollector::Deliver() {
  delivery_scheduled_ = false;
  if (!script_state_ || !script_state_->ContextIsValid() ||
      callback_.IsEmpty()) {
    return;
  }

  if (rescan_) {
    rescan_ = false;
    ForgetHistory();
    ScanDocument();
  }

  ScriptState::Scope scope(script_state_);
  v8::Isolate* isolate = script_state_->GetIsolate();
  v8::LocalVector<v8::Value> classes(isolate);
  v8::LocalVector<v8::Value> ids(isolate);
  for (wtf_size_t i = 0; i < kMaxBatchNames && !pending_.empty(); ++i) {
    const PendingName pending = pending_.TakeFirst();
    const size_t bytes = pending.name.CharactersSizeInBytes();
    pending_bytes_ -= bytes;
    if (scan_backlog_ > 0) {
      --scan_backlog_;
      scan_backlog_bytes_ -= bytes;
    }

    (pending.is_id ? ids : classes).push_back(V8String(isolate, pending.name));
  }

  v8::Local<v8::Value> argv[] = {
      v8::Array::New(isolate, classes.data(), classes.size()),
      v8::Array::New(isolate, ids.data(), ids.size())};
  v8::TryCatch try_catch(isolate);
  try_catch.SetVerbose(true);
  std::ignore = V8ScriptRunner::CallFunction(
      callback_.Get(isolate), ExecutionContext::From(script_state_),
      v8::Undefined(isolate), std::size(argv), argv, isolate);
  ScheduleDelivery();
}

}  // namespace blink
