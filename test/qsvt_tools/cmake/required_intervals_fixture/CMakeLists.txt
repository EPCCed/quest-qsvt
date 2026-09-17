cmake_minimum_required(VERSION 3.28)
project(required_intervals_fixture LANGUAGES NONE)

include("${QUEST_QSVT_SOURCE_DIR}/cmake/RequireIntervals.cmake")

set(quest_qsvt_ENABLE_INTERVALS OFF)
quest_qsvt_require_intervals()

# This intentionally dangling dependency must never be reached. The production
# option check is required to reject the configuration first.
add_library(qsp_utils INTERFACE)
target_link_libraries(qsp_utils INTERFACE quest_qsvt::intervals)
