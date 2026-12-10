#pragma once

#include <memory>
#include <unordered_set>
#include <vector>

// AST
struct Program;
struct TokenStream;
class Expr;

// IR
struct HIRProgram;
struct MIRProgram;

// Compiler
struct InputSource;

// Metadata
struct ModuleMeta;

// Semantic Analyzer
struct Module;
class SymbolTable;
class SymbolRegistry;
class Scope;

// Diagnostic
class DiagnosticEngine;

struct InitSummary;

struct LexerContext {
  const InputSource &source;
  DiagnosticEngine &engine;
};

struct ParserContext {
  TokenStream &tokenStream;
  DiagnosticEngine &engine;
};

struct ImportedContext {
  ModuleMeta &meta;
  Module *module;
  SymbolTable &table;
  std::vector<std::shared_ptr<Expr>> &imported;
  Scope *scope;
  InitSummary &summary;
};

struct SemanContext {
  Program *program = nullptr;
  SymbolTable &table;
  DiagnosticEngine &engine;
  std::unordered_set<Module *> &usedLibs;
  bool isCompile;
};

struct BuilderContext {
  SymbolTable &table;
  DiagnosticEngine &engine;
};

struct InheritanceLinkerContext {
  SymbolTable &table;
  DiagnosticEngine &engine;
};

struct LinkerContext {
  SymbolTable &table;
  DiagnosticEngine &engine;
};

struct ResolverContext {
  SymbolTable &table;
  DiagnosticEngine &engine;
};

struct VerifierContext {
  Program *program;
  DiagnosticEngine &engine;
};

struct HIRContext {
  HIRProgram *program = nullptr;
  DiagnosticEngine &engine;
  SymbolTable &table;
};

struct HIRVerifierContext {
  HIRProgram *program = nullptr;
  DiagnosticEngine &engine;
};

struct InitChecerContext {
  HIRProgram *program = nullptr;
  DiagnosticEngine &engine;
  InitSummary &summary;
};

struct MetaBuilderContext {
  SymbolTable &table;
  InitSummary &summary;
};

struct MIRContext {
  HIRProgram *hirProgram = nullptr;
  MIRProgram *mirProgram = nullptr;
  SymbolTable &table;
};

struct CodegenContext {
  MIRProgram *program = nullptr;
  SymbolTable &table;
  bool isCompile;
};