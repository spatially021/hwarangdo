#include "hrd/AST/Decl.h"
#include "hrd/AST/Expr.h"
#include "hrd/AST/Stmt.h"
#include "hrd/SemanticAnalyzer/MethodBucket.h"
#include "hrd/SemanticAnalyzer/Resolver.h"
#include "hrd/SemanticAnalyzer/ResolverStruct.h"
#include "hrd/SemanticAnalyzer/Scope.h"
#include "hrd/SemanticAnalyzer/symbol/MethodSymbol.h"
#include "hrd/SemanticAnalyzer/symbol/TypeSymbol.h"
#include "hrd/SemanticAnalyzer/symbol/ValueSymbol.h"
#include "hrd/SourceSpan.h"
#include "hrd/diagnostic/DiagnosticCode.hpp"
#include "hrd/util/Error.h"
#include "hrd/util/Helper.h"
#include <cstddef>
#include <string>
#include <utility>
#include <variant>
#include <vector>

inline Expr::Ptr cloneExpr(const Expr::Ptr &expr) {
  return expr ? expr->deepCopy() : nullptr;
}

using GenericSubstitution = unordered_map<GenericParamSymbol *, TypeSymbol *>;

TypeSymbol *
Resolver::substituteGenericType(TypeSymbol *type,
                                const GenericSubstitution &substitution) {

  if (auto *param = dynamic_cast<GenericParamSymbol *>(type)) {
    auto it = substitution.find(param);

    // 현재 문맥에서도 아직 결정되지 않은 generic param이면
    // symbolic 상태 그대로 유지한다.
    if (it == substitution.end()) {
      return param;
    }

    // T -> U 같은 경우도 있을 수 있으므로 재귀적으로 끝까지 따라간다.
    if (it->second == param) {
      return param;
    }

    return substituteGenericType(it->second, substitution);
  }

  if (auto *generic = dynamic_cast<GenericSymbol *>(type)) {
    vector<TypeSymbol *> args;
    args.reserve(generic->args.size());

    bool changed = false;

    for (auto *arg : generic->args) {
      auto *resolved = substituteGenericType(arg, substitution);

      args.push_back(resolved);

      if (resolved != arg) {
        changed = true;
      }
    }

    if (!changed) {
      return generic;
    }

    return table.registry.getOrCreateGeneric(generic->origin, args);
  }

  if (auto *array = dynamic_cast<ArrayTypeSymbol *>(type)) {
    auto *base = substituteGenericType(array->baseType, substitution);

    if (base == array->baseType) {
      return array;
    }

    return table.registry.getOrCreateArray(base, array->sizeValue);
  }

  return type;
}

GenericSubstitution Resolver::makeGenericSubstitution(GenericSymbol *generic) {
  GenericSubstitution substitution;

  if (!generic) {
    return substitution;
  }

  auto *origin = generic->origin;
  auto &params = origin->getGenericParams();

  if (params.size() != generic->args.size()) {
    Error::internal("generic argument count mismatch: " + generic->name);
  }

  // E.T -> int
  for (size_t i = 0; i < params.size(); ++i) {
    substitution.emplace(params[i], generic->args[i]);
  }

  if (auto *obj = dyn_cast<ObjectType>(origin)) {
    for (auto *current = obj; current != nullptr; current = current->base) {
      for (auto &[baseParam, derivedType] : current->genericParamMap) {
        auto *resolved = substituteGenericType(derivedType, substitution);

        auto [it, inserted] = substitution.emplace(baseParam, resolved);

        if (!inserted) {
          it->second = resolved;
        }
      }
    }
  }

  return substitution;
}

GenericSubstitution Resolver::makeMethodSubstitution(MethodSymbol *symbol,
                                                     CallExpr *expr) {
  GenericSubstitution substitution;

  if (symbol == nullptr) {
    return substitution;
  }

  auto &params = symbol->getGenericParams();

  if (params.size() != expr->genericArgs.size()) {
    return substitution;
  }

  for (size_t i = 0; i < params.size(); ++i) {
    substitution.emplace(params[i], expr->genericArgs[i]->resolved);
  }

  return substitution;
}

