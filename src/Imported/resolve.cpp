#include "hrd/AST/ASTNode.h"
#include "hrd/AST/Expr.h"
#include "hrd/Imported/ImportedSymbolBuilder.h"
#include "hrd/MetaData/MetaData.h"
#include "hrd/SemanticAnalyzer/symbol/MethodSymbol.h"
#include "hrd/SemanticAnalyzer/symbol/TypeSymbol.h"
#include "hrd/SourceSpan.h"
#include "hrd/Token.h"
#include "hrd/util/Error.h"
#include "hrd/util/Helper.h"
#include <memory>
#include <variant>
#include <vector>

void ImportedSymbolBuilder::resolveMethod(MethodMeta &ref, TypeSymbol *owner) {
  auto *symbol = getMethod(owner, ref);

  if (symbol->params.size() != ref.params.size()) {
    Error::internal("imported method parameter count mismatch");
  }

  for (size_t i = 0; i < symbol->params.size(); ++i) {
    if (!ref.params[i].defaultValue.has_value()) {
      continue;
    }

    auto *pSymbol = symbol->params[i];
    auto &value = ref.params[i].defaultValue.value();

    auto result = resolveDefault(value, symbol);

    if (!result) {
      Error::internal("failed to resolve default value");
    }

    pSymbol->defaultValue = result.get();
  }
}

Expr::Ptr ImportedSymbolBuilder::resolveDefault(DefaultValueMeta &ref,
                                                MethodSymbol *method) {
  if (ref.kind == DefaultValueKind::Literal) {
    auto lit = make_shared<LiteralExpr>(SourceSpan(), Token(), "imported-lit");

    if (!ref.literal.has_value()) {
      Error::internal("default kind is lit but literal is nullopt");
    }

    lit->resolvedLit = ref.literal.value();
    lit->resolvedType = getOrCreateTypeRef(ref.resolvedType, method);

    lit->resolvedLit.type = lit->resolvedType;
    ast.push_back(lit);

    return lit;
  }

  if (ref.kind == DefaultValueKind::StructInit) {
    if (!ref.type.has_value()) {
      Error::internal("default kind is init but type is nullopt");
    }

    TypeSymbol *type = getOrCreateTypeRef(ref.type.value(), method);

    if (type == nullptr) {
      Error::internal("failed to resolve default init type");
    }

    std::vector<Expr::Ptr> args;
    vector<TypeNode::Ptr> genericArgs;
    args.reserve(ref.args.size());

    for (auto &arg : ref.args) {
      auto expr = resolveDefault(arg, method);

      if (!expr) {
        Error::internal("failed to resolve default init argument");
      }

      args.push_back(std::move(expr));
    }

    MethodSymbol *init = resolveInit(type, ref.args, method);

    auto call = make_shared<CallExpr>(SourceSpan(), nullptr, "init",
                                      std::move(args), genericArgs);

    call->resolvedType = getOrCreateTypeRef(ref.resolvedType, method);
    call->resolved = init;

    ast.push_back(call);

    return call;
  }

  if (ref.kind == DefaultValueKind::Unary) {
    if (ref.args.size() != 1) {
      Error::internal("unary default value must have one operand");
    }

    auto operand = resolveDefault(ref.args.front(), method);

    Token op;
    op.text = ref.unaryOp;

    if (ref.unaryOp == "+") {
      op.kind = TKind::PLUS;
    } else if (ref.unaryOp == "-") {
      op.kind = TKind::MINUS;
    } else if (ref.unaryOp == "!") {
      op.kind = TKind::BANG;
    } else {
      Error::internal("illegal unary operator");
    }

    auto unary = make_shared<UnaryExpr>(SourceSpan(), op, operand);
    unary->resolvedType = getOrCreateTypeRef(ref.resolvedType, method);

    if (op.kind == TKind::PLUS) {
      unary->op = Operator::PLUS;
    } else if (op.kind == TKind::MINUS) {
      unary->op = Operator::MINUS;
    } else if (op.kind == TKind::BANG) {
      if (isa<BoolType>(unary->resolvedType)) {
        unary->op = Operator::L_NOT;
      } else if (isa<IntType>(unary->resolvedType)) {
        unary->op = Operator::B_NOT;
      } else {
        Error::internal("invalid imported unary type");
      }
    }

    ast.push_back(unary);

    return unary;
  }

  Error::internal("unknown DefaultValueKind");
}

static int rankOf(const ArgMatchKind &kind) {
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

static bool isBetterThan(const vector<ArgMatchKind> &a,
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

MethodSymbol *
ImportedSymbolBuilder::resolveInit(TypeSymbol *type,
                                   std::vector<DefaultValueMeta> &args,
                                   MethodSymbol *method) {
  if (type == nullptr) {
    Error::internal("resolveInit: type is nullptr");
  }
  if (!isa<ObjectType>(type->base())) {
    Error::internal("illegal kind");
  }

  auto obj = dyn_cast<ObjectType>(type->base());

  if (obj->memberScope == nullptr) {
    Error::internal("resolveInit: type has no member scope");
  }

  auto &bucket = obj->inits;

  // init이 하나도 없고 인자도 없다면 implicit default init
  if (bucket.empty()) {
    if (args.empty()) {
      return nullptr;
    }

    Error::internal("resolveInit: no matching init");
  }

  struct Candidate {
    std::vector<ArgMatchKind> kinds;
    MethodSymbol *symbol;
  };

  std::vector<Candidate> candidates;

  for (auto *init : bucket) {
    if (init == nullptr) {
      Error::internal("resolveInit: null init symbol");
    }

    if (init->params.size() != args.size()) {
      continue;
    }

    std::vector<ArgMatchKind> kinds;
    bool viable = true;

    for (size_t i = 0; i < args.size(); ++i) {
      auto *argType = getOrCreateTypeRef(args[i].resolvedType, method);

      auto *paramType = init->params[i]->typeSymbol;

      if (auto generic = dyn_cast<GenericSymbol>(type)) {
        paramType = substituteOwnerType(paramType, generic);
      }

      if (argType == nullptr || paramType == nullptr) {
        Error::internal("resolveInit: unresolved argument or parameter type");
      }

      auto kind = matchArgument(argType, paramType);

      if (kind == ArgMatchKind::Invalid) {
        viable = false;
        break;
      }

      kinds.push_back(kind);
    }

    if (viable) {
      candidates.push_back({std::move(kinds), init});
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
    Error::internal("resolveInit: no matching init");
  }

  if (bestIdx.size() > 1) {
    Error::internal("resolveInit: ambiguous init");
  }

  return candidates[bestIdx[0]].symbol;
}

ArgMatchKind ImportedSymbolBuilder::matchArgument(TypeSymbol *from,
                                                  TypeSymbol *to) {
  if (from == nullptr || to == nullptr) {
    return ArgMatchKind::Invalid;
  }

  if (from == to) {
    return ArgMatchKind::Exact;
  }

  auto [result, kind] = Helper::canImplicitlyConvert(from, to);

  if (!result) {
    return ArgMatchKind::Invalid;
  }

  switch (kind) {
  case CastingResultKind::None:
    return ArgMatchKind::Exact;
  default:
    return ArgMatchKind::ImplicitCast;
  }
}
