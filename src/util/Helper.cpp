#include "hrd/util/Helper.h"
#include "hrd/AST/ASTNode.h"
#include "hrd/AST/Decl.h"
#include "hrd/SemanticAnalyzer/SymbolTable/SymbolTable.h"
#include "hrd/SemanticAnalyzer/symbol/MethodSymbol.h"
#include "hrd/SemanticAnalyzer/symbol/TypeSymbol.h"
#include "hrd/SourceSpan.h"
#include "hrd/diagnostic/Diagnostic.h"
#include "hrd/diagnostic/DiagnosticCode.hpp"
#include "hrd/enums/Casting.h"
#include "hrd/util/Error.h"
#include "hrd/util/TypeResolver.h"
#include <cstddef>

std::string Helper::apIntToString(const llvm::APInt &value) {
  llvm::SmallString<32> buffer;
  value.toString(buffer, 10, false);
  return std::string(buffer.str());
}

SigResult Helper::hasSameMethodSig(const vector<MethodSymbol *> &methods,
                                   MethodSymbol *symbol) {
  for (auto *method : methods) {
    if (method == symbol) {
      continue;
    }

    if (method->name != symbol->name) {
      continue;
    }

    if (method->returnType != symbol->returnType) {
      continue;
    }

    if (method->params.size() != symbol->params.size()) {
      continue;
    }

    bool same = true;
    MethodSymbol *sameMethod = method;
    SourceSpan span = method->decl->span;

    for (size_t i = 0; i < method->params.size(); ++i) {
      if (method->params[i]->typeSymbol != symbol->params[i]->typeSymbol) {
        same = false;
        break;
      }
    }

    if (same) {
      return {true, span, sameMethod};
    }
  }

  return {false, {}, nullptr};
}

pair<bool, SourceSpan> Helper::hasSameSig(const vector<MethodSymbol *> &methods,
                                          MethodSymbol *symbol) {
  for (auto *method : methods) {
    if (method == symbol) {
      continue;
    }

    if (method->params.size() != symbol->params.size()) {
      continue;
    }

    bool same = true;
    SourceSpan span = method->decl->span;

    for (size_t i = 0; i < method->params.size(); ++i) {
      if (method->params[i]->typeSymbol != symbol->params[i]->typeSymbol) {
        same = false;
        break;
      }
    }

    if (same) {
      return {true, span};
    }
  }

  return {false, {}};
}

bool Helper::hasSameSig(const vector<TraitSig *> &signatures, TraitSig *sig) {
  for (auto *signature : signatures) {
    if (signature->params.size() != sig->params.size()) {
      continue;
    }

    bool same = true;

    for (size_t i = 0; i < signature->params.size(); ++i) {
      if (signature->params[i] != sig->params[i]) {
        same = false;
        break;
      }
    }

    if (same) {
      return true;
    }
  }

  return false;
}