ResolvedMethod
Resolver::resolveMethodOverload(CallExpr *expr,
                                const vector<MethodSymbol *> &bucket,
                                const vector<Expr *> &args, TypeSymbol *scope) {
  GenericSubstitution typeSubstitution;

  if (auto *generic = dynamic_cast<GenericSymbol *>(scope)) {
    typeSubstitution = makeGenericSubstitution(generic);
  }

  MethodSymbol *reolved = resolveOverload<MethodSymbol>(
      expr->span, bucket, args,

      [](MethodSymbol *m) { return m->params.size(); },

      [&](MethodSymbol *m, size_t i) -> TypeSymbol * {
        auto *type = m->params[i]->typeSymbol;

        if (type == nullptr) {
          Error::internal("method param type is null: " + m->name);
        }
        GenericSubstitution substitution = typeSubstitution;

        auto methodSubstitution = makeMethodSubstitution(m, expr);

        substitution.insert(methodSubstitution.begin(),
                            methodSubstitution.end());

        return substituteGenericType(type, substitution);
      },

      [](MethodSymbol *m, size_t i) {
        return m->params[i]->defaultValue != nullptr;
      },

      "no matching method found", "ambiguous method call");

  auto methodSubstitution = makeMethodSubstitution(reolved, expr);
  typeSubstitution.insert(methodSubstitution.begin(), methodSubstitution.end());
  return {reolved, substituteGenericType(reolved->returnType, typeSubstitution),
          std::move(typeSubstitution)};
}

RuntimeSymbol *
Resolver::resolveRuntimeOverload(SourceSpan span,
                                 const vector<RuntimeSymbol *> &bucket,
                                 const vector<Expr *> &args) {
  return resolveOverload<RuntimeSymbol>(
      span, bucket, args, [](RuntimeSymbol *r) { return r->params.size(); },
      [](RuntimeSymbol *r, size_t i) { return r->params[i]; },
      [](RuntimeSymbol *, size_t) { return false; },
      "no matching runtime method found", "ambiguous runtime method call");
}

void Resolver::checkMethodAccess(CallExpr *expr, MethodSymbol *method,
                                 bool isImplicit) {
  if (isImplicit) {
    return;
  }

  auto isInternalReceiver = [&]() {
    if (expr->receiver == nullptr) {
      return true;
    }

    if (dynamic_cast<SelfExpr *>(expr->receiver.get())) {
      return true;
    }

    if (dynamic_cast<ThisExpr *>(expr->receiver.get())) {
      return true;
    }

    if (dynamic_cast<SuperExpr *>(expr->receiver.get())) {
      return true;
    }

    return false;
  };

  switch (method->modifier) {
  case AModifier::PUBLIC:
    return;

  case AModifier::PROTECTED:
    if (isInternalReceiver()) {
      return;
    }
    {
      auto dia = engine.makeDiagnostic(DiagnosticCode::HRD_S019);
      dia.labels = {
          {expr->span, "protected method accessed here", true},
      };
      dia.notes = {{"protected methods can only be accessed from within the "
                    "declaring type or its derived types"}};
      engine.emit(dia);
      recover.recover();
    }
    return;

  case AModifier::PRIVATE:
    if (isInternalReceiver()) {
      return;
    }
    {
      auto dia = engine.makeDiagnostic(DiagnosticCode::HRD_S020);
      dia.labels = {
          {expr->span, "private method accessed here", true},
      };
      dia.notes = {{"private methods can only be accessed from within the "
                    "declaring type"}};
      engine.emit(dia);
      recover.recover();
    }
    return;
  }
}

template <typename SymbolT, typename ParamCount, typename ParamType,
          typename HasDefault>
