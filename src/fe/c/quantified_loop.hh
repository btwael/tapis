//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

namespace clang {
  class ForStmt;
}

namespace tapis::fe::c {

  class CompilerSession;
  class ExprCompiler;
  class PathSet;

  /// Return false without changing the paths or emitting clauses if the loop needs an invariant.
  bool compile_quantified_loop(clang::ForStmt *stmt, PathSet &paths, CompilerSession &session,
                               ExprCompiler &expressions);

} // namespace tapis::fe::c
