//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/ice/datapoint.hh"

#include <algorithm>
#include "termface/solvers/z3/solver.hh"
#include "../variables.hh"

namespace tapis::ice {

  namespace tf = termface::core;

  //*-- dimension_value()
  tf::Value dimension_value(const DatapointValues &values, const tf::Expr &dimension) {
    if(auto it = values.find(dimension); it != values.end()) { return it->second; }
    auto app = std::dynamic_pointer_cast<tf::OpAppExpr>(dimension);
    if(app && app->$operator() == dimension->context().SizedArray.operators.size.get()) {
      return app->$operator()->evaluate({values.at(app->arguments().front())}).value();
    }
    throw std::out_of_range("Missing datapoint dimension");
  }

  //*-- DatapointManager::ArrayTable
  /// Saved interpretations from separate models may use different store
  /// chains or lambda bodies for the same array. Give them one identity iff
  /// no index distinguishes their reads. Allocate this table only for Array.
  class DatapointManager::ArrayTable {
  public:
    //*- methods

    std::size_t intern(const tf::Expr &dimension, const tf::ArrayValue &array) {
      auto &context = dimension->context();
      auto &column = _columns[dimension];
      if(!column.index) { column.index = context.fresh_constant("!index", array.index()); }
      auto read = array.select(column.index);
      // Only the selector may vary. A free model symbol would turn this
      // comparison into a choice of interpretations for the saved array.
      for(const auto &symbol: symbols::free_variables(read)) {
        if(symbol != column.index) { throw tf::ModelEvaluationError("Incomplete array interpretation"); }
      }
      for(std::size_t i = 0; i < column.reads.size(); ++i) {
        const auto &previous = column.reads[i];
        if(previous->sy_equals(read)) { return i; }
        if(!_solver || &_solver->context() != &context) {
          _solver = std::make_unique<termface::solvers::z3::Solver>(context);
        }
        auto result = _solver->check({context.distinct(previous, read)});
        if(result == tf::CheckResult::unsat) { return i; }
        if(result == tf::CheckResult::unknown) { throw tf::ModelEvaluationError("Inconclusive array comparison"); }
      }
      column.reads.push_back(std::move(read));
      return column.reads.size() - 1;
    }

  private:
    struct Column {
      tf::Expr index;
      std::vector<tf::Expr> reads;
    };

    std::unordered_map<tf::Expr, Column> _columns;
    std::unique_ptr<tf::Solver> _solver;
  };

  //*-- DatapointManager
  DatapointManager::DatapointManager(z3::context &context) : _context(context) {}

  DatapointManager::~DatapointManager() = default;

  std::size_t DatapointManager::size() const {
    std::size_t count = 0;
    for(const auto &[predicate, points]: _points) { count += points.size(); }
    return count;
  }

  const Datapoint *DatapointManager::get_concrete_datapoint(const Predicate *predicate,
                                                            const std::vector<tf::Value> &arguments) {
    const auto &parameters = predicate->parameters();
    if(arguments.size() != parameters.size()) {
      throw std::invalid_argument("Wrong number of datapoint arguments for " + predicate->name());
    }
    DatapointValues values;
    values.reserve(parameters.size());
    for(std::size_t i = 0; i < parameters.size(); ++i) {
      const auto &value = arguments[i];
      if(!value || &value->context() != &parameters[i]->context() || !parameters[i]->sort()->equals(value->sort())) {
        throw std::invalid_argument("Invalid datapoint argument for " + predicate->name());
      }
      values.emplace(parameters[i], value);
    }
    return get_datapoint(predicate, values);
  }

  const Datapoint *DatapointManager::get_datapoint(const Predicate *predicate, const DatapointValues &values) {
    auto &points = _points[predicate];
    // Distinct constants may have identical source names. Intern dimensions
    // by identity and serialize their concrete values in a stable order.
    std::map<std::size_t, std::string> entries;
    for(const auto &[dimension, value]: values) {
      auto id = _dimensions.try_emplace(dimension, _dimensions.size()).first->second;
      if(value->is_array()) {
        if(!_arrays) { _arrays = std::make_unique<ArrayTable>(); }
        auto array = std::static_pointer_cast<tf::ArrayValue>(value);
        entries.emplace(id, "#" + std::to_string(_arrays->intern(dimension, *array)));
      } else {
        entries.emplace(id, value->to_string());
      }
    }
    std::string hash = "(" + predicate->name();
    for(const auto &[id, value]: entries) { hash += ", " + std::to_string(id) + "=" + value; }
    hash += ")";
    if(auto it = points.find(hash); it != points.end()) { return &it->second; }

    z3::expr symbol(_context, Z3_mk_fresh_const(_context, "!dp", _context.bool_sort()));
    return &points.emplace(hash, Datapoint(predicate, values, hash, symbol)).first->second;
  }

  const DatapointConstraint *DatapointManager::get_constraint(Datapoints points, z3::expr formula) {
    if(&formula.ctx() != &_context || !formula.is_bool()) {
      throw std::invalid_argument("Expected a Boolean constraint in the datapoint context");
    }
    // Z3 interns ASTs within a context. Retaining the formula keeps its ID live.
    auto id = formula.id();
    return &_constraints.emplace(id, DatapointConstraint(std::move(points), std::move(formula))).first->second;
  }

