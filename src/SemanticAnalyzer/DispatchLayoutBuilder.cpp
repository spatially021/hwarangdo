#include "hrd/SemanticAnalyzer/DispatchLayoutBuilder.h"
#include "hrd/SemanticAnalyzer/symbol/MethodSymbol.h"
#include "hrd/SemanticAnalyzer/symbol/TypeSymbol.h"
#include "hrd/compiler/CompilerContexts.h"

void DispatchLayoutBuilder::run(SymbolRegistry &registry) {
  auto types = registry.getTypes();
  for (auto type : types) {
    if (auto obj = dyn_cast<ObjectType>(type)) {
      build(obj);
    }
  }
}

void DispatchLayoutBuilder::build(ObjectType *type) {
  if (type->dispatchBuilt)
    return;

  if (type->base) {
    build(type->base);

    // 부모의 최종 vtable layout을 그대로 상속
    type->vtable = type->base->vtable;
  }

  for (auto *method : type->getMethods()) {
    // init, extern 등 제외할 대상이 있으면 여기서 걸러냄
    if (!isDispatchMethod(method))
      continue;

    if (method->overrideTarget) {
      size_t slot = method->overrideTarget->virtualSlot;

      method->virtualSlot = slot;
      type->vtable[slot] = method;
    } else {
      size_t slot = type->vtable.size();

      method->virtualSlot = slot;
      type->vtable.push_back(method);
    }
  }

  type->dispatchBuilt = true;
}

bool DispatchLayoutBuilder::isDispatchMethod(MethodSymbol *method) {
  return !method->isExtern && !method->isGenericDecl && !method->isFrame;
}