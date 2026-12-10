#include "hrd/compiler/CompilerDriver.h"
#include <llvm/Support/TargetSelect.h>
#include <llvm/Support/InitLLVM.h>

int main(int argc, char *argv[]) {
  llvm::InitLLVM init(argc, argv);
  llvm::InitializeNativeTarget();
  llvm::InitializeNativeTargetAsmParser();
  llvm::InitializeNativeTargetAsmPrinter();
  CompilerDriver driver = CompilerDriver();
  return driver.run(argc, argv);
}
