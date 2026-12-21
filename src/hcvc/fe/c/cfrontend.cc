//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "hcvc/fe/c/cfrontend.hh"

#include <cstdlib>
#include <string>
#include <vector>
#include "clang/Tooling/Tooling.h"
#include "compiler.hh"

namespace hcvc::fe {

  //*-- CFrontend
  CFrontend::CFrontend() = default;

  CFrontend::~CFrontend() = default;

  hcvc::Module *CFrontend::process(const hcvc::Source &source) {
    const std::string prelude = "typedef enum { true = 1, false = 0 } bool;\n\n"
                                "void _requires(const char *);\n\n"
                                "void _ensures(const char *);\n\n";
    const std::vector<std::string> arguments = {
        "-Wno-implicit-function-declaration", "-Wno-main", "-Wno-main-return-type", "-Wno-comment"
    };
    auto ast = clang::tooling::buildASTFromCodeWithArgs(prelude + source.content(), arguments, source.path());
    if(!ast || ast->getDiagnostics().hasErrorOccurred()) std::exit(1);
    c::Compiler compiler(ast->getASTContext(), _context);
    return compiler.compile();
  }

}
