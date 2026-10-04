#pragma once

#include "hrd/SemanticAnalyzer/SymbolTable/SymbolRegistry.h"
#include "hrd/SemanticAnalyzer/symbol/TypeSymbol.h"

#include <unordered_map>
#include <unordered_set>

class LayoutBuilder {
private:
  SymbolRegistry *registry = nullptr;
  std::unordered_set<ObjectType *> visited;

  void buildLayout(ObjectType *type);

  TypeSymbol *resolveInheritedType(
      TypeSymbol *type,
      const std::unordered_map<GenericParamSymbol *, GenericParamSymbol *>
          &map);

  bool isVisited(ObjectType *type) const;

public:
  void build(SymbolRegistry &registry);
};