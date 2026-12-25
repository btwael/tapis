//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <deque>
#include <unordered_set>
#include "tapis/fe/c/frontend.hh"

namespace clang {
  class ASTContext;
  class QualType;
} // namespace clang

namespace tapis::fe::c {

  namespace tf = termface::core;
  using Expr = tf::Expr;

  //*-- C declarations
  /// A null sort denotes void. For arrays signedness refers to the element type.
  struct Type {
    tf::Sort sort;
    bool is_unsigned = false;
  };

  struct Variable {
    std::string name;
    Type type;
    bool is_shadow = false;
    bool is_data = false;
    bool modified = false;
    Variable *entry = nullptr;
    Variable *bound = nullptr;
  };

  struct Signature {
    Expr symbol;
    std::vector<Variable *> parameters;
    PredicateKind kind;
  };

  struct Function {
    std::vector<Variable *> parameters;
    Variable *result;
    Signature *precondition;
    Signature *summary;
  };

  //*-- CompilerSession
  /// Own source declarations while paths share them. Each path maintains its own SSA versions.
  class CompilerSession {
  public:
    CompilerSession(clang::ASTContext &ast, tf::Context &context, const Options &options);

    //*- properties

    clang::ASTContext &ast() const { return _ast; }

    tf::Context &context() const { return _context; }

    const Options &options() const { return _options; }

    Function *function() const { return _function; }

    //*- methods

    Type compile_type(clang::QualType type) const;

    Variable *parameter(const std::string &name, Type type, bool modified);

    void declare_function(const std::string &name, std::vector<Variable *> parameters, Type result_type);

    Function *get_function(const std::string &name);

    void start_function(Function *function);

    Variable *local(const std::string &name, Type type);

    Signature *invariant(std::vector<Variable *> parameters);

    Expr symbol(Variable *variable, unsigned version);

    Expr return_symbol(Type type);

    Variable *variable_of(const Expr &symbol) const;

    bool is_unsigned(const Expr &term) const;

    void set_unsigned(const Expr &term);

    void register_unsigned_input(Variable *variable) { _unsigned_inputs.insert(symbol(variable, 0)); }

    void emit(const std::vector<Expr> &body, Expr guard, Expr head);

    Problem finish();

  private:
    clang::ASTContext &_ast;
    tf::Context &_context;
    const Options &_options;
    Function *_function = nullptr;
    std::deque<Variable> _variables;
    std::deque<Signature> _signatures;
    std::unordered_map<std::string, Function> _functions;
    std::unordered_map<std::string, unsigned> _names;
    unsigned _loops = 0;
    unsigned _returns = 0;
    std::unordered_map<Variable *, std::vector<Expr>> _versions;
    std::unordered_map<Expr, Variable *> _sources;
    std::unordered_set<Expr> _unsigned;
    std::unordered_set<Expr> _unsigned_inputs;
    std::vector<Assertion> _assertions;
    Problem::ArgumentSignedness _signedness;

    //*- methods

    Signature *signature(const std::string &name, std::vector<Variable *> parameters, PredicateKind kind);
  };

} // namespace tapis::fe::c
