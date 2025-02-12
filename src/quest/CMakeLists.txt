set(ENABLE_TESTING OFF)
set(DOWNLOAD_CATCH2 OFF)

add_subdirectory(QuEST)


add_library(quest_mod)

add_library(rr_qsvt::quest ALIAS quest_mod)
target_link_libraries(quest_mod PRIVATE rr_qsvt_options rr_qsvt_warnings)
target_link_libraries(quest_mod PRIVATE QuEST::QuEST)

target_link_libraries(quest_mod PRIVATE utilities)

target_sources(quest_mod
		PUBLIC
		FILE_SET rr_qsvt_module TYPE CXX_MODULES
		FILES quest.ixx
)