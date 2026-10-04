#pragma once

#include "hrd/AST/Decl.h"
#include "hrd/AST/Stmt.h"
#include "hrd/AST/Visitor.h"
#include "hrd/Recover/BuilderRecover.h"
#include "hrd/SemanticAnalyzer/SymbolTable/SymbolTable.h"
#include "hrd/SemanticAnalyzer/symbol/GenericOwner.h"
#include "hrd/compiler/CompilerContexts.h"
#include "hrd/diagnostic/DiagnosticEngine.h"
#include <cassert>
#include <memory>

class Builder : public ASTVisitor {
public:
  SymbolTable &table;
  TypeSymbol *&currentType;
  unique_ptr<Scope> rootScope = make_unique<Scope>();
  DiagnosticEngine &engine;
  Builder(BuilderContext &context);

#define AST_NODE(T) void visit(T *node) override;
#include "../AST/ASTNodeList.def"
#undef AST_NODE

  void linkRoot(bool isCompile);

private:
  unique_ptr<TypeSymbol> topLevel;
  void extracted();
  void buildMain(ClassDecl *decl);
  void addGenericParam(TypeName &type, GenericOnwer *owner);
  void addGenericParam(vector<GenericParamDecl> &params, GenericOnwer *owner);
  void checkGenericShadowing(vector<GenericParamDecl> &params);
  BuilderRecover recover;
};