SymbolT *Resolver::resolveOverload(SourceSpan span,
                                   const std::vector<SymbolT *> &bucket,
                                   const std::vector<Expr *> &args,
                                   ParamCount paramCount, ParamType paramType,
                                   HasDefault hasDefault,
                                   std::string_view unknownMessage,
                                   std::string_view ambiguousMessage) {

  struct Candidate {
    std::vector<ArgMatchKind> kinds;
    SymbolT *symbol;
  };

  std::vector<Candidate> candidates;

  for (auto *sym : bucket) {
    if (paramCount(sym) != args.size()) {
      continue;
    }

    std::vector<ArgMatchKind> kinds;
    bool viable = true;

    for (size_t i = 0; i < args.size(); ++i) {
      auto kind = matchArgument(args[i], paramType(sym, i), hasDefault(sym, i));

      if (kind == ArgMatchKind::Invalid) {
        viable = false;
        break;
      }

      kinds.push_back(kind);
    }

    if (viable) {
      candidates.push_back({std::move(kinds), sym});
    }
  }

  std::vector<size_t> bestIdx;

  for (size_t i = 0; i < candidates.size(); ++i) {
    bool beaten = false;

    for (size_t j = 0; j < candidates.size(); ++j) {
      if (i == j) {
        continue;
      }

      if (isBetterThan(candidates[j].kinds, candidates[i].kinds)) {
        beaten = true;
        break;
      }
    }

    if (!beaten) {
      bestIdx.push_back(i);
    }
  }

  if (bestIdx.empty()) {
    auto dia = engine.makeDiagnostic(DiagnosticCode::HRD_S031);
    dia.labels = {
        {span, std::string(unknownMessage), true},
    };
    dia.notes = {
        {"the provided argument types do not match any available overload"}};
    engine.emit(dia);
    recover.recover();
  }

  if (bestIdx.size() > 1) {
    auto dia = engine.makeDiagnostic(DiagnosticCode::HRD_S032);
    dia.labels = {
        {span, std::string(ambiguousMessage), true},
    };
    dia.notes = {{"multiple overloads match the provided arguments"}};
    engine.emit(dia);
    recover.recover();
  }

  return candidates[bestIdx[0]].symbol;
}

void Resolver::resolveInit(CallExpr *expr) {
  auto *type = dyn_cast<ObjectType>(table.getType(expr->methodName));
  if (type == nullptr) {
    Error::internal("expect object");
  }

  std::vector<Expr *> args;
  for (auto &a : expr->arguments) {
    a->accept(this);
    args.push_back(a.get());
  }

  auto &bucket = type->inits;

  if (bucket.empty()) {
    if (args.empty()) {
      if (expr->resolvedGenericParams.empty()) {
        expr->resolvedType = type;
      } else {
        expr->resolvedType = table.registry.getOrCreateGeneric(
            type, expr->resolvedGenericParams);
        expr->resolvedGenericParams.clear();
      }
      return;
    }
    auto dia = engine.makeDiagnostic(DiagnosticCode::HRD_S021);
    dia.labels = {
        {expr->span, "cannot find a matching init declaration", true},
    };
    dia.notes = {{"no init declaration accepts the provided argument types"}};
    engine.emit(dia);
    recover.recover();
  }

  if (expr->resolvedGenericParams.empty()) {
    expr->resolvedType = type;
  } else {
    expr->resolvedType =
        table.registry.getOrCreateGeneric(type, expr->resolvedGenericParams);
    expr->resolvedGenericParams.clear();
  }

  auto resolved = resolveMethodOverload(expr, bucket, args, expr->resolvedType);
  auto best = resolved.method;
  for (size_t i = 0; i < best->params.size(); ++i) {
    if (auto value =
            dynamic_cast<DefaultValueExpr *>(expr->arguments[i].get())) {

      value->resolved =
          Helper::resolveDefaultExpr(best->params[i]->defaultValue);
    }
  }

  expr->resolved = best;
}

