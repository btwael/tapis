//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include "tapis/fe/c/frontend.hh"

#include <fstream>
#include <iterator>
#include <stdexcept>
#include "clang/Tooling/Tooling.h"
#include "compiler.hh"

namespace tapis::fe::c {

  //*-- compile()
  Problem compile(tf::Context &context, const std::string &source, const std::string &filename,
                  const Options &options) {
    const std::string prelude = "typedef enum { true = 1, false = 0 } bool;\n\n"
                                "void _requires(const char *);\n\n"
                                "void _ensures(const char *);\n\n";
    const std::vector<std::string> arguments = {"-Wno-implicit-function-declaration", "-Wno-main",
                                                "-Wno-main-return-type", "-Wno-comment"};
    auto ast = clang::tooling::buildASTFromCodeWithArgs(prelude + source, arguments, filename);
    if(!ast || ast->getDiagnostics().hasErrorOccurred()) { throw std::runtime_error("Could not compile " + filename); }
    CompilerSession session(ast->getASTContext(), context, options);
    return compile_program(session);
  }

  Problem compile_file(tf::Context &context, const std::string &filename, const Options &options) {
    std::ifstream input(filename);
    if(!input) throw std::runtime_error("Could not open " + filename);
    std::string source(std::istreambuf_iterator<char>{input}, {});
    return compile(context, source, filename, options);
  }

} // namespace tapis::fe::c
