
#include "hrd/AST/Expr.h"
#include "hrd/IR/HIR/HIRExpr.h"
#include "hrd/IR/MIR/MIRBuilder.h"
#include "hrd/IR/MIR/MIRExpr.h"
#include "hrd/util/Error.h"
#include <memory>
#include <utility>

unique_ptr<MIRPlace> MIRBuilder::lowerPlace(HIRPlaceExpr *expr) {
  if (auto local = dynamic_cast<HIRLocalPlaceExpr *>(expr)) {
    return lowerLocal(local);
  }

  if (auto param = dynamic_cast<HIRParamPlaceExpr *>(expr)) {
    return lowerParam(param);
  }

  if (auto array = dynamic_cast<HIRArrayAccessPlaceExpr *>(expr)) {
    return lowerArray(array);
  }

  if (auto field = dynamic_cast<HIRFieldPlaceExpr *>(expr)) {
    return lowerField(field);
  }

  Error::internal(expr->span, "illegal place kind");
}

unique_ptr<MIRLocalPlace> MIRBuilder::lowerLocal(HIRLocalPlaceExpr *expr) {
  return make_unique<MIRLocalPlace>(expr->local->symbol);
}

unique_ptr<MIRParamPlace> MIRBuilder::lowerParam(HIRParamPlaceExpr *expr) {
  return make_unique<MIRParamPlace>(expr->param->symbol, false);
}

unique_ptr<MIRArrayAccessPlace>
MIRBuilder::lowerArray(HIRArrayAccessPlaceExpr *expr) {
  unique_ptr<MIRPlace> base = lowerPlace(expr->object.get());
  unique_ptr<MIRValue> index = lowerExpr(expr->index.get());
  auto *symbol = base->symbol;

  return make_unique<MIRArrayAccessPlace>(std::move(base), std::move(index),
                                          symbol, expr->object->type);
}

unique_ptr<MIRFieldPlace> MIRBuilder::lowerField(HIRFieldPlaceExpr *expr) {
  auto receiverPlace = lowerReceiverToPlace(expr->receiver.get());

  return make_unique<MIRFieldPlace>(expr->field, std::move(receiverPlace),
                                    expr->receiver->type);
}

unique_ptr<MIRPlace> MIRBuilder::lowerReceiverToPlace(HIRExpr *receiver) {
  if (auto se = dynamic_cast<HIRSelfExpr *>(receiver)) {
    if (currentFunc->symbol == nullptr) {
      return make_unique<MIRParamPlace>(nullptr,
                                        se->selfKind == HIRSelfKind::Super);
    }
    return make_unique<MIRParamPlace>(currentFunc->symbol->selfReceiver,
                                      se->selfKind == HIRSelfKind::Super);
  }

  if (dynamic_cast<HIRRootExpr *>(receiver)) {
    return make_unique<MIRRootPlace>();
  }

  if (auto load = dynamic_cast<HIRLoadExpr *>(receiver)) {
    return lowerPlace(load->place.get());
  }

  if (auto place = dynamic_cast<HIRPlaceExpr *>(receiver)) {
    return lowerPlace(place);
  }

  Error::internal(receiver->span, "illegal receiver kind");
}