void Resolver::ResolveEnumVariant(CallExpr *expr) {

  EnumVariantSymbol *variant = nullptr;
  if (auto e = get_if<EnumVariantSymbol *>(&expr->resolved)) {
    variant = *e;
  } else {
    Error::internal(expr->span, "illegal symbol kindi");
  }

  if (!expr->receiver || !expr->receiver->resolvedType) {
    Error::internal(expr->span, "unresolved enum receiver type");
  }

  auto type = expr->receiver->resolvedType;
  GenericSubstitution substitution;
  if (auto generic = dyn_cast<GenericSymbol>(type)) {
    substitution = makeGenericSubstitution(generic);
  }
  if (expr->arguments.size() > 1) {
    auto dia = engine.makeDiagnostic(DiagnosticCode::HRD_S022);
    dia.labels = {
        {expr->span, "only one payload is allowed", true},
    };
    dia.notes = {{"enum variants can contain at most one payload"}};
    engine.emit(dia);
    recover.recover();
  }

  if (expr->arguments.size() == 1) {
    auto *arg = expr->arguments[0].get();
    arg->accept(this);

    if (!arg->resolvedType) {
      Error::internal(arg->span, "unresolved payload type");
    }

    if (variant->payloadType == nullptr) {
      auto dia = engine.makeDiagnostic(DiagnosticCode::HRD_S023);
      dia.labels = {
          {expr->span, "this variant has no payload", true},
      };
      dia.notes = {{"this enum variant is declared without a payload"}};
      engine.emit(dia);
      recover.recover();
    }

    {
      TypeSymbol *payloadType = variant->payloadType;
      if (!substitution.empty()) {
        payloadType = substituteGenericType(payloadType, substitution);
      }
      if (payloadType->kind == TypeKind::CLASS) {
        auto dia = engine.makeDiagnostic(DiagnosticCode::HRD_S016);

        dia.labels = {
            {expr->span, "entity type used here", true},
        };

        dia.notes = {
            {"enum variant payloads cannot contain entity types"},
        };

        engine.emit(dia);
        recover.recover();
      }
      if (!isAssignable(payloadType, arg->resolvedType)) {
        auto dia = engine.makeDiagnostic(DiagnosticCode::HRD_S024);
        dia.labels = {
            {expr->span, "expected payload of a different type", true},
        };
        dia.notes = {
            {"the payload type must match the type declared by the enum "
             "variant"}};
        engine.emit(dia);
        recover.recover();
      }
      arg->resolvedType = implicitCasting(arg, payloadType).first;
    }
  } else {
    if (variant->payloadType != nullptr) {
      auto dia = engine.makeDiagnostic(DiagnosticCode::HRD_S025);
      dia.labels = {
          {expr->span, "missing payload", true},
      };
      dia.notes = {{"this enum variant must be constructed with a payload"}};
      engine.emit(dia);
      recover.recover();
    }
  }
  expr->resolvedType = type;
}

void Resolver::resolveCall(CallExpr *expr, TypeSymbol *scope, bool isImplict) {
  MethodBucket result = getMethodBucket(expr->methodName, scope, false);
  switch (result.kind) {

  case NotFound: {
    auto dia = engine.makeDiagnostic(DiagnosticCode::HRD_S027);
    dia.labels = {
        {expr->span, "unknown method called here", true},
    };
    dia.notes = {{"the target type does not declare a method with this name"}};
    engine.emit(dia);
    recover.recover();
    return;
  }
  case InstanceMethodAsStatic: {
    auto dia = engine.makeDiagnostic(DiagnosticCode::HRD_S135);
    dia.labels = {
        {expr->span, "this static method is being called through an instance",
         true},
    };
    dia.notes = {
        "static methods do not use an instance receiver",
    };
    dia.helps = {
        "call this method through its declaring type instead",
    };
    engine.emit(dia);
    recover.recover();
    return;
  }
  case StaticMethodAsInstance: {
    auto dia = engine.makeDiagnostic(DiagnosticCode::HRD_S136);
    dia.labels = {
        {expr->span, "this instance method is being called without an instance",
         true},
    };
    dia.notes = {
        "instance methods require a receiver to provide 'self'",
    };
    dia.helps = {
        "call this method through an instance of its declaring type",
    };
    engine.emit(dia);
    recover.recover();
    return;
  }
  case None:
    break;
  }

  std::vector<Expr *> args;
  for (auto &a : expr->arguments) {
    a->accept(this);
    args.push_back(a.get());
  }

  auto resolved = resolveMethodOverload(expr, *result.bucket, args, scope);
  auto best = resolved.method;
  checkMethodAccess(expr, best, isImplict);

  expr->resolved = best;

  if (best->returnType == nullptr) {
    Error::internal(expr->span, "methodSymbol's returnType is nullptr");
  }

  for (size_t i = 0; i < best->params.size(); ++i) {
    if (auto value =
            dynamic_cast<DefaultValueExpr *>(expr->arguments[i].get())) {
      value->resolved =
          Helper::resolveDefaultExpr(best->params[i]->defaultValue);
    }
  }

  expr->resolvedType = resolved.returnType;
  expr->substitution = std::move(resolved.substitution);
}

