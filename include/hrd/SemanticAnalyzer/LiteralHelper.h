#pragma once

#include "hrd/SourceSpan.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <llvm/ADT/APFloat.h>

namespace LiteralUtil {

bool isValidUnicodeScalar(uint32_t cp);

int classifyCharWidth(uint32_t cp);
int classifyStringWidth(const std::vector<uint32_t> &cps);

uint32_t decodeCharLiteral(const SourceSpan &token, const std::string &s);

uint32_t decodeOneUtf8CodePoint(const SourceSpan &token, const std::string &s,
                                size_t &i);

bool fitsFloatRange(const llvm::APFloat &base, const llvm::fltSemantics &sem);

llvm::APFloat convertFloatTo(const llvm::APFloat &base,
                             const llvm::fltSemantics &sem);

} // namespace LiteralUtil