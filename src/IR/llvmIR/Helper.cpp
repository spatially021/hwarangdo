#include "hrd/IR/MIR/MIRExpr.h"
#include "hrd/IR/llvmIR/llvmCodegen.h"
#include "hrd/SemanticAnalyzer/symbol/MethodSymbol.h"
#include "hrd/SemanticAnalyzer/symbol/TypeSymbol.h"
#include "hrd/util/Error.h"
#include <llvm/IR/Value.h>

vector<Cleanup> llvmCodegen::lowerArgs(vector<llvm::Value *> &args,
                                       vector<MIRValue *> values,
                                       FuncContext &ctx) {
  vector<Cleanup> out;

  for (auto *v : values) {
    auto lv = lowerValue(v, ctx);
    auto *type = resolveType(v->type, ctx);

    if (isString(type)) {
      if (lv.addr == nullptr) {
        Error::internal("string argument has no address");
      }

      // string runtime/function ABI는 string* 전달
      args.push_back(lv.addr);
    } else {
      args.push_back(lv.value);
    }

    if (lv.category == MIRValueCategory::OwnedTemp && lv.addr != nullptr &&
        needsDestroy(type)) {
      out.push_back({lv.addr, type});
    }
  }

  return out;
}

pair<llvm::Value *, bool> llvmCodegen::lowerReceiverPtr(MIRPlace *place,
                                                        FuncContext &ctx) {
  auto addr = lowerPlace(place, ctx);
  if (place->symbol == nullptr) {
    Error::internal("place's symbol is nullptr");
  }
  auto *ty = resolveType(place->symbol->typeSymbol, ctx);

  if (isClass(ty) && dynamic_cast<MIRLocalPlace *>(place)) {
    return {builder.CreateLoad(builder.getPtrTy(), addr.dst, "receiver.ptr"),
            addr.isSuper};
  }

  return {addr.dst, addr.isSuper};
}

llvm::Value *llvmCodegen::materializeAddress(const LoweredValue &value,
                                             llvm::Type *layoutType,
                                             llvm::StringRef name) {
  if (value.addr) {
    return value.addr;
  }

  if (!value.value) {
    Error::internal("cannot materialize value without LLVM value");
  }

  auto *addr = builder.CreateAlloca(layoutType, nullptr, name);
  builder.CreateStore(value.value, addr);
  return addr;
}
llvm::Value *llvmCodegen::extractEnumTag(const LoweredValue &value,
                                         TypeSymbol *enumType) {
  auto *layoutTy = getLayoutType(enumType);

  if (value.addr != nullptr) {
    auto *tagPtr =
        builder.CreateStructGEP(layoutTy, value.addr, 0, "enum.tag.ptr");

    return builder.CreateLoad(builder.getInt32Ty(), tagPtr, "enum.tag");
  }

  if (value.value != nullptr) {
    auto *tag = builder.CreateExtractValue(value.value, {0}, "enum.tag");

    if (!tag->getType()->isIntegerTy(32)) {
      Error::internal("enum extracted tag must be i32");
    }

    return tag;
  }

  Error::internal("enum value has neither value nor address");
}

llvm::Function *llvmCodegen::getVTableFunction(TypeSymbol *type,
                                               MethodSymbol *method) {
  TypeSymbol *ownerType = getInstantiatedMethodOwner(type, method);

  if (auto *generic = dyn_cast<GenericSymbol>(ownerType)) {
    getOrCreateGeneric(generic);

    auto key = GenericMethodKey(generic, method, std::vector<TypeSymbol *>{});

    auto it = genericMethodMap.find(key);

    if (it == genericMethodMap.end()) {
      Error::internal("generic vtable method not found: " + method->name);
    }

    return it->second;
  }

  auto it = funcs.find(method);

  if (it == funcs.end()) {
    Error::internal("vtable method not found: " + method->name);
  }

  return it->second;
}
bool llvmCodegen::isVirtual(MethodSymbol *method) {
  return isClass(method->owner) && !method->isGenericDecl &&
         method->virtualSlot != SIZE_MAX && !method->isFrame;
}