int Resolver::rankOf(const ArgMatchKind &kind) {
  switch (kind) {
  case ArgMatchKind::Exact:
  case ArgMatchKind::DefaultArg:
    return 0;
  case ArgMatchKind::ImplicitCast:
    return 1;
  case ArgMatchKind::Invalid:
    return 999;
  }
  return 999;
}

bool Resolver::isBetterThan(const vector<ArgMatchKind> &a,
                            const vector<ArgMatchKind> &b) {
  bool better = false;
  for (size_t i = 0; i < a.size(); ++i) {
    int ar = rankOf(a[i]);
    int br = rankOf(b[i]);
    if (ar > br) {
      return false; // 한 위치라도 더 나쁘면 우세 아님
    }
    if (ar < br) {
      better = true;
    }
  }

  return better;
}

ArgMatchKind Resolver::matchType(TypeSymbol *arg, TypeSymbol *param) {
  if (arg == param) {
    return ArgMatchKind::Exact;
  }

  if (Helper::canImplicitlyConvert(arg, param).first) {
    return ArgMatchKind::ImplicitCast;
  }

  return ArgMatchKind::Invalid;
}

ArgMatchKind Resolver::matchArgument(Expr *arg, TypeSymbol *param,
                                     bool hasInit) {
  if (dynamic_cast<DefaultValueExpr *>(arg)) {
    return hasInit ? ArgMatchKind::DefaultArg : ArgMatchKind::Invalid;
  }

  if (auto *lit = dynamic_cast<LiteralExpr *>(arg)) {
    if (arg->resolvedType == param) {
      return ArgMatchKind::Exact;
    }

    if (canImplicitlyLiteralConvert(lit, param).first) {
      return ArgMatchKind::ImplicitCast;
    }

    return ArgMatchKind::Invalid;
  }
  if (auto unary = dynamic_cast<UnaryExpr *>(arg)) {
    return matchArgument(unary->right.get(), param, hasInit);
  }

  return matchType(arg->resolvedType, param);
}

bool Resolver::tryResolveRuntime(CallExpr *expr) {
  if (expr->receiver == nullptr) {
    return false;
  }

  auto *name = dynamic_cast<NameExpr *>(expr->receiver.get());
  if (name == nullptr) {
    return false;
  }

  auto ns = table.registry.getRuntime(name->name);
  if (!ns.has_value()) {
    return false;
  }
  auto it = ns.value().functions.find(expr->methodName);
  if (it == ns.value().functions.end()) {
    auto dia = engine.makeDiagnostic(DiagnosticCode::HRD_S026);
    dia.labels = {
        {expr->span, "unknown runtime method called here", true},
    };
    engine.emit(dia);
    recover.recover();
  }

  std::vector<Expr *> args;
  for (auto &a : expr->arguments) {
    a->accept(this);
    args.push_back(a.get());
  }

  auto *best = resolveRuntimeOverload(expr->span, it->second, args);

  expr->resolved = best;
  expr->resolvedType = best->returnType;

  return true;
}

