//
// Created by Erich Essmann on 04/03/2025.
//
#include <catch2/catch_session.hpp>
#include <quest.h>

int main( int argc, char* argv[] ) {
  // your setup ...
  initQuESTEnv();

  int result = Catch::Session().run( argc, argv );

  // your clean-up...
  finalizeQuESTEnv();

  return result;
}