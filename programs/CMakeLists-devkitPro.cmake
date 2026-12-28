# Build and package Switch test applications using native CMake targets.
#
# Each CTest registration becomes a separate NRO because multiple registrations
# may invoke the same executable with different arguments.

if (NOT DEFINED ENV{DEVKITPRO})
	message(FATAL_ERROR "DEVKITPRO must point to the devkitPro installation")
endif ()

set(_devkitpro "$ENV{DEVKITPRO}")
set(_libnx "${_devkitpro}/libnx")
if (NOT EXISTS "${_devkitpro}/devkitA64/bin/aarch64-none-elf-gcc" OR
    NOT EXISTS "${_libnx}/include/switch.h")
	message(FATAL_ERROR "The devkitA64 compiler and libnx headers are required")
endif ()

find_program(SWITCH_NACPTOOL nacptool)
find_program(SWITCH_ELF2NRO elf2nro)
if (NOT SWITCH_NACPTOOL OR NOT SWITCH_ELF2NRO)
	message(FATAL_ERROR "nacptool and elf2nro must be available in PATH")
endif ()

set(SWITCH_TEST_LABEL "all" CACHE STRING "CTest label to package: all or smoke")
set_property(CACHE SWITCH_TEST_LABEL PROPERTY STRINGS all smoke)
if (NOT SWITCH_TEST_LABEL STREQUAL "all" AND NOT SWITCH_TEST_LABEL STREQUAL "smoke")
	message(FATAL_ERROR "SWITCH_TEST_LABEL must be all or smoke")
endif ()

set(SWITCH_TEST_OUTPUT_DIR "${CMAKE_BINARY_DIR}/devkitpro-test-apps" CACHE PATH
	"Directory for packaged Switch NRO applications")
set(_switch_apps_dir "${SWITCH_TEST_OUTPUT_DIR}/apps")
set(_switch_elf_dir "${CMAKE_CURRENT_BINARY_DIR}/switch-elf")
set(_switch_generated_dir "${CMAKE_CURRENT_BINARY_DIR}/switch-generated")
file(MAKE_DIRECTORY "${_switch_apps_dir}" "${SWITCH_TEST_OUTPUT_DIR}/metadata"
	"${_switch_elf_dir}" "${_switch_generated_dir}")
file(WRITE "${SWITCH_TEST_OUTPUT_DIR}/manifest.tsv" "")

function(_switch_escape_c_string output value)
	string(REPLACE "\\" "\\\\" _escaped "${value}")
	string(REPLACE "\"" "\\\"" _escaped "${_escaped}")
	string(REPLACE "\n" "\\n" _escaped "${_escaped}")
	string(REPLACE "\r" "\\r" _escaped "${_escaped}")
	set(${output} "${_escaped}" PARENT_SCOPE)
endfunction ()

get_property(_switch_tests GLOBAL PROPERTY SCTP_REGISTERED_TESTS)
if (NOT _switch_tests)
	message(FATAL_ERROR "No CTest registrations were captured for Switch packaging")
endif ()

