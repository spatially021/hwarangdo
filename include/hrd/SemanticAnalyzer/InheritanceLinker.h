#pragma once

#include "hrd/AST/Visitor.h"
#include "hrd/Recover/ILinkerRecover.h"
#include "hrd/SemanticAnalyzer/SymbolTable/SymbolTable.h"
#include "hrd/SemanticAnalyzer/symbol/TypeSymbol.h"
#include "hrd/compiler/CompilerContexts.h"

class InheritanceLinker : public ASTVisitor {

private:
  SymbolTable &table;
  TypeSymbol *&currentType;
  DiagnosticEngine &engine;
  ILinkerRecover recover;

public:
  InheritanceLinker(InheritanceLinkerContext &context);
#define AST_NODE(T) void visit(T *node) override;
#include "../AST/ASTNodeList.def"
#undef AST_NODE
};