#include "hrd/IR/MIR/MIRExpr.h"
#include "hrd/IR/llvmIR/llvmCodegen.h"
#include "hrd/util/Error.h"
#include <cassert>
#include <cstdint>
#include <iostream>
#include <llvm/IR/Value.h>
LoweredPlace llvmCodegen::lowerPlace(MIRPlace *place, FuncContext &ctx) {

  if (auto *p = dynamic_cast<MIRArrayAccessPlace *>(place)) {
    return lowerArrayAccessPlace(p, ctx);
  }

  if (auto *p = dynamic_cast<MIRLocalPlace *>(place)) {
    return lowerLocalPlace(p, ctx);
  }

  if (auto *p = dynamic_cast<MIRParamPlace *>(place)) {
    return lowerParamPlace(p, ctx);
  }

  if (auto *p = dynamic_cast<MIRFieldPlace *>(place)) {
    return lowerFieldPlace(p, ctx);
  }

  if (auto *p = dynamic_cast<MIRRootPlace *>(place)) {
    return lowerRootPlace(p, ctx);
  }

  Error::internal("unknown MIRPlace in LLVM lowering");
}

LoweredPlace llvmCodegen::lowerLocalPlace(MIRLocalPlace *place,
                                          FuncContext &ctx) {
  auto it = ctx.locals.find(place->symbol);
  if (it == ctx.locals.end()) {
    Error::internal("fail to find local place in LLVM lowering: " +
                    place->symbol->name);
  }
  return {it->second, resolveType(place->symbol->typeSymbol, ctx), false};
}

LoweredPlace llvmCodegen::lowerParamPlace(MIRParamPlace *place,
                                          FuncContext &ctx) {
  if (place->symbol == nullptr) {
    return {ctx.self, ctx.selfType};
  }
  auto it = ctx.params.find(place->symbol);
  if (it == ctx.params.end()) {
    Error::internal("param's symbol is nullptr");
  }

  for (auto *t : table.registry.getTypes()) {
    for (auto *m : t->getMethods()) {
      if (m->selfReceiver == place->symbol) {
        std::cerr << "self owner method: " << t->name << "::" << m->name
                  << '\n';

        std::cerr << "method owner: " << m->owner << '\n';

        std::cerr << "self type: " << m->selfReceiver->typeSymbol << '\n';
      }
    }
  }

  return {it->second, resolveType(place->symbol->typeSymbol, ctx),
          place->isSuper};
}

LoweredPlace llvmCodegen::lowerFieldPlace(MIRFieldPlace *place,
                                          FuncContext &ctx) {
  auto lowered = lowerPlace(place->base.get(), ctx);
  auto *base = lowered.dst;

  auto *baseType = resolveType(place->ownType, ctx);
  auto *baseLayoutTy = getLayoutType(baseType);

  if (isClass(baseType) && dynamic_cast<MIRLocalPlace *>(place->base.get())) {
    base = builder.CreateLoad(builder.getPtrTy(), base, "entity.local.ptr");
  }
  auto *fieldType = resolveMemberType(place->symbol->typeSymbol, baseType, ctx);
  auto fieldIndex = getFieldIndex(baseType, place->symbol);

  return {builder.CreateStructGEP(baseLayoutTy, base, fieldIndex,
                                  place->symbol->name),
          fieldType, false};
}

LoweredPlace llvmCodegen::lowerArrayAccessPlace(MIRArrayAccessPlace *place,
                                                FuncContext &ctx) {
  auto lowered = lowerPlace(place->base.get(), ctx);
  auto *basePtr = lowered.dst;

  auto index = lowerValue(place->index.get(), ctx);
  auto *indexValue = index.value;

  /*
   * 중요한 부분:
   * 실제 base place가 반환한 타입을 기준으로 배열 여부를 판단한다.
   */

  auto *arrayType = dynamic_cast<ArrayTypeSymbol *>(lowered.type);

  if (arrayType == nullptr) {
    Error::internal("array's base is not ArrayTypeSymbol");
  }

  uint64_t length = arrayType->sizeValue.getZExtValue();

  auto *func = builder.GetInsertBlock()->getParent();

  auto *failBlock =
      llvm::BasicBlock::Create(context, "array.bounds.fail", func);

  auto *okBlock = llvm::BasicBlock::Create(context, "array.bounds.ok", func);

  auto *zero = llvm::ConstantInt::get(indexValue->getType(), 0);
  auto *lenValue = llvm::ConstantInt::get(indexValue->getType(), length);

  auto *negative = builder.CreateICmpSLT(indexValue, zero);
  auto *tooLarge = builder.CreateICmpSGE(indexValue, lenValue);
  auto *invalid = builder.CreateOr(negative, tooLarge);

  builder.CreateCondBr(invalid, failBlock, okBlock);

  // fail
  builder.SetInsertPoint(failBlock);

  auto *boundsErrorType = llvm::FunctionType::get(builder.getVoidTy(),
                                                  {
                                                      builder.getInt64Ty(),
                                                      builder.getInt64Ty(),
                                                  },
                                                  false);

  auto *boundsError = getRuntimeFunc("hrd_array_bounds_error", boundsErrorType);

  auto *index64 = builder.CreateSExtOrTrunc(indexValue, builder.getInt64Ty());

  builder.CreateCall(boundsError, {
                                      index64,
                                      builder.getInt64(length),
                                  });

  builder.CreateUnreachable();

  // success
  builder.SetInsertPoint(okBlock);

  auto *elementPtr =
      builder.CreateInBoundsGEP(getLayoutType(arrayType), basePtr,
                                {
                                    builder.getInt32(0),
                                    indexValue,
                                });

  return {elementPtr, arrayType->baseType, false};
}

LoweredPlace llvmCodegen::lowerRootPlace(MIRRootPlace *place, FuncContext &) {
  auto it = roots.find(place->symbol);
  if (it == roots.end()) {
    Error::internal("fail to find root place in LLVM lowering: " +
                    place->symbol->name);
  }
  return {it->second, place->symbol->typeSymbol, false};
}