void TypeResolver::resolveTypeNode(TypeNode *type, TypeResolverContext &ctx) {
  if (type == nullptr) {
    Error::internal("type node is nullptr");
  }

  auto &table = ctx.table;

  if (auto built = dynamic_cast<BuiltinTypeNode *>(type)) {
    auto symbol = table.getBuilt(built->type);
    if (symbol == nullptr) {
      Error::internal(type->span, "fail to get built");
    }

    type->resolved = symbol;
    return;
  }

  if (auto *identifier = dynamic_cast<IdentifierTypeNode *>(type)) {
    TypeSymbol *symbol = nullptr;

    symbol = table.scopeManger.getGenericParam(identifier->name);

    if (symbol == nullptr) {
      symbol = ctx.table.getType(type);
    }

    if (symbol == nullptr) {
      auto dia = ctx.engine.makeDiagnostic(DiagnosticCode::HRD_S013);
      dia.labels = {
          {type->span, "type '" + type->type + "' is not declared", true},
      };
      dia.helps = {
          "declare the type before using it",
      };
      ctx.engine.emit(dia);
      ctx.recover.recover();
    }

    type->resolved = symbol;
    return;
  }

  if (auto *array = dynamic_cast<ArrayTypeNode *>(type)) {
    if (array->elementType == nullptr) {
      Error::internal(array->span, "array element type node is nullptr");
    }

    if (array->fixedSize == nullptr) {
      Error::internal(array->span, "fixed array size expression is nullptr");
    }

    resolveTypeNode(array->elementType.get(), ctx);

    if (array->elementType->resolved == nullptr) {
      Error::internal(array->elementType->span,
                      "array element type was not resolved");
    }

    llvm::APInt size = resolveFixedArraySize(array->fixedSize.get(), ctx);

    array->resolved =
        ctx.table.registry.getOrCreateArray(array->elementType->resolved, size);

    if (array->resolved == nullptr) {
      Error::internal(array->span, "failed to create array type");
    }

    return;
  }

  if (auto *generic = dynamic_cast<GenericTypeNode *>(type)) {
    vector<TypeSymbol *> args;
    args.reserve(generic->typeArgs.size());

    for (auto &arg : generic->typeArgs) {
      if (arg == nullptr) {
        Error::internal(generic->span, "generic type argument is nullptr");
      }

      resolveTypeNode(arg.get(), ctx);

      if (arg->resolved == nullptr) {
        Error::internal(arg->span,
                        "generic type argument was not resolved: " + arg->type);
      }

      args.push_back(arg->resolved);
    }

    TypeSymbol *origin = ctx.table.getType(generic);

    if (origin == nullptr) {
      auto dia = ctx.engine.makeDiagnostic(DiagnosticCode::HRD_S013);
      dia.labels = {
          {type->span, "type '" + type->type + "' is not declared", true},
      };
      dia.helps = {
          "declare the type before using it",
      };
      ctx.engine.emit(dia);
      ctx.recover.recover();
    }

    auto &params = origin->getGenericParams();

    if (params.empty()) {
      auto dia = ctx.engine.makeDiagnostic(DiagnosticCode::HRD_S139);
      dia.labels = {
          {type->span, "this type does not declare generic parameters", true},
          {origin->decl->span, "this target type is generic", false},
      };
      dia.notes = {
          "an impl must match the generic structure of its target type",
      };
      dia.helps = {
          "declare the generic parameters required by the target type",
      };
      ctx.engine.emit(dia);
      ctx.recover.recover();
    }

    if (params.size() != args.size()) {
      auto dia = ctx.engine.makeDiagnostic(DiagnosticCode::HRD_S140);
      dia.labels = {
          {type->span,
           "this impl provides " + std::to_string(args.size()) +
               " generic arguments",
           true},
          {origin->decl->span,
           "this type requires " + std::to_string(params.size()) +
               " generic arguments",
           false},
      };
      dia.notes = {
          "the number of generic arguments in an impl must match the target "
          "type's generic parameters",
      };
      dia.helps = {
          "provide exactly " + std::to_string(params.size()) +
              " generic arguments for this impl target",
      };
      ctx.engine.emit(dia);
      ctx.recover.recover();
    }

    generic->resolved = ctx.table.registry.getOrCreateGeneric(origin, args);

    if (generic->resolved == nullptr) {
      Error::internal(generic->span, "failed to create generic type instance");
    }

    return;
  }

  auto dia = ctx.engine.makeDiagnostic(DiagnosticCode::HRD_S013);
  dia.labels = {
      {type->span, "this type syntax cannot be resolved", true},
  };
  dia.helps = {
      "use a builtin, declared, array, or supported generic type",
  };
  ctx.engine.emit(dia);
  ctx.recover.recover();
}

