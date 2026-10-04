#include "hrd/Recover/ILinkerRecover.h"
ILinkerRecover::ILinkerRecover(InheritanceLinker &init) : linker(init) {}
void ILinkerRecover::recover() { fail(); }