void Resolver::ResolveStaticMethod(CallExpr *expr, TypeSymbol *scope) {
  MethodBucket result = getMethodBucket(expr->methodName, scope, true);
  switch (result.kind) {

  case NotFound: {
    auto dia = engine.makeDiagnostic(DiagnosticCode::HRD_S027);
    dia.labels = {
        {expr->span, "unknown method called here", true},
    };
    dia.notes = {{"the target type does not declare a method with this name"}};
    engine.emit(dia);
    recover.recover();
    return;
  }
  case InstanceMethodAsStatic: {
    auto dia = engine.makeDiagnostic(DiagnosticCode::HRD_S135);
    dia.labels = {
        {expr->span, "this static method is being called through an instance",
         true},
    };
    dia.notes = {
        "static methods do not use an instance receiver",
    };
    dia.helps = {
        "call this method through its declaring type instead",
    };
    engine.emit(dia);
    recover.recover();
    return;
  }
  case StaticMethodAsInstance: {
    auto dia = engine.makeDiagnostic(DiagnosticCode::HRD_S136);
    dia.labels = {
        {expr->span, "this instance method is being called without an instance",
         true},
    };
    dia.notes = {
        "instance methods require a receiver to provide 'self'",
    };
    dia.helps = {
        "call this method through an instance of its declaring type",
    };
    engine.emit(dia);
    recover.recover();
    return;
  }
  case None:
    break;
  }

  std::vector<Expr *> args;
  for (auto &a : expr->arguments) {
    a->accept(this);
    args.push_back(a.get());
  }

  auto resolved = resolveMethodOverload(expr, *result.bucket, args, scope);
  auto best = resolved.method;
  checkMethodAccess(expr, best, false);

  expr->resolved = best;
  expr->isStatic = true;

  if (best->returnType == nullptr) {
    Error::internal(expr->span, "methodSymbol's returnType is nullptr");
  }

  for (size_t i = 0; i < best->params.size(); ++i) {
    if (auto value =
            dynamic_cast<DefaultValueExpr *>(expr->arguments[i].get())) {
      value->resolved =
          Helper::resolveDefaultExpr(best->params[i]->defaultValue);
    }
  }

  expr->resolvedType = resolved.returnType;
  expr->substitution = std::move(resolved.substitution);
}

