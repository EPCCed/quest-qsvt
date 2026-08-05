function(_quest_qsvt_canonicalize_existing_paths OUTPUT)
	set(_quest_qsvt_canonical_paths)
	foreach(_quest_qsvt_path IN LISTS ARGN)
		if(NOT EXISTS "${_quest_qsvt_path}")
			message(FATAL_ERROR "Doxygen input path does not exist: ${_quest_qsvt_path}")
		endif()
		file(
			REAL_PATH "${_quest_qsvt_path}"
			_quest_qsvt_canonical_path
			BASE_DIRECTORY "${PROJECT_SOURCE_DIR}"
		)
		list(APPEND _quest_qsvt_canonical_paths "${_quest_qsvt_canonical_path}")
	endforeach()
	set("${OUTPUT}" "${_quest_qsvt_canonical_paths}" PARENT_SCOPE)
endfunction()

function(_quest_qsvt_append_public_header_set TARGET OUTPUT)
	get_target_property(_quest_qsvt_header_sets "${TARGET}" INTERFACE_HEADER_SETS)
	foreach(_quest_qsvt_header_set IN LISTS _quest_qsvt_header_sets)
		get_target_property(
			_quest_qsvt_headers
			"${TARGET}"
			"HEADER_SET_${_quest_qsvt_header_set}"
		)
		list(APPEND _quest_qsvt_public_headers ${_quest_qsvt_headers})
	endforeach()
	set("${OUTPUT}" "${_quest_qsvt_public_headers}" PARENT_SCOPE)
endfunction()

