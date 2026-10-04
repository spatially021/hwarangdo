#pragma once

#include "hrd/SourceSpan.h"
#include <optional>
#include <vector>
enum class DiagnosticLevel {
  Error,
  Warning,
};

struct DiagnosticLabel {
  std::optional<SourceSpan> span;
  std::string message;
  bool primary = false;
};

struct Diagnostic {
  DiagnosticLevel level;
  std::string message;
  std::optional<std::string> code;

  std::vector<DiagnosticLabel> labels;
  std::vector<std::string> notes;
  std::vector<std::string> helps;

  Diagnostic(DiagnosticLevel l, std::string m, std::string c)
      : level(l), message(std::move(m)), code(std::move(c)) {}
};