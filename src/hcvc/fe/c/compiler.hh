//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#pragma once

namespace clang {
  class ASTContext;
}

namespace hcvc {

  class Context;
  class Module;

  namespace fe::c {

    //*-- Compiler
    class Compiler {
    public:
      Compiler(clang::ASTContext &ast, Context &context);

      //*- methods

      Module *compile();

    private:
      clang::ASTContext &_ast;
      Context &_context;
    };

  }

}