llvm::APInt TypeResolver::resolveFixedArraySize(Expr *expr,
                                                TypeResolverContext &ctx) {
  if (expr == nullptr) {
    Error::internal("fixed array size expression is nullptr");
  }

  auto *literal = dynamic_cast<LiteralExpr *>(expr);

  if (literal == nullptr || literal->token.kind != TKind::LIT_INT) {
    auto dia = ctx.engine.makeDiagnostic(DiagnosticCode::HRD_S114);
    dia.labels = {
        {expr->span, "this expression is not an integer literal", true},
    };
    dia.notes = {
        "a fixed array size must be known at compile time",
    };
    dia.helps = {
        "use a positive integer literal as the array size",
    };
    ctx.engine.emit(dia);
    ctx.recover.recover();
  }

  ResolvedLit resolved = resolveLitInt(literal, ctx);

  literal->resolvedType = resolved.type;
  literal->resolvedLit = resolved;

  if (!literal->resolvedLit.isInt()) {
    Error::internal(literal->span,
                    "fixed array size literal did not resolve as integer");
  }

  llvm::APInt value = literal->resolvedLit.asInt().value;

  if (value.isNegative()) {
    auto dia = ctx.engine.makeDiagnostic(DiagnosticCode::HRD_S115);
    dia.labels = {
        {expr->span, "array size is negative", true},
    };
    dia.notes = {
        "a fixed array size cannot be negative",
    };
    dia.helps = {
        "use a positive integer literal",
    };
    ctx.engine.emit(dia);
    ctx.recover.recover();
  }

  if (value.isZero()) {
    auto dia = ctx.engine.makeDiagnostic(DiagnosticCode::HRD_S116);
    dia.labels = {
        {expr->span, "array size is zero", true},
    };
    dia.notes = {
        "a fixed array must contain at least one element",
    };
    dia.helps = {
        "use an integer literal greater than zero",
    };
    ctx.engine.emit(dia);
    ctx.recover.recover();
  }

  return value.zextOrTrunc(64);
}

static int compareUnsignedDecimal(const std::string &left,
                                  const std::string &right) {
  if (left.size() < right.size()) {
    return -1;
  }

  if (left.size() > right.size()) {
    return 1;
  }

  if (left < right) {
    return -1;
  }

  if (left > right) {
    return 1;
  }

  return 0;
}

ResolvedLit TypeResolver::resolveLitInt(LiteralExpr *expr,
                                        TypeResolverContext &ctx) {
  if (expr == nullptr) {
    Error::internal("integer literal expression is nullptr");
  }

  const string max32 = "2147483647";
  const string max64 = "9223372036854775807";
  const string max128 = "170141183460469231731687303715884105727";

  std::string value = expr->value;

  const size_t position = value.find_first_not_of('0');

  if (position == std::string::npos) {
    value = "0";
  } else {
    value = value.substr(position);
  }

  unsigned bits = 0;

  if (compareUnsignedDecimal(value, max32) <= 0) {
    bits = 32;
  } else if (compareUnsignedDecimal(value, max64) <= 0) {
    bits = 64;
  } else if (compareUnsignedDecimal(value, max128) <= 0) {
    bits = 128;
  } else {
    auto dia = ctx.engine.makeDiagnostic(DiagnosticCode::HRD_S117);
    dia.labels = {
        {expr->token.span,
         "this integer literal exceeds the supported i128 range", true},
    };
    dia.notes = {
        "i128 is the largest supported signed integer type",
    };
    dia.helps = {
        "reduce the integer literal value",
    };
    ctx.engine.emit(dia);
    ctx.recover.recover();
  }

  ResolvedLit resolved;

  switch (bits) {
  case 32:
    resolved.type = ctx.table.getType("i32");
    break;

  case 64:
    resolved.type = ctx.table.getType("i64");
    break;

  case 128:
    resolved.type = ctx.table.getType("i128");
    break;

  default:
    Error::internal(expr->token, "invalid integer literal bit width");
  }

  if (resolved.type == nullptr) {
    Error::internal(expr->span, "failed to find inferred integer literal type");
  }

  resolved.value = IntPayload(llvm::APInt(bits, llvm::StringRef(value), 10));

  return resolved;
}

pair<bool, TypeSymbol *> Helper::checkImplementTraitSig(ObjectType *symbol) {
  if (symbol == nullptr) {
    Error::internal("type symbol is nullptr");
  }

  for (auto *traitType : symbol->traits) {
    if (traitType == nullptr || traitType->decl == nullptr) {
      Error::internal("invalid trait type");
    }

    auto *trait = dynamic_cast<TraitDecl *>(traitType->decl);

    if (trait == nullptr) {
      Error::internal("trait type declaration is not TraitDecl");
    }

    for (auto &sig : trait->traitSigs) {
      if (sig == nullptr || sig->symbol == nullptr) {
        Error::internal("invalid trait signature");
      }

      if (!Helper::hasMethodInHierarchyWithSameSig(symbol, sig->name,
                                                   sig->symbol)) {
        return {false, traitType};
      }
    }
  }

  return {true, nullptr};
}

