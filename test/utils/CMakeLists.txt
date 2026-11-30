quest_qsvt_add_test(
	unit_tests_utils
	SOURCES unit_tests_utils.cpp unit_test_dct.cpp
	LIBRARIES quest_qsvt::utilities quest_qsvt::qsvt_config spdlog::spdlog_header_only
)

if(quest_qsvt_ENABLE_QUEST)
	quest_qsvt_add_test(
		unit_tests_conversion QUEST
		SOURCES unit_test_conversion.cpp
		LIBRARIES quest_qsvt::utilities quest_qsvt::qsvt_config quest_qsvt::convert
	)
endif()
