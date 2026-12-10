#include "hrd/util/Printor.h"

#include <llvm/Support/Signals.h>
#include <llvm/Support/raw_ostream.h>

void Printor::printStackTrace() {
  llvm::sys::PrintStackTrace(llvm::errs());
}