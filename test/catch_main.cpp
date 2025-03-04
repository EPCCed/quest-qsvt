//
// Created by Erich Essmann on 04/03/2025.
//
#include <catch2/catch_session.hpp>

import quest;

int main( int argc, char* argv[] ) {
  // your setup ...
  quest::initQuESTEnv();

  int result = Catch::Session().run( argc, argv );

  // your clean-up...
  quest::finalizeQuESTEnv();

  return result;
}