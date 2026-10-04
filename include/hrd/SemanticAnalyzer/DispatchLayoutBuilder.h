#pragma once

#include "hrd/SemanticAnalyzer/SymbolTable/SymbolRegistry.h"
#include "hrd/SemanticAnalyzer/symbol/MethodSymbol.h"
#include "hrd/SemanticAnalyzer/symbol/TypeSymbol.h"
class DispatchLayoutBuilder {
public:
  void run(SymbolRegistry &registry);

private:
  void build(ObjectType *type);

  bool isDispatchMethod(MethodSymbol *symbol);
};