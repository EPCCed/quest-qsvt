include_guard(GLOBAL)

function(_quest_qsvt_ir_targets_in_directory directory output)
	set(result)
	get_property(subdirectories DIRECTORY "${directory}" PROPERTY SUBDIRECTORIES)
	foreach(subdirectory IN LISTS subdirectories)
		_quest_qsvt_ir_targets_in_directory("${subdirectory}" nested)
		list(APPEND result ${nested})
	endforeach()
	get_property(current DIRECTORY "${directory}" PROPERTY BUILDSYSTEM_TARGETS)
	list(APPEND result ${current})
	set(${output} "${result}" PARENT_SCOPE)
endfunction()

function(_quest_qsvt_ir_canonical_target target output)
	get_target_property(aliased "${target}" ALIASED_TARGET)
	if(aliased)
		set(${output} "${aliased}" PARENT_SCOPE)
	else()
		set(${output} "${target}" PARENT_SCOPE)
	endif()
endfunction()

function(_quest_qsvt_ir_referenced_targets item output)
	set(result)
	if(TARGET "${item}")
		_quest_qsvt_ir_canonical_target("${item}" canonical)
		list(APPEND result "${canonical}")
	endif()

	# Link interfaces may embed targets in arbitrarily nested generator
	# expressions. Extract target-shaped tokens conservatively, then retain only
	# names which CMake knows to be targets. This deliberately audits inactive
	# branches too: family isolation is an admission rule, not a configuration-
	# dependent link-order property.
	string(
		REGEX MATCHALL
		"[A-Za-z0-9_.+-]+(::[A-Za-z0-9_.+-]+)?"
		candidates
		"${item}"
	)
	foreach(candidate IN LISTS candidates)
		if(TARGET "${candidate}")
			_quest_qsvt_ir_canonical_target("${candidate}" canonical)
			list(APPEND result "${canonical}")
		endif()
	endforeach()
	list(REMOVE_DUPLICATES result)
	set(${output} "${result}" PARENT_SCOPE)
endfunction()

function(_quest_qsvt_ir_register_compatibility_guard target)
	get_target_property(imported "${target}" IMPORTED)
	get_target_property(type "${target}" TYPE)
	if(imported OR NOT type MATCHES
			"^(EXECUTABLE|STATIC_LIBRARY|SHARED_LIBRARY|MODULE_LIBRARY|OBJECT_LIBRARY|INTERFACE_LIBRARY)$")
		return()
	endif()

	get_target_property(
		compatible_properties
		"${target}"
		COMPATIBLE_INTERFACE_STRING
	)
	if(NOT compatible_properties OR compatible_properties MATCHES "-NOTFOUND$")
		set(compatible_properties)
	endif()
	if(NOT QSVT_CIRCUIT_IR_FAMILY IN_LIST compatible_properties)
		set_property(
			TARGET "${target}"
			APPEND PROPERTY
				COMPATIBLE_INTERFACE_STRING QSVT_CIRCUIT_IR_FAMILY
		)
	endif()
endfunction()

function(quest_qsvt_audit_circuit_ir_link_closures)
	_quest_qsvt_ir_targets_in_directory("${CMAKE_SOURCE_DIR}" roots)
	list(REMOVE_DUPLICATES roots)

	foreach(root IN LISTS roots)
		_quest_qsvt_ir_canonical_target("${root}" canonical_root)
		set(queue "${canonical_root}")
		set(visited)
		set(families)
		set(witnesses)
		set(has_ir_family FALSE)

		while(queue)
			list(POP_FRONT queue current)
			if(current IN_LIST visited OR NOT TARGET "${current}")
				continue()
			endif()
			list(APPEND visited "${current}")

			get_target_property(family "${current}" QSVT_CIRCUIT_IR_FAMILY)
			if(family AND NOT family MATCHES "-NOTFOUND$")
				set(has_ir_family TRUE)
				list(APPEND families "${family}")
				list(APPEND witnesses "${family}:${current}")
			endif()
			get_target_property(
				interface_family
				"${current}"
				INTERFACE_QSVT_CIRCUIT_IR_FAMILY
			)
			if(interface_family AND NOT interface_family MATCHES "-NOTFOUND$")
				set(has_ir_family TRUE)
			endif()

			foreach(
				property
				LINK_LIBRARIES
				INTERFACE_LINK_LIBRARIES
				INTERFACE_LINK_LIBRARIES_DIRECT
			)
				get_target_property(links "${current}" "${property}")
				if(NOT links OR links MATCHES "-NOTFOUND$")
					continue()
				endif()
				foreach(link IN LISTS links)
					_quest_qsvt_ir_referenced_targets("${link}" linked_targets)
					list(APPEND queue ${linked_targets})
				endforeach()
			endforeach()

			foreach(property SOURCES INTERFACE_SOURCES)
				get_target_property(sources "${current}" "${property}")
				if(NOT sources OR sources MATCHES "-NOTFOUND$")
					continue()
				endif()
				foreach(source IN LISTS sources)
					if(source MATCHES "\\$<TARGET_OBJECTS:")
						_quest_qsvt_ir_referenced_targets("${source}" object_targets)
						list(APPEND queue ${object_targets})
					endif()
				endforeach()
			endforeach()
		endwhile()

		list(REMOVE_DUPLICATES families)
		list(LENGTH families family_count)
		if(has_ir_family)
			_quest_qsvt_ir_register_compatibility_guard("${canonical_root}")
		endif()
		if(family_count GREATER 1)
			list(REMOVE_DUPLICATES witnesses)
			message(FATAL_ERROR
				"quest-qsvt circuit IR family isolation violation: target '${root}' "
				"has a mixed legacy/typed recursive link closure (${witnesses}). "
				"Exchange checked artifacts across a process boundary instead."
			)
		endif()
	endforeach()
endfunction()