void Resolver::visit(CallExpr *expr) {
  if (expr->callType != CallExpr::CallType::UNRESOLVED) {
    return;
  }

  for (auto &g : expr->genericArgs) {
    g->accept(this);

    if (g->resolved == nullptr) {
      Error::internal(g->span, "generic method argument was not resolved");
    }
    expr->resolvedGenericParams.push_back(g->resolved);
  }

  if (tryResolveRuntime(expr)) {
    expr->callType = CallExpr::CallType::RUNTIME_CALL;
    return;
  }

  // 1. receiver 없는 호출
  if (expr->receiver == nullptr) {

    if (table.isType(expr->methodName)) {
      expr->callType = CallExpr::CallType::INIT_CALL;
      resolveInit(expr);
      return;
    }

    auto result = getMethodBucket(expr->methodName, currentType, false);

    if (result.kind != NotFound) {
      expr->callType = CallExpr::CallType::FUNC_CALL;
      resolveCall(expr, currentType, true);
      return;
    }

    auto dia = engine.makeDiagnostic(DiagnosticCode::HRD_S027);
    dia.labels = {
        {expr->span, "unknown method called here", true},
    };
    dia.notes = {{"the target type does not declare a method with this name"}};
    engine.emit(dia);
    recover.recover();
  }

  // 2. receiver 해석
  expr->receiver->accept(this);
  if (isTypeReceiver(expr->receiver.get())) {
    if (auto en = dyn_cast<EnumType>(expr->receiver->resolvedType)) {
      auto it = en->variantMap.find(expr->methodName);
      if (it == en->variantMap.end()) {
        auto dia = engine.makeDiagnostic(DiagnosticCode::HRD_S028);
        dia.labels = {
            {expr->span, "unknown variant referenced here", true},
        };
        dia.notes = {
            {"the target enum does not declare a variant with this name"}};
        engine.emit(dia);
        recover.recover();
      }

      expr->callType = CallExpr::CallType::PAYLOAD_CALL;
      expr->resolved = it->second;
      ResolveEnumVariant(expr);
      return;
    } else if (expr->receiver->resolvedType->kind == TypeKind::CLASS ||
               expr->receiver->resolvedType->kind == TypeKind::STRUCT) {

      expr->callType = CallExpr::CallType::FUNC_CALL;
      ResolveStaticMethod(expr, expr->receiver->resolvedType);
      return;
    } else {
      if (auto gen = dyn_cast<GenericSymbol>(expr->receiver->resolvedType)) {
        if (auto enu = dyn_cast<EnumType>(gen->origin)) {
          auto it = enu->variantMap.find(expr->methodName);
          if (it == enu->variantMap.end()) {
            auto dia = engine.makeDiagnostic(DiagnosticCode::HRD_S028);
            dia.labels = {
                {expr->span, "unknown variant referenced here", true},
            };
            dia.notes = {
                {"the target enum does not declare a variant with this name"}};
            engine.emit(dia);
            recover.recover();
          }

          expr->callType = CallExpr::CallType::PAYLOAD_CALL;
          expr->resolved = it->second;
          ResolveEnumVariant(expr);
          return;
        }

        if (gen->origin->kind == TypeKind::CLASS ||
            gen->origin->kind == TypeKind::STRUCT) {

          expr->callType = CallExpr::CallType::FUNC_CALL;
          ResolveStaticMethod(expr, expr->receiver->resolvedType);
          return;
        }
      }
      Error::internal("illegal call kind");
    }
  } else {
    auto *ownerType = expr->receiver->resolvedType;
    if (ownerType == nullptr) {
      Error::internal(expr->span, "unresolved type");
    }

    if (auto g = dynamic_cast<GenericSymbol *>(ownerType)) {
      if (g->origin == table.registry.getHandle()) {
        auto dia = engine.makeDiagnostic(DiagnosticCode::HRD_S030);
        dia.labels = {
            {expr->span, "cannot access member of handle type", true},
        };
        dia.notes = {
            {"dereference or resolve the handle before accessing members"}};
        engine.emit(dia);
        recover.recover();
      }
    }

    if (expr->methodName == "init") {
      if (dynamic_cast<SuperExpr *>(expr->receiver.get())) {
        expr->callType = CallExpr::CallType::SUPER_INIT_CALL;
        resolveSuperInit(expr);
        return;
      } else {

        auto dia = engine.makeDiagnostic(DiagnosticCode::HRD_P022);
        dia.labels = {
            {expr->span, "init can only be called through 'super'", true},
        };
        dia.notes = {
            "init methods are invoked only as part of instance construction",
        };
        dia.helps = {
            "construct the type instead of calling its init method directly",
        };
        recover.recover();
        return;
      }
    }

    expr->callType = CallExpr::CallType::FUNC_CALL;
    resolveCall(expr, ownerType);
    return;
  }

  Error::internal(expr->span, "unresolved call receiver");
}

