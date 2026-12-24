//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

#include <variant>
#include "tapis/problem.hh"

namespace tapis {

  //*-- VerificationResult
  struct Unsafe {};
  struct Unknown {};
  using VerificationResult = std::variant<Solution, Unsafe, Unknown>;

} // namespace tapis