set(_switch_outputs)
set(_switch_count 0)
foreach (_test_name IN LISTS _switch_tests)
	get_property(_test_command GLOBAL PROPERTY "SCTP_TEST_COMMAND_${_test_name}")
	list(GET _test_command 0 _test_executable)
	get_target_property(_test_sources "${_test_executable}" SOURCES)
	if (NOT _test_sources)
		message(FATAL_ERROR "CTest test ${_test_name} refers to unknown target ${_test_executable}")
	endif ()

	set(_test_source "")
	foreach (_candidate IN LISTS _test_sources)
		get_filename_component(_candidate_ext "${_candidate}" EXT)
		get_filename_component(_candidate_name "${_candidate}" NAME)
		if (_candidate_ext STREQUAL ".c" AND
		    NOT _candidate_name STREQUAL "programs_helper.c" AND
		    NOT _candidate_name STREQUAL "stdio_switch.c")
			set(_test_source "${_candidate}")
			break ()
		endif ()
	endforeach ()
	if (NOT _test_source)
		message(FATAL_ERROR "Could not identify the C source for Switch test ${_test_name}")
	endif ()
	if (NOT IS_ABSOLUTE "${_test_source}")
		set(_test_source "${CMAKE_CURRENT_SOURCE_DIR}/${_test_source}")
	endif ()

	get_property(_test_labels TEST "${_test_name}" PROPERTY LABELS)
	list(FIND _test_labels "smoke" _smoke_index)
	if (SWITCH_TEST_LABEL STREQUAL "smoke" AND _smoke_index EQUAL -1)
		continue ()
	endif ()
	get_property(_test_timeout TEST "${_test_name}" PROPERTY TIMEOUT)
	if (NOT _test_timeout OR _test_timeout MATCHES "NOTFOUND")
		set(_test_timeout 120)
	endif ()
	math(EXPR _test_duration_ms "${_test_timeout} * 1000")

	get_target_property(_test_definitions "${_test_executable}" COMPILE_DEFINITIONS)
	if (NOT _test_definitions OR _test_definitions MATCHES "NOTFOUND")
		set(_test_definitions)
	endif ()
	get_target_property(_test_includes "${_test_executable}" INCLUDE_DIRECTORIES)
	if (NOT _test_includes OR _test_includes MATCHES "NOTFOUND")
		set(_test_includes)
	endif ()
	get_target_property(_test_options "${_test_executable}" COMPILE_OPTIONS)
	if (NOT _test_options OR _test_options MATCHES "NOTFOUND")
		set(_test_options)
	endif ()

	set(_object_target "switch_objects_${_test_name}")
	set(_app_target "switch_app_${_test_name}")
	set(_entry_source "${_switch_generated_dir}/${_test_name}.c")
	set(_nacp "${SWITCH_TEST_OUTPUT_DIR}/metadata/${_test_name}.nacp")
	set(_nro "${_switch_apps_dir}/${_test_name}.nro")

	set(_object_sources "${_test_source}" "${CMAKE_CURRENT_SOURCE_DIR}/programs_helper.c")
	set(_stdio_source "${CMAKE_CURRENT_SOURCE_DIR}/stdio_switch.c")
	if (EXISTS "${_stdio_source}")
		list(APPEND _object_sources "${_stdio_source}")
	endif ()
	add_library(${_object_target} OBJECT ${_object_sources})
	target_compile_definitions(${_object_target} PRIVATE ${_test_definitions} main=usrsctp_test_main)
	target_include_directories(${_object_target} PRIVATE
		${CMAKE_CURRENT_SOURCE_DIR}
		${CMAKE_SOURCE_DIR}/usrsctplib
		${_libnx}/include
		${_test_includes}
	)
	target_compile_options(${_object_target} PRIVATE
		-O2 -Wno-pedantic -include arpa/inet.h ${_test_options}
	)

	set(_entry_source_text "#include <stddef.h>\n")
	file(READ "${_test_source}" _test_source_text)
	if (_test_source_text MATCHES "main[ \t]*\\\\([ \t]*void[ \t]*\\\\)")
		set(_entry_source_text "${_entry_source_text}extern int usrsctp_test_main(void);\nint main(void) { return usrsctp_test_main(); }\n")
	else ()
		set(_entry_source_text "${_entry_source_text}extern int usrsctp_test_main(int, char **);\n#include <switch.h>\nint main(void) { ")
		_switch_escape_c_string(_escaped_arg "${_test_name}")
		set(_quote "\"")
		set(_argv_initializer "${_quote}${_escaped_arg}${_quote}")
		set(_switch_argc 1)
		list(REMOVE_AT _test_command 0)
		foreach (_argument IN LISTS _test_command)
			_switch_escape_c_string(_escaped_arg "${_argument}")
			set(_argv_initializer "${_argv_initializer}, ${_quote}${_escaped_arg}${_quote}")
			math(EXPR _switch_argc "${_switch_argc} + 1")
		endforeach ()
		set(_entry_source_text "${_entry_source_text}char *argv[] = {${_argv_initializer}, NULL}; int result = usrsctp_test_main(${_switch_argc}, argv); return result; }\n")
	endif ()
	file(WRITE "${_entry_source}" "${_entry_source_text}")

	add_executable(${_app_target} "${_entry_source}" $<TARGET_OBJECTS:${_object_target}>)
	set_target_properties(${_app_target} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${_switch_elf_dir}")
	target_include_directories(${_app_target} PRIVATE "${_libnx}/include")
	target_link_libraries(${_app_target} PRIVATE usrsctp pthread nx)
	set(_link_flags "-specs=${_libnx}/switch.specs -march=armv8-a -mtune=cortex-a57 -mtp=soft -fPIE -L${_libnx}/lib")
	if (EXISTS "${_stdio_source}")
		set(_link_flags "${_link_flags} -Wl,--wrap=printf -Wl,--wrap=fprintf -Wl,--wrap=perror")
	endif ()
	set_property(TARGET ${_app_target} APPEND_STRING PROPERTY LINK_FLAGS " ${_link_flags}")

	add_custom_command(
		OUTPUT "${_nro}" "${_nacp}"
		COMMAND ${CMAKE_COMMAND} -E make_directory "${_switch_apps_dir}" "${SWITCH_TEST_OUTPUT_DIR}/metadata"
		COMMAND "${SWITCH_NACPTOOL}" --create "${_test_name}" usrsctp 0.1.0 "${_nacp}"
		COMMAND "${SWITCH_ELF2NRO}" "$<TARGET_FILE:${_app_target}>" "${_nro}" "--nacp=${_nacp}"
		DEPENDS ${_app_target}
		VERBATIM
		COMMENT "Packaging Switch CTest application ${_test_name}"
	)
	list(APPEND _switch_outputs "${_nro}" "${_nacp}")
	file(APPEND "${SWITCH_TEST_OUTPUT_DIR}/manifest.tsv" "${_test_name}\t${_test_duration_ms}\n")
	math(EXPR _switch_count "${_switch_count} + 1")
endforeach ()

if (NOT _switch_count)
	message(FATAL_ERROR "No tests matched SWITCH_TEST_LABEL=${SWITCH_TEST_LABEL}")
endif ()

add_custom_target(devkitpro-test-apps DEPENDS ${_switch_outputs})
message(STATUS "Configured ${_switch_count} Switch NRO applications (label: ${SWITCH_TEST_LABEL})")
