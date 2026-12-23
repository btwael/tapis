//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <set>
#include <vector>

namespace clang {
  class FunctionDecl;
  class VarDecl;
} // namespace clang

namespace tapis::fe::c {

  /// Identify assigned variables, including writes through array arguments.
  std::set<const clang::VarDecl *> modified_variables(const std::vector<clang::FunctionDecl *> &functions);

} // namespace tapis::fe::c