  const DatapointConstraint *DatapointManager::get_implication(Datapoints antecedents, const Datapoint *consequent) {
    std::sort(antecedents.begin(), antecedents.end(),
              [](auto a, auto b) { return a->constant().id() < b->constant().id(); });
    antecedents.erase(std::unique(antecedents.begin(), antecedents.end()), antecedents.end());
    auto formula = consequent ? consequent->constant() : _context.bool_val(false);
    if(!antecedents.empty()) {
      z3::expr_vector terms(_context);
      for(auto point: antecedents) { terms.push_back(point->constant()); }
      auto body = terms.size() == 1 ? terms[0] : z3::mk_and(terms);
      formula = consequent ? z3::implies(body, formula) : !body;
    }
    if(consequent && std::find(antecedents.begin(), antecedents.end(), consequent) == antecedents.end()) {
      antecedents.push_back(consequent);
    }
    return get_constraint(std::move(antecedents), std::move(formula));
  }

  void DatapointManager::clear() {
    _constraints.clear();
    _points.clear();
    _arrays.reset();
    _dimensions.clear();
  }

  //*-- DatapointSet
  DatapointSet::DatapointSet(DatapointSet *parent)
      : _solver(parent->_solver), _parent(parent), _consistent(parent->_consistent), _constraints(parent->_constraints),
        _registered(parent->_registered), _datapoints(parent->_datapoints), _classifications(parent->_classifications),
        _unknown(parent->_unknown) {
    _solver.push();
    parent->_has_trial = true;
  }

  DatapointSet::~DatapointSet() {
    if(_parent) {
      _solver.pop();
      _parent->_has_trial = false;
    }
  }

  void DatapointSet::check_active() const {
    if(_has_trial) { throw std::logic_error("The solver is in use by a working copy"); }
  }

  DatapointSet DatapointSet::working_copy() & {
    check_active();
    return DatapointSet(this);
  }

  void DatapointSet::clear() {
    check_active();
    if(_parent) { throw std::logic_error("Cannot reset a borrowed solver"); }
    _solver.reset();
    _constraints.clear();
    _registered.clear();
    _datapoints.clear();
    _classifications.clear();
    _unknown.clear();
    _consistent = true;
  }

  Classification DatapointSet::classification(const Datapoint *point) const {
    auto it = _classifications.find(point);
    return it == _classifications.end() ? Classification::unknown : it->second;
  }

  bool DatapointSet::decided(z3::check_result result) const {
    if(result == z3::unknown) { throw SolverUnknown(_solver.reason_unknown()); }
    return result == z3::sat;
  }

  bool DatapointSet::add_constraints(const DatapointConstraints &constraints) {
    check_active();
    if(!_consistent) { return false; }
    auto previous = _constraints.size();
    for(auto constraint: constraints) {
      if(!_registered.insert(constraint).second) { continue; }
      _constraints.push_back(constraint);
      for(auto point: constraint->datapoints()) {
        if(_classifications.emplace(point, Classification::unknown).second) {
          _datapoints.push_back(point);
          _unknown.emplace(point->constant().id(), point);
        }
      }
      _solver.add(constraint->formula());
    }
    return previous == _constraints.size() || refresh();
  }

  bool DatapointSet::add_equalities(const std::vector<std::pair<const Datapoint *, const Datapoint *>> &pairs) {
    check_active();
    if(!_consistent || pairs.empty()) { return _consistent; }
    for(auto [left, right]: pairs) { _solver.add(left->constant() == right->constant()); }
    return refresh();
  }

  z3::expr_vector DatapointSet::assumptions(const Datapoints &points, Classification label) const {
    if(label == Classification::unknown) { throw std::invalid_argument("A decision requires a definite label"); }
    z3::expr_vector literals(_solver.ctx());
    for(auto point: points) {
      if(!_classifications.count(point)) { throw std::invalid_argument("Unregistered datapoint"); }
      if(classification(point) == label) { continue; }
      literals.push_back(label == Classification::positive ? point->constant() : !point->constant());
    }
    return literals;
  }

  bool DatapointSet::sat(const Datapoints &points, Classification label) {
    check_active();
    if(!_consistent) { return false; }
    auto literals = assumptions(points, label);
    return literals.empty() || decided(_solver.check(literals));
  }

  std::optional<ForceResult> DatapointSet::force(const Datapoints &points, Classification label) {
    check_active();
    if(!_consistent) { return std::nullopt; }
    auto literals = assumptions(points, label);
    ForceResult changes;
    if(literals.empty()) { return changes; }
    if(!decided(_solver.check(literals))) { return std::nullopt; }
    _solver.add(literals);
    refresh(&changes);
    return changes;
  }

  bool DatapointSet::refresh(ForceResult *changes) {
    // Assertions only accumulate within a scope. A previously forced label
    // stays forced, so request the Boolean consequences for undecided points.
    if(_unknown.empty()) {
      _consistent = decided(_solver.check());
      return _consistent;
    }
    auto &ctx = _solver.ctx();
    z3::expr_vector assumptions(ctx), variables(ctx), consequences(ctx);
    for(auto [id, point]: _unknown) { variables.push_back(point->constant()); }
    _consistent = decided(_solver.consequences(assumptions, variables, consequences));
    if(!_consistent) { return false; }

    // With no assumptions each consequence has the form true => (+/- p).
    for(const auto &consequence: consequences) {
      auto literal = consequence.arg(1);
      bool negative = literal.is_not();
      auto id = (negative ? literal.arg(0) : literal).id();
      auto point = _unknown.at(id);
      _classifications.at(point) = negative ? Classification::negative : Classification::positive;
      _unknown.erase(id);
      if(changes) { (negative ? changes->negative : changes->positive).push_back(point); }
    }
    return true;
  }

} // namespace tapis::ice