function(quest_qsvt_enable_doxygen DOXYGEN_THEME)
	_quest_qsvt_canonicalize_existing_paths(
		_quest_qsvt_doxygen_roots
		"${PROJECT_SOURCE_DIR}"
		"${CMAKE_CURRENT_BINARY_DIR}"
	)
	list(GET _quest_qsvt_doxygen_roots 0 _quest_qsvt_doxygen_source_root)
	list(GET _quest_qsvt_doxygen_roots 1 _quest_qsvt_doxygen_binary_root)

	# If not specified, use the top readme file as the first page
	if((NOT DOXYGEN_USE_MDFILE_AS_MAINPAGE) AND EXISTS "${_quest_qsvt_doxygen_source_root}/README.md")
		set(DOXYGEN_USE_MDFILE_AS_MAINPAGE "${_quest_qsvt_doxygen_source_root}/README.md")
	endif()
	if(DOXYGEN_USE_MDFILE_AS_MAINPAGE)
		_quest_qsvt_canonicalize_existing_paths(
			DOXYGEN_USE_MDFILE_AS_MAINPAGE
			"${DOXYGEN_USE_MDFILE_AS_MAINPAGE}"
		)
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
	set(DOXYGEN_FILE_PATTERNS "*.md" "*.hpp" "*.cpp")
	# These declarations are parser context for explicit specializations in the
	# public headers.  They expand only while Doxygen parses those headers: no
	# shim translation unit is an INPUT, so there is no generated shim file,
	# search entry, or external namespace page.
	set(DOXYGEN_MACRO_EXPANSION YES)
	set(DOXYGEN_EXPAND_ONLY_PREDEF YES)
	set(DOXYGEN_PREDEFINED
		"DOXYGEN=1"
		"QUEST_QSVT_DOXYGEN_AUTODIFF_TRAITS=namespace autodiff { namespace detail { template <typename T> struct ArithmeticTraits\\\\; } }"
		"QUEST_QSVT_DOXYGEN_GLAZE_META=namespace glz { template <typename T> struct meta\\\\; template <typename... T> constexpr int enumerate(T&&...)\\\\; }"
	)
	set(DOXYGEN_EXPAND_AS_DEFINED
		QUEST_QSVT_DOXYGEN_AUTODIFF_TRAITS
		QUEST_QSVT_DOXYGEN_GLAZE_META
	)
	set(DOXYGEN_EXCLUDE_SYMBOLS
		"autodiff*"
		"glz*"
		"qsvt_tools::circuit::detail*"
	)

	# If not specified, exclude the vcpkg files and the files CMake downloads under _deps (like project_options)
	if(NOT DOXYGEN_EXCLUDE_PATTERNS)
		set(DOXYGEN_EXCLUDE_PATTERNS
				"${_quest_qsvt_doxygen_binary_root}/vcpkg_installed/*"
				"${_quest_qsvt_doxygen_binary_root}/_deps/*"
				"${_quest_qsvt_doxygen_source_root}/out/*"
				"${_quest_qsvt_doxygen_source_root}/extern/*"
				"${_quest_qsvt_doxygen_source_root}/test/*"
				"${_quest_qsvt_doxygen_source_root}/docs/history/*"
				"${_quest_qsvt_doxygen_source_root}/docs/plans/*"
				"${_quest_qsvt_doxygen_source_root}/docs/superpowers/*"
				"${_quest_qsvt_doxygen_source_root}/docs/figures/*"
				"*/detail/*"
		)
	endif()
	if(NOT quest_qsvt_ENABLE_QUEST)
		list(APPEND DOXYGEN_EXCLUDE_PATTERNS
			"${_quest_qsvt_doxygen_source_root}/src/qsvt_tools/include/backend/quest_executor.hpp"
			"${_quest_qsvt_doxygen_source_root}/src/qsvt_tools/include/backend/quest_transforms.hpp"
			"${_quest_qsvt_doxygen_source_root}/src/qsvt_tools/include/backend/quest_diagnostics.hpp"
			"${_quest_qsvt_doxygen_source_root}/src/qsvt_tools/include/hadamard.hpp"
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
	file(
		GLOB _quest_qsvt_documentation_figures
		CONFIGURE_DEPENDS
		"${_quest_qsvt_doxygen_source_root}/docs/figures/*.svg"
	)
	list(SORT _quest_qsvt_documentation_figures)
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

	# Inputs are deliberately exact: active Markdown plus the active
	# configuration's installed public-header FILE_SETs. This keeps conditional
	# APIs (such as convert and the QuEST executor) out of a backend-neutral
	# build rather than discovering them through a broad include-directory scan.
	set(_quest_qsvt_doxygen_inputs
		"${_quest_qsvt_doxygen_source_root}/README.md"
		"${_quest_qsvt_doxygen_source_root}/docs"
	)
	set(_quest_qsvt_documented_targets
		qsvt_config
		utilities
		intervals
		qsp_phase_conventions
		qsp_utils
		qsp_solver
		qsp_tools
		io_manager
		block_encoding_io
		json_reader
		matrix_reader
		state_vector_io
		qsvt_circuit_core
		qsvt_transforms
		qsvt_analysis
	)
	if(quest_qsvt_ENABLE_QUEST)
		list(APPEND _quest_qsvt_documented_targets
			convert
			qsvt_quest_executor
			qsvt_hadamard
			qsvt_quest_diagnostics
		)
	endif()
	foreach(_quest_qsvt_target IN LISTS _quest_qsvt_documented_targets)
		_quest_qsvt_append_public_header_set(
			"${_quest_qsvt_target}"
			_quest_qsvt_target_headers
		)
		list(APPEND _quest_qsvt_doxygen_inputs ${_quest_qsvt_target_headers})
	endforeach()
	# Source examples are opt-in and may contain C++ translation units. Their
	# directory is the only source root included; implementation source trees
	# remain absent from Doxygen's input list.
	if(EXISTS "${_quest_qsvt_doxygen_source_root}/examples")
		list(APPEND _quest_qsvt_doxygen_inputs "${_quest_qsvt_doxygen_source_root}/examples")
	endif()
	_quest_qsvt_canonicalize_existing_paths(
		_quest_qsvt_doxygen_inputs
		${_quest_qsvt_doxygen_inputs}
	)

	doxygen_add_docs(
		quest-qsvt-docs ALL ${_quest_qsvt_doxygen_inputs}
		COMMENT "Generating documentation - entry file: ${CMAKE_CURRENT_BINARY_DIR}/html/index.html"
	)
	# A documentation build must not retain pages or staged figures from a
	# previous input set. The ordered stage target then copies only committed
	# rendered assets, so Markdown paths such as ../figures/example.svg resolve
	# from the generated HTML tree without invoking a renderer during the build.
	add_custom_target(
		quest-qsvt-docs-clean
		COMMAND ${CMAKE_COMMAND} -E rm -rf
			"${DOXYGEN_OUTPUT_DIRECTORY}/html"
			"${DOXYGEN_OUTPUT_DIRECTORY}/figures"
		COMMENT "Clearing generated Doxygen HTML and staged figures"
	)
	add_custom_target(
		quest-qsvt-docs-stage-figures
		COMMAND ${CMAKE_COMMAND} -E make_directory
			"${DOXYGEN_OUTPUT_DIRECTORY}/figures"
		COMMAND ${CMAKE_COMMAND} -E copy_if_different
			${_quest_qsvt_documentation_figures}
			"${DOXYGEN_OUTPUT_DIRECTORY}/figures"
		COMMENT "Staging committed documentation figures"
		COMMAND_EXPAND_LISTS
		VERBATIM
	)
	add_dependencies(quest-qsvt-docs-stage-figures quest-qsvt-docs-clean)
	add_dependencies(quest-qsvt-docs quest-qsvt-docs-stage-figures)
endfunction()
