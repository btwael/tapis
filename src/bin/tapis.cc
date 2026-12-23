//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

#include <iostream>
#include "tapis/driver.hh"
#include "tapis/fe/c/frontend.hh"

int main(int argc, char *argv[]) try {
  if(!tapis::get_options().parse(argc, argv)) return 10;
  return tapis::Driver().run();
} catch(const tapis::fe::c::UnsupportedConstruct &error) {
  std::cerr << error.what() << "\n";
  return 10;
} catch(const std::exception &error) {
  std::cerr << "Error: " << error.what() << "\n";
  return 1;
}
