#pragma once

#include "./Recover.h"

class InheritanceLinker;

class ILinkerRecover final : public Recover {
public:
  ILinkerRecover(InheritanceLinker &linker);
  ~ILinkerRecover() {}
  void recover() override;

private:
  InheritanceLinker &linker;
};