MethodBucket Resolver::getMethodBucket(str name, TypeSymbol *scope,
                                       bool isStatic) {

  if (auto gen = dyn_cast<GenericSymbol>(scope)) {
    scope = gen->origin;
  }

  auto *obj = dyn_cast<ObjectType>(scope);
  if (obj == nullptr) {
    return {nullptr, NotFound};
  }

  /*
   * 일반 상속 메서드는 이미 methodMap에 반영되어 있지만
   * generic declaration은 specialization 전까지 원본 선언을 유지하므로
   * 부모 체인에서 찾아 현재 overload bucket에 추가한다.
   */
  std::vector<MethodSymbol *> inheritedGenericMethods;

  for (auto *base = obj->base; base != nullptr; base = base->base) {
    auto it = base->methodMap.find(name);

    if (it == base->methodMap.end()) {
      continue;
    }

    for (auto *method : it->second) {
      if (!method->isGenericDecl) {
        continue;
      }

      bool duplicated = false;

      /*
       * 부모가 여러 단계일 경우 같은 MethodSymbol이 이미 상속되어
       * 있을 가능성을 막는다.
       */
      auto current = obj->methodMap.find(name);

      if (current != obj->methodMap.end()) {
        for (auto *existing : current->second) {
          if (existing == method) {
            duplicated = true;
            break;
          }
        }
      }

      if (!duplicated) {
        for (auto *existing : inheritedGenericMethods) {
          if (existing == method) {
            duplicated = true;
            break;
          }
        }
      }

      if (!duplicated) {
        inheritedGenericMethods.push_back(method);
      }
    }
  }

  /*
   * MethodBucket은 vector의 주소를 반환하므로 임시 vector를 반환하면 안 된다.
   * 실제 ObjectType의 methodMap에 병합해서 수명을 보장한다.
   */
  if (!inheritedGenericMethods.empty()) {
    auto it = obj->methodMap.find(name);

    if (it == obj->methodMap.end()) {
      it = obj->methodMap.emplace(name, std::vector<MethodSymbol *>{}).first;
    }

    for (auto *method : inheritedGenericMethods) {
      it->second.push_back(method);
    }
  }

  auto sIt = obj->staticMethodMap.find(name);
  auto iIt = obj->methodMap.find(name);

  if (isStatic) {
    if (sIt != obj->staticMethodMap.end()) {
      return {&sIt->second, None};
    }

    if (iIt != obj->methodMap.end()) {
      return {&iIt->second, InstanceMethodAsStatic};
    }

    return {nullptr, NotFound};
  }

  if (iIt != obj->methodMap.end()) {
    return {&iIt->second, None};
  }

  if (sIt != obj->staticMethodMap.end()) {
    return {&sIt->second, StaticMethodAsInstance};
  }

  return {nullptr, NotFound};
}

void Resolver::resolveSuperInit(CallExpr *expr) {
  auto *own = dyn_cast<ObjectType>(currentType);
  if (own == nullptr) {
    Error::internal("expect object");
  }

  if (own->base == nullptr) {
    auto dia = engine.makeDiagnostic(DiagnosticCode::HRD_S145);
    dia.labels = {
        {expr->span, "this base initializer has no base class to initialize",
         true},
    };
    dia.notes = {
        "base initialization is only valid for types that inherit from another "
        "class",
    };
    dia.helps = {
        "remove this base initializer or declare a base class",
    };

    engine.emit(dia);
    recover.recover();
  }

  auto base = own->base;

  std::vector<Expr *> args;
  for (auto &a : expr->arguments) {
    a->accept(this);
    args.push_back(a.get());
  }

  auto &bucket = base->inits;

  if (bucket.empty()) {
    if (args.empty()) {
      expr->resolvedType = base;
      return;
    }
    auto dia = engine.makeDiagnostic(DiagnosticCode::HRD_S021);
    dia.labels = {
        {expr->span, "cannot find a matching init declaration", true},
    };
    dia.notes = {{"no init declaration accepts the provided argument types"}};
    engine.emit(dia);
    recover.recover();
  }

  if (expr->resolvedGenericParams.empty()) {
    expr->resolvedType = base;
  } else {
    expr->resolvedType =
        table.registry.getOrCreateGeneric(base, expr->resolvedGenericParams);
    expr->resolvedGenericParams.clear();
  }

  auto resolved = resolveMethodOverload(expr, bucket, args, expr->resolvedType);
  auto best = resolved.method;
  for (size_t i = 0; i < best->params.size(); ++i) {
    if (auto value =
            dynamic_cast<DefaultValueExpr *>(expr->arguments[i].get())) {

      value->resolved =
          Helper::resolveDefaultExpr(best->params[i]->defaultValue);
    }
  }

  expr->resolved = best;
}
