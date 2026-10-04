#include "hrd/SemanticAnalyzer/LayoutBuilder.h"
#include "hrd/SemanticAnalyzer/SymbolTable/SymbolRegistry.h"
#include "hrd/SemanticAnalyzer/symbol/TypeSymbol.h"
#include "hrd/util/Error.h"

void LayoutBuilder::build(SymbolRegistry &r) {
  this->registry = &r;

  for (auto *type : r.getTypes()) {
    if (auto *obj = dyn_cast<ObjectType>(type)) {
      buildLayout(obj);
    }
  }

  this->registry = nullptr;
}

void LayoutBuilder::buildLayout(ObjectType *type) {
  if (isVisited(type)) {
    return;
  }

  if (type->base != nullptr) {
    buildLayout(type->base);

    for (const auto &field : type->base->layoutFields) {
      auto *resolvedType =
          resolveInheritedType(field.type, type->genericParamMap);

      type->layoutFields.push_back({
          field.symbol,
          resolvedType,
      });
    }
  }

  /*
   * 자신의 필드는 이미 현재 ObjectType의 generic context에 있으므로
   * 별도 치환 없이 원본 타입을 넣는다.
   */
  for (auto *field : type->fields) {
    type->layoutFields.push_back({
        field,
        field->typeSymbol,
    });
  }

  visited.emplace(type);
}

TypeSymbol *LayoutBuilder::resolveInheritedType(
    TypeSymbol *type,
    const std::unordered_map<GenericParamSymbol *, GenericParamSymbol *> &map) {

  if (type == nullptr) {
    Error::internal("null type in inherited layout");
  }

  /*
   * A::T -> B::T
   */
  if (auto *param = dyn_cast<GenericParamSymbol>(type)) {
    auto it = map.find(param);

    if (it == map.end()) {
      Error::internal("fail to resolve inherited generic parameter: " +
                      param->name);
    }

    return it->second;
  }

  /*
   * Foo<A::T> -> Foo<B::T>
   */
  if (auto *generic = dyn_cast<GenericSymbol>(type)) {
    std::vector<TypeSymbol *> args;
    args.reserve(generic->args.size());

    bool changed = false;

    for (auto *arg : generic->args) {
      auto *resolved = resolveInheritedType(arg, map);
      args.push_back(resolved);

      if (resolved != arg) {
        changed = true;
      }
    }

    if (!changed) {
      return generic;
    }

    return registry->getOrCreateGeneric(generic->origin, args);
  }

  /*
   * A::T[N] -> B::T[N]
   */
  if (auto *array = dyn_cast<ArrayTypeSymbol>(type)) {
    auto *base = resolveInheritedType(array->baseType, map);

    if (base == array->baseType) {
      return array;
    }

    return registry->getOrCreateArray(base, array->sizeValue);
  }

  /*
   * 일반 concrete type은 그대로.
   */
  return type;
}

bool LayoutBuilder::isVisited(ObjectType *type) const {
  return visited.find(type) != visited.end();
}