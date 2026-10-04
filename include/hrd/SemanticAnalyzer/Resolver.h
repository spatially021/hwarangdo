#pragma once

#include "hrd/AST/ASTNode.h"
#include "hrd/AST/CaseAble.h"
#include "hrd/AST/Expr.h"
#include "hrd/AST/Visitor.h"
#include "hrd/Recover/ResolverRecover.h"
#include "hrd/SemanticAnalyzer/MethodBucket.h"
#include "hrd/SemanticAnalyzer/ResolvedLit.h"
#include "hrd/SemanticAnalyzer/ResolverStruct.h"
#include "hrd/SemanticAnalyzer/Scope.h"
#include "hrd/SemanticAnalyzer/SymbolTable/SymbolTable.h"
#include "hrd/SemanticAnalyzer/symbol/MethodSymbol.h"
#include "hrd/SemanticAnalyzer/symbol/Symbol.h"
#include "hrd/SemanticAnalyzer/symbol/TypeSymbol.h"
#include "hrd/SemanticAnalyzer/symbol/ValueSymbol.h"
#include "hrd/SourceSpan.h"
#include "hrd/compiler/CompilerContexts.h"
#include "hrd/diagnostic/DiagnosticEngine.h"
#include "hrd/enums/Argument.h"
#include "hrd/enums/Casting.h"
#include "hrd/util/TypeResolver.h"
#include <cassert>
#include <vector>

class SymbolTable;

class Resolver : public ASTVisitor {
  using str = string const &;

public:
  SymbolTable &table;
  TypeSymbol *&currentType;
  MethodSymbol *currentMethod = nullptr;
  CaseAble *currentSwitch = nullptr;
  Case *currentCase = nullptr;
  DiagnosticEngine &engine;
  ResolverRecover recover;
  TypeResolverContext typeContext;

  Resolver(ResolverContext &context);
#define AST_NODE(T) void visit(T *node) override;
#include "../AST/ASTNodeList.def"
#undef AST_NODE

  // util function

  ValueSymbol *resolveValue(str name);
  ValueSymbol *lookLocalValue(str name, Scope *localScope);

  ResolvedLit resolveLitFloat(LiteralExpr *expr);
  ResolvedLit resolveChar(LiteralExpr *expr);
  ResolvedLit resolveString(LiteralExpr *expr);

private:
  Scope *currentSelf = nullptr;
  Scope *currentBase = nullptr;
  bool tryResolveRuntime(CallExpr *expr);
  void ResolveEnumVariant(CallExpr *expr);
  void resolveCall(CallExpr *expr, TypeSymbol *scope, bool isImplict = false);
  void resolveInit(CallExpr *expr);
  void resolveCasePayload(CallExpr *expr);
  void ResolveStaticMethod(CallExpr *expr, TypeSymbol *scope);
  void resolveSuperInit(CallExpr *expr);
  ArgMatchKind matchArgument(Expr *arg, TypeSymbol *param,
                             bool hasInit = false);
  int rankOf(const ArgMatchKind &kind);

  bool isBetterThan(const vector<ArgMatchKind> &a,
                    const vector<ArgMatchKind> &b);

  bool isAssignable(TypeSymbol *from, TypeSymbol *to);
  bool isBinaryOperatalbe(Operator op, TypeSymbol *left, TypeSymbol *right);
  bool isCmpable(TypeSymbol *left, TypeSymbol *right);
  pair<TypeSymbol *, CastingResultKind>
  binaryResult(Operator op, TypeSymbol *left, TypeSymbol *right);
  bool isCastable(TypeSymbol *from, TypeSymbol *to);
  pair<TypeSymbol *, CastingResultKind> binaryCasting(TypeSymbol *from,
                                                      TypeSymbol *to);
  [[noreturn]]
  void unmatchSymbol(Symbol *symbol);
  vector<TypeSymbol *> getPromotionCandidates(TypeSymbol *left,
                                              TypeSymbol *right);

  using GenericSubstitution = unordered_map<GenericParamSymbol *, TypeSymbol *>;
  TypeSymbol *substituteGenericType(TypeSymbol *type,
                                    const GenericSubstitution &substitution);
  GenericSubstitution makeGenericSubstitution(GenericSymbol *generic);
  GenericSubstitution makeMethodSubstitution(MethodSymbol *generic,
                                             CallExpr *expr);

  // pair<bool, CastingResultKind> canImplicitlyConvert(TypeSymbol *from,
  //                                                    TypeSymbol *to);
  pair<bool, CastingResultKind> canImplicitlyLiteralConvert(LiteralExpr *from,
                                                            TypeSymbol *to);
  pair<TypeSymbol *, CastingResultKind> implicitCasting(Expr *from,
                                                        TypeSymbol *to);

  void castFail(CastingResultKind kind, SourceSpan &span);

  void inferencePrim(TypeNode *decl, TypeSymbol *expr);
  void convertLit(LiteralExpr *lit, TypeNode *type);
  inline bool canPlaceView(Expr::Ptr expr) {
    if (expr->kind == NKind::SPAWN_EXPR || expr->kind == NKind::ASSIGN_EXPR) {
      return false;
    }
    return true;
  }

  inline bool isLit(Expr::Ptr expr) {
    auto t = expr->resolvedType;
    return isa<IntType>(t) || isa<FloatType>(t) || isa<BoolType>(t) ||
           isa<StringType>(t) || isa<CharType>(t);
  }

  ValueSymbol *lookupEnumVariant(EnumType *enumType, const string &name,
                                 SourceSpan &token);
  TypeSymbol *getTargetType();

  inline bool isTypeReceiver(Expr *expr) {
    if (auto name = dynamic_cast<NameExpr *>(expr)) {
      return name->resolved->type == Symbol::SymbolType::TYPE;
    }
    return false;
  }
  llvm::APInt resolveFixedArraySize(Expr *expr);

  // pair<bool, MethodSymbol *> lookupMethod(str name, Scope *scope,
  //                                         vector<TypeSymbol *> args);
  pair<bool, MethodSymbol *> lookupInit(TypeSymbol *type,
                                        const vector<TypeSymbol *> &args);

private:
  ResolvedMethod resolveMethodOverload(CallExpr *expr,
                                       const vector<MethodSymbol *> &bucket,
                                       const vector<Expr *> &args,
                                       TypeSymbol *scope);
  RuntimeSymbol *resolveRuntimeOverload(SourceSpan span,
                                        const vector<RuntimeSymbol *> &bucket,
                                        const vector<Expr *> &args);

  struct OverloadContext {};
  template <typename SymbolT, typename ParamCount, typename ParamType,
            typename HasDefault>
  SymbolT *
  resolveOverload(SourceSpan span, const std::vector<SymbolT *> &bucket,
                  const std::vector<Expr *> &args, ParamCount paramCount,
                  ParamType paramType, HasDefault hasDefault,
                  std::string_view unknownMessage,
                  std::string_view ambiguousMessage);

  void checkMethodAccess(CallExpr *expr, MethodSymbol *method, bool isImplicit);

  MethodBucket getMethodBucket(str name, TypeSymbol *scope, bool isStatic);
  bool isEntityType(TypeSymbol *type);
  ArgMatchKind matchType(TypeSymbol *arg, TypeSymbol *param);

  void checkSwitchValue(CaseAble *expr, SourceSpan &span);

  EnumType *getEnumType(TypeSymbol *type);

  vector<MethodSymbol *> *findInheritedMethod(ObjectType *base,
                                              const string &name);
};
