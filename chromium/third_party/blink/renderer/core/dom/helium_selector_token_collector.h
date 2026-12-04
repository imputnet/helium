// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef THIRD_PARTY_BLINK_RENDERER_CORE_DOM_HELIUM_SELECTOR_TOKEN_COLLECTOR_H_
#define THIRD_PARTY_BLINK_RENDERER_CORE_DOM_HELIUM_SELECTOR_TOKEN_COLLECTOR_H_

#include "third_party/blink/renderer/core/core_export.h"
#include "third_party/blink/renderer/core/execution_context/execution_context_lifecycle_observer.h"
#include "third_party/blink/renderer/platform/bindings/trace_wrapper_v8_reference.h"
#include "third_party/blink/renderer/platform/heap/garbage_collected.h"
#include "third_party/blink/renderer/platform/heap/member.h"
#include "third_party/blink/renderer/platform/supplementable.h"
#include "third_party/blink/renderer/platform/wtf/deque.h"
#include "third_party/blink/renderer/platform/wtf/hash_set.h"
#include "third_party/blink/renderer/platform/wtf/text/atomic_string.h"
#include "third_party/blink/renderer/platform/wtf/text/atomic_string_hash.h"
#include "v8/include/v8-forward.h"

namespace blink {

class Document;
class Element;
class ScriptState;
class SecurityOrigin;

class CORE_EXPORT HeliumSelectorTokenCollector final
    : public GarbageCollected<HeliumSelectorTokenCollector>,
      public Supplement<Document>,
      public ExecutionContextLifecycleObserver {
 public:
  static const char kSupplementName[];

  static void DidChangeClass(Element&, const AtomicString& value);
  static void DidChangeId(Element&, const AtomicString& value);
  static void DidInsertElement(Element&);
  static void InstallIfAllowed(ScriptState*, const SecurityOrigin*);

  explicit HeliumSelectorTokenCollector(Document&);

  void Trace(Visitor*) const override;
  void ContextDestroyed() override;

 private:
  static HeliumSelectorTokenCollector* ActiveFor(Element&);
  static void Observe(const v8::FunctionCallbackInfo<v8::Value>&);

  void Start(ScriptState*, v8::Local<v8::Function>);
  void Stop();
  void ScanDocument();
  void AddElement(const Element&);
  void AddClassValue(const AtomicString&);
  void AddId(const AtomicString&);
  void Queue(const AtomicString&, bool is_id);
  void ClearPending();
  void ForgetHistoryIfFull();
  void ForgetHistory();
  void ScheduleDelivery();
  void Deliver();

  struct PendingName {
    AtomicString name;
    bool is_id;
  };

  Member<ScriptState> script_state_;
  TraceWrapperV8Reference<v8::Function> callback_;
  HashSet<AtomicString> seen_class_values_;
  HashSet<AtomicString> seen_classes_;
  HashSet<AtomicString> seen_ids_;
  Deque<PendingName> pending_;
  size_t retained_bytes_ = 0;
  size_t pending_bytes_ = 0;
  wtf_size_t scan_backlog_ = 0;
  size_t scan_backlog_bytes_ = 0;
  bool delivery_scheduled_ = false;
  bool rescan_ = false;
  bool scanning_ = false;
};

}  // namespace blink

#endif  // THIRD_PARTY_BLINK_RENDERER_CORE_DOM_HELIUM_SELECTOR_TOKEN_COLLECTOR_H_
