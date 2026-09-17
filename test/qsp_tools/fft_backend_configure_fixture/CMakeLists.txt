cmake_minimum_required(VERSION 3.30)

project(quest_qsvt_invalid_fft_backend_fixture LANGUAGES NONE)

# ProjectOptions is the production authority.  The fixture-local module shims
# preserve its top-level relative include layout without configuring the full
# dependency graph.
include("${QUEST_QSVT_SOURCE_DIR}/ProjectOptions.cmake")

quest_qsvt_setup_options()
