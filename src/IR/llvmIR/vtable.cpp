#include "hrd/IR/llvmIR/llvmCodegen.h"

void llvmCodegen::buildVTables() {
  for (auto *t : table.registry.getTypes()) {
    if (t->isGenericDecl) {
      continue;
    }

    if (t->kind != TypeKind::CLASS) {
      continue;
    }

    auto *obj = dyn_cast<ObjectType>(t);
    if (obj == nullptr) {
      Error::internal("class is not ObjectType");
    }

    std::vector<llvm::Constant *> entries;
    entries.reserve(obj->vtable.size());

    for (auto *method : obj->vtable) {
      if (isVirtual(method)) {
        entries.push_back(getVTableFunction(t, method));
      }
    }
    auto *ptrTy = builder.getPtrTy();

    auto *vtableTy = llvm::ArrayType::get(ptrTy, entries.size());

    auto *initializer = llvm::ConstantArray::get(vtableTy, entries);

    auto *global =
        new llvm::GlobalVariable(*llvmModule, vtableTy,
                                 true, // constant
                                 llvm::GlobalValue::LinkOnceODRLinkage,
                                 initializer, mangleType(t) + ".vtable");

    vtables.emplace(t, global);
  }
}

llvm::GlobalVariable *llvmCodegen::getOrCreateVTable(TypeSymbol *type) {
  if (auto it = vtables.find(type); it != vtables.end()) {
    return it->second;
  }

  TypeSymbol *origin = type;
  GenericSymbol *generic = nullptr;

  if (auto *g = dynamic_cast<GenericSymbol *>(type)) {
    generic = g;
    origin = g->origin;
  }

  auto *obj = dyn_cast<ObjectType>(origin);

  if (obj == nullptr || origin->kind != TypeKind::CLASS) {
    Error::internal("vtable requested for non-class: " + type->name);
  }

  std::unordered_map<GenericParamSymbol *, TypeSymbol *> substitution;

  if (generic != nullptr) {
    auto &params = origin->getGenericParams();

    if (params.size() != generic->args.size()) {
      Error::internal("generic argument count mismatch: " + generic->name);
    }

    for (size_t i = 0; i < generic->args.size(); ++i) {
      substitution.emplace(params[i], generic->args[i]);
    }
  }

  std::vector<llvm::Constant *> entries;
  entries.reserve(obj->vtable.size());

  for (auto *method : obj->vtable) {
    if (isVirtual(method)) {
      entries.push_back(getVTableFunction(type, method));
    }
  }

  auto *ptrTy = builder.getPtrTy();
  auto *vtableTy = llvm::ArrayType::get(ptrTy, entries.size());
  auto *initializer = llvm::ConstantArray::get(vtableTy, entries);

  auto *global = new llvm::GlobalVariable(
      *llvmModule, vtableTy, true, llvm::GlobalValue::PrivateLinkage,
      initializer, mangleType(type) + ".vtable");

  vtables.emplace(type, global);

  return global;
}

void llvmCodegen::emitVPtrInit(TypeSymbol *type, llvm::Value *object) {
  if (!isClass(type)) {
    return;
  }

  auto *layoutTy = getLayoutType(type);
  auto *vtable = getOrCreateVTable(type);

  if (layoutTy == nullptr) {
    Error::internal("class layout is nullptr: " + type->name);
  }

  if (vtable == nullptr) {
    Error::internal("class vtable is nullptr: " + type->name);
  }

  // class layout field 0 = vptr
  auto *vptrAddr = builder.CreateStructGEP(layoutTy, object, 0, "vptr.addr");

  // &vtable[0]
  auto *zero = builder.getInt32(0);
  auto *vtablePtr = builder.CreateInBoundsGEP(vtable->getValueType(), vtable,
                                              {zero, zero}, "vtable.ptr");

  builder.CreateStore(vtablePtr, vptrAddr);
}