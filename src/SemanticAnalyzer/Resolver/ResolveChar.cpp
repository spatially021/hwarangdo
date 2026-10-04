#include "hrd/SemanticAnalyzer/LiteralUtil.h"
#include "hrd/SemanticAnalyzer/ResolvedLit.h"
#include "hrd/SemanticAnalyzer/Resolver.h"
#include "hrd/SemanticAnalyzer/symbol/TypeSymbol.h"
#include "hrd/util/Error.h"
#include <algorithm>
#include <utility>
#include <vector>
ResolvedLit Resolver::resolveChar(LiteralExpr *expr) {
  const uint32_t cp = LiteralUtil::decodeCharLiteral(expr->span, expr->value);

  TypeSymbol *type = nullptr;

  if (cp <= 0x7F) {
    type = table.registry.getBuilt("c8");
  } else if (cp <= 0xFFFF) {
    type = table.registry.getBuilt("c16");
  } else {
    type = table.registry.getBuilt("c32");
  }

  if (type == nullptr) {
    Error::internal(expr->span, "failed to resolve character literal type");
  }

  return ResolvedLit{
      type,
      CharPayload(cp),
  };
}

ResolvedLit Resolver::resolveString(LiteralExpr *expr) {
  const std::string &s = expr->value;

  uint32_t maxCp = 0;
  std::vector<uint32_t> codePoints;

  // ASCII 문자열에서 재할당을 줄이는 정도의 힌트.
  codePoints.reserve(s.size());

  size_t i = 0;
  while (i < s.size()) {
    const uint32_t cp = LiteralUtil::decodeOneUtf8CodePoint(expr->span, s, i);
    maxCp = std::max(maxCp, cp);
    codePoints.push_back(cp);
  }

  TypeSymbol *type = nullptr;

  if (maxCp <= 0x7F) {
    type = table.getType("s8");
  } else if (maxCp <= 0xFFFF) {
    type = table.getType("s16");
  } else {
    type = table.getType("s32");
  }

  if (type == nullptr) {
    Error::internal(expr->span, "failed to resolve string literal type");
  }

  return ResolvedLit{
      type,
      StringPayload(std::move(codePoints)),
  };
}
