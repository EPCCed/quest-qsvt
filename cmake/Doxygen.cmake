function(quest_qsvt_enable_doxygen DOXYGEN_THEME)
	# If not specified, use the top readme file as the first page
	if((NOT DOXYGEN_USE_MDFILE_AS_MAINPAGE) AND EXISTS "${PROJECT_SOURCE_DIR}/README.md")
		set(DOXYGEN_USE_MDFILE_AS_MAINPAGE "${PROJECT_SOURCE_DIR}/README.md")
	endif()

	# set better defaults for doxygen
	set(DOXYGEN_QUIET YES)
	# Doxygen 1.16 emits colliding call-graph artifacts for overloaded template
	# functions. Keep class and manual diagrams, but omit unstable call graphs so
	# warning-fatal builds remain reproducible.
	set(DOXYGEN_CALLER_GRAPH NO)
	set(DOXYGEN_CALL_GRAPH NO)
	set(DOXYGEN_EXTRACT_ALL YES)
	set(DOXYGEN_GENERATE_TREEVIEW YES)
	# svg files are much smaller than jpeg and png, and yet they have higher quality
	set(DOXYGEN_DOT_IMAGE_FORMAT svg)
	set(DOXYGEN_DOT_TRANSPARENT YES)
	set(DOXYGEN_WARN_AS_ERROR YES)
	set(DOXYGEN_FILE_PATTERNS "*.md" "*.hpp")
	set(DOXYGEN_PREDEFINED "DOXYGEN=1")

	# If not specified, exclude the vcpkg files and the files CMake downloads under _deps (like project_options)
	if(NOT DOXYGEN_EXCLUDE_PATTERNS)
	set(DOXYGEN_EXCLUDE_PATTERNS
				"${CMAKE_CURRENT_BINARY_DIR}/vcpkg_installed/*"
				"${CMAKE_CURRENT_BINARY_DIR}/_deps/*"
				"${PROJECT_SOURCE_DIR}/out/*"
				"${PROJECT_SOURCE_DIR}/extern/*"
				"${PROJECT_SOURCE_DIR}/test/*"
				"${PROJECT_SOURCE_DIR}/docs/history/*"
				"${PROJECT_SOURCE_DIR}/docs/plans/*"
				"${PROJECT_SOURCE_DIR}/docs/superpowers/*"
				"${PROJECT_SOURCE_DIR}/docs/figures/*"
				"*/detail/*"
		)
	endif()
	if(NOT quest_qsvt_ENABLE_QUEST)
		list(APPEND DOXYGEN_EXCLUDE_PATTERNS
			"${PROJECT_SOURCE_DIR}/src/qsvt_tools/include/backend/quest_executor.hpp"
			"${PROJECT_SOURCE_DIR}/src/qsvt_tools/include/backend/quest_transforms.hpp"
			"${PROJECT_SOURCE_DIR}/src/qsvt_tools/include/backend/quest_diagnostics.hpp"
			"${PROJECT_SOURCE_DIR}/src/qsvt_tools/include/hadamard.hpp"
		)
	endif()

	if("${DOXYGEN_THEME}" STREQUAL "")
		set(DOXYGEN_THEME "awesome-sidebar")
	endif()

	if("${DOXYGEN_THEME}" STREQUAL "awesome" OR "${DOXYGEN_THEME}" STREQUAL "awesome-sidebar")
		# Keep the CSS release reproducible; the commit is Doxygen Awesome v2.4.2.
		include(FetchContent)
		FetchContent_Declare(
			doxygen-awesome-css
			URL https://github.com/jothepro/doxygen-awesome-css/archive/d52eafe3e9303399fda15661f3d7bb8fe3d7eabc.zip
		)
		FetchContent_MakeAvailable(doxygen-awesome-css)

		# Save the location the files were cloned into This allows us to get the path to doxygen-awesome.css
		FetchContent_GetProperties(doxygen-awesome-css SOURCE_DIR AWESOME_CSS_DIR)

		if("${DOXYGEN_THEME}" STREQUAL "awesome" OR "${DOXYGEN_THEME}" STREQUAL "awesome-sidebar")
			set(DOXYGEN_HTML_EXTRA_STYLESHEET "${AWESOME_CSS_DIR}/doxygen-awesome.css")
		endif()
		if("${DOXYGEN_THEME}" STREQUAL "awesome-sidebar")
			set(DOXYGEN_HTML_EXTRA_STYLESHEET ${DOXYGEN_HTML_EXTRA_STYLESHEET}
																				"${AWESOME_CSS_DIR}/doxygen-awesome-sidebar-only.css"
			)
		endif()
	else()
		# use the original doxygen theme
	endif()

	# find doxygen and dot if available
	find_package(Doxygen REQUIRED OPTIONAL_COMPONENTS dot)

	message(STATUS "Adding `quest-qsvt-docs` target that builds the documentation.")

	set(DOXYGEN_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/docs")
	set(DOXYGEN_BUILTIN_STL_SUPPORT YES)
	set(DOXYGEN_MULTILINE_CPP_IS_BRIEF YES)
	set(DOXYGEN_NUM_PROC_THREADS 0)
	set(DOXYGEN_HIDE_UNDOC_MEMBERS NO)
	set(DOXYGEN_HIDE_UNDOC_CLASSES NO)
	set(DOXYGEN_HIDE_UNDOC_NAMESPACES NO)
	set(DOXYGEN_HIDE_FRIEND_COMPOUNDS NO)
	# Clang parsing needs toolchain resource discovery that is not portable across
	# supported documentation hosts. The curated public headers parse reliably
	# with Doxygen's native parser, and warnings remain fatal.
	set(DOXYGEN_CLANG_ASSISTED_PARSING NO)
	set(DOXYGEN_GENERATE_LATEX YES)
	set(DOXYGEN_USE_MATHJAX YES)
	set(DOXYGEN_MATHJAX_VERSION MathJax_4)
	set(DOXYGEN_MATHJAX_FORMAT chtml)
	set(DOXYGEN_MATHJAX_EXTENSIONS mathtools)
	set(DOXYGEN_ALIASES "complexity=\\xrefitem complexity \\\"Complexity\\\" \\\"Complexity\\\"")

	# Inputs are deliberately exact: active Markdown, examples, and every
	# installed public-header root, including headers configured above. Do not
	# filter generated roots with EXISTS; this function is ordered after
	# configured_files precisely so the generated API is included in every target.
	set(_quest_qsvt_doxygen_inputs
		"${PROJECT_SOURCE_DIR}/docs/doxygen/external_template_stubs.hpp"
		"${PROJECT_SOURCE_DIR}/README.md"
		"${PROJECT_SOURCE_DIR}/docs"
		"${CMAKE_BINARY_DIR}/configured_files/include/config/config.hpp"
		"${CMAKE_BINARY_DIR}/configured_files/include/config/eigen.hpp"
		"${PROJECT_SOURCE_DIR}/src/qsp_tools/qsp.hpp"
		"${PROJECT_SOURCE_DIR}/src/io/io_manager.hpp"
		"${PROJECT_SOURCE_DIR}/src/intervals/include"
		"${PROJECT_SOURCE_DIR}/src/io/block_encoding/include"
		"${PROJECT_SOURCE_DIR}/src/io/json_reader/include"
		"${PROJECT_SOURCE_DIR}/src/io/matrix_reader/include/matrix_reader.hpp"
		"${PROJECT_SOURCE_DIR}/src/io/state_vector/include"
		"${PROJECT_SOURCE_DIR}/src/qsp_tools/conventions/include"
		"${PROJECT_SOURCE_DIR}/src/qsp_tools/solvers/include"
		"${PROJECT_SOURCE_DIR}/src/qsp_tools/utils/include"
		"${PROJECT_SOURCE_DIR}/src/qsvt_tools/include"
		"${PROJECT_SOURCE_DIR}/src/utils/include"
	)
	# Examples are an optional source directory in this revision. Generated
	# headers above are intentionally unconditional; they are configured first.
	if(EXISTS "${PROJECT_SOURCE_DIR}/examples")
		list(APPEND _quest_qsvt_doxygen_inputs "${PROJECT_SOURCE_DIR}/examples")
	endif()

	doxygen_add_docs(
		quest-qsvt-docs ALL ${_quest_qsvt_doxygen_inputs}
		COMMENT "Generating documentation - entry file: ${CMAKE_CURRENT_BINARY_DIR}/html/index.html"
	)
endfunction()