bool Helper::hasMethodInHierarchyWithSameSig(ObjectType *type,
                                             const std::string &name,
                                             MethodSymbol *sig) {
  for (auto *current = type; current != nullptr; current = current->base) {
    auto it = current->methodMap.find(name);

    if (it == current->methodMap.end()) {
      continue;
    }

    if (Helper::hasSameSig(it->second, sig).first) {
      return true;
    }
  }

  return false;
}

pair<bool, CastingResultKind> Helper::canImplicitlyConvert(TypeSymbol *from,
                                                           TypeSymbol *to) {
  if (!from) {
    Error::internal("source type is nullptr");
  }

  if (!to) {
    Error::internal("target type is nullptr");
  }

  if (from == to) {
    return {true, CastingResultKind::None};
  }

  {
    auto gen1 = dyn_cast<GenericSymbol>(from);
    auto gen2 = dyn_cast<GenericSymbol>(to);
    if (gen1 != nullptr && gen2 != nullptr) {
      if ((isa<HandleSymbol>(gen1->origin) &&
           isa<HandleSymbol>(gen2->origin))) {
        return canImplicitlyConvert(gen1->args[0], gen2->args[0]);
      }

      if (!canImplicitlyConvert(gen1->origin, gen2->origin).first) {
        return {false, CastingResultKind::Unmatched};
      }

      if (gen1->args.size() >= gen2->args.size()) {
        for (size_t i = 0; i < gen2->args.size(); ++i) {
          if (gen1->args[i] != gen2->args[i]) {
            return {false, CastingResultKind::Unmatched};
          }
        }
      } else {
        return {false, CastingResultKind::Unmatched};
      }
      return {true, CastingResultKind::None};
    }
  }

  if (auto obj = dyn_cast<ObjectType>(from)) {
    for (auto *type = obj; type != nullptr; type = type->base) {
      if (type == to) {
        return {true, CastingResultKind::None};
      }
    }
  }

  if (from->kind != TypeKind::PRIMITIVE || to->kind != TypeKind::PRIMITIVE) {
    return {false, CastingResultKind::Unmatched};
  }

  auto *source = static_cast<PrimtiveType *>(from);
  auto *target = static_cast<PrimtiveType *>(to);

  if (isa<IntType>(source) && isa<IntType>(target)) {
    auto *sourceInt = static_cast<IntType *>(source);
    auto *targetInt = static_cast<IntType *>(target);

    if (sourceInt->isSigned == targetInt->isSigned) {
      return {targetInt->bitWidth >= sourceInt->bitWidth,
              CastingResultKind::Overflow};
    }

    if (sourceInt->isSigned && !targetInt->isSigned) {
      return {false, CastingResultKind::SignToUnsign};
    }

    if (!sourceInt->isSigned && targetInt->isSigned) {
      return {targetInt->bitWidth >= sourceInt->bitWidth,
              CastingResultKind::Overflow};
    }

    return {targetInt->bitWidth >= sourceInt->bitWidth,
            CastingResultKind::Overflow};
  }

  if (isa<FloatType>(source) && isa<FloatType>(target)) {
    return {static_cast<FloatType *>(target)->bitWidth >=
                static_cast<FloatType *>(source)->bitWidth,
            CastingResultKind::Overflow};
  }

  if (isa<IntType>(source) && isa<FloatType>(target)) {
    auto *sourceInt = static_cast<IntType *>(source);
    auto *targetFloat = static_cast<FloatType *>(target);

    if (sourceInt->bitWidth == targetFloat->bitWidth) {
      return {true, CastingResultKind::PrecisionLoss};
    }

    if (sourceInt->bitWidth <= targetFloat->precious) {
      return {true, CastingResultKind::None};
    }

    return {false, CastingResultKind::Overflow};
  }

  return {false, CastingResultKind::Unmatched};
}

DefaultResolved Helper::resolveDefaultExpr(Expr *expr) {
  if (expr == nullptr) {
    return std::monostate{};
  }

  if (auto *literal = dynamic_cast<LiteralExpr *>(expr)) {
    return literal;
  }

  if (auto *call = dynamic_cast<CallExpr *>(expr)) {
    return call;
  }

  if (auto *unary = dynamic_cast<UnaryExpr *>(expr)) {
    return unary;
  }

  Error::internal(expr->span, "illegal default value expression kind");
}