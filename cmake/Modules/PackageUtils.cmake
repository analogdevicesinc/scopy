#
# Copyright (c) 2025 Analog Devices Inc.
#
# This file is part of Scopy
# (see https://www.github.com/analogdevicesinc/scopy).
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program. If not, see <https://www.gnu.org/licenses/>.
#

# cmake/PackageUtils.cmake

function(scopy_plugin_is_static plugin result)
	if(SCOPY_STATIC_PLUGINS STREQUAL "ALL" OR "${plugin}" IN_LIST SCOPY_STATIC_PLUGINS)
		set(${result} ON PARENT_SCOPE)
	else()
		set(${result} OFF PARENT_SCOPE)
	endif()
endfunction()

function(scopy_add_plugin target)
	cmake_parse_arguments(
		ARG
		""
		"CLASS_NAME"
		"SOURCES;QRC"
		${ARGN}
	)
	get_filename_component(plugin ${CMAKE_CURRENT_SOURCE_DIR} NAME)
	# if the plugin has CLASS_NAME passed when calling scopy_add_plugin(), it is static-capable
	set(is_static OFF)
	if(ARG_CLASS_NAME)
		set_property(GLOBAL APPEND PROPERTY SCOPY_STATIC_CAPABLE_PLUGINS ${plugin})
		scopy_plugin_is_static(${plugin} is_static)
	endif()

	# dynamic lib path
	if(NOT is_static)
		if(ARG_QRC)
			qt_add_resources(resources ${ARG_QRC})
		endif()
		add_library(${target} SHARED ${ARG_SOURCES} ${resources})
		return()
	endif()

	# static lib path
	add_library(${target} STATIC ${ARG_SOURCES} ${ARG_QRC})
	target_compile_definitions(${target} PRIVATE QT_STATICPLUGIN)
	string(MAKE_C_IDENTIFIER ${target} target_id)
	string(TOUPPER ${target_id} export_prefix)
	target_compile_definitions(${target} PUBLIC ${export_prefix}_STATIC_DEFINE)

	set(init "")
	set(qrc_index 0)
	foreach(qrc ${ARG_QRC})
		set(resource_name ${target_id})
		if(qrc_index GREATER 0)
			set(resource_name ${target_id}_${qrc_index})
		endif()
		set_target_properties(${target} PROPERTIES AUTORCC ON)
		set_source_files_properties(${qrc} PROPERTIES AUTORCC_OPTIONS "--name;${resource_name}")
		string(APPEND init "\tQ_INIT_RESOURCE(${resource_name});\n")
		math(EXPR qrc_index "${qrc_index} + 1")
	endforeach()
	get_filename_component(package_dir ${CMAKE_CURRENT_SOURCE_DIR}/../.. ABSOLUTE)
	get_filename_component(package_name ${package_dir} NAME)
	string(APPEND init
	       "\tscopy::PluginRepository::registerStaticPluginPackage(\"${ARG_CLASS_NAME}\", \"${package_name}\");\n"
	)

	set(init_file ${CMAKE_CURRENT_BINARY_DIR}/${target}_static.cpp)
	file(
		CONFIGURE
		OUTPUT
		${init_file}
		CONTENT
		"#include <QtPlugin>
#include <core/pluginrepository.h>

Q_IMPORT_PLUGIN(${ARG_CLASS_NAME})

static int scopy_init_static_plugin()
{
${init}\treturn 0;
}
static const int scopy_static_plugin_initialized = scopy_init_static_plugin();
"
	)
	set_property(GLOBAL APPEND PROPERTY SCOPY_STATIC_PLUGIN_TARGETS ${target})
	set_property(GLOBAL APPEND PROPERTY SCOPY_STATIC_PLUGIN_INIT_FILES ${init_file})
endfunction()

function(scopy_check_static_plugin plugin)
	get_property(capable GLOBAL PROPERTY SCOPY_STATIC_CAPABLE_PLUGINS)
	if("${plugin}" IN_LIST capable)
		return()
	endif()
	if("${plugin}" IN_LIST SCOPY_STATIC_PLUGINS OR (SCOPY_STATIC_PLUGINS STREQUAL "ALL" AND EMSCRIPTEN))
		message(
			FATAL_ERROR
				"Plugin ${plugin} can't be linked statically: give its scopy_add_plugin() call the plugin class (CLASS_NAME, in the plugin CMakeLists), or disable it with -DENABLE_PLUGIN_<NAME>=OFF"
		)
	endif()
	if(SCOPY_STATIC_PLUGINS STREQUAL "ALL")
		message(
			STATUS
				"Plugin ${plugin} is not static-capable yet (no CLASS_NAME in its scopy_add_plugin() call), built as a module"
		)
	endif()
endfunction()

function(add_subdirectories_with_options base_dir output_dir prefix)
	file(GLOB CHILDREN RELATIVE ${base_dir} ${base_dir}/*)

	foreach(child ${CHILDREN})
		message("")
		if(IS_DIRECTORY ${base_dir}/${child})
			string(TOUPPER ${child} CHILD_UPPER)
			set(ENABLE_CHILD_VAR "${prefix}_${CHILD_UPPER}")

			# Set default ON
			if(NOT DEFINED ${ENABLE_CHILD_VAR})
				set(${ENABLE_CHILD_VAR} ON CACHE BOOL "Enable ${prefix} ${child}")
			endif()

			if(${ENABLE_CHILD_VAR})
				message(STATUS "${prefix}: ${child}")

				# Set output directories based on platform
				if(${CMAKE_SYSTEM_NAME} MATCHES "Windows")
					set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${output_dir})
				else()
					set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${output_dir})
				endif()

				if(EXISTS "${base_dir}/${child}/CMakeLists.txt")
					add_subdirectory(${base_dir}/${child})
					# Record every target each package/plugin defines. The Android build needs to
					# copy the built packages/ tree into the APK assets, so it has to be able to
					# order that copy after these targets; nothing else depends on plugins at build
					# time because they are loaded at runtime.
					get_property(
						child_targets DIRECTORY ${base_dir}/${child}
						PROPERTY BUILDSYSTEM_TARGETS
					)
					set_property(GLOBAL APPEND PROPERTY SCOPY_PACKAGE_TARGETS ${child_targets})
					if(prefix STREQUAL "ENABLE_PLUGIN")
						scopy_check_static_plugin(${child})
					endif()
				else()
					message(NOTICE "No CMakeLists.txt in subdirectory: ${base_dir}/${child}")
				endif()
			else()
				message(STATUS "Skipping: ${child}")
				message(STATUS "To enable this package use -D${ENABLE_CHILD_VAR}=ON")
			endif()
		endif()
	endforeach()
endfunction()

function(enable_all base_dir enable prefix)
	file(GLOB CHILDREN RELATIVE ${base_dir} ${base_dir}/*)
	foreach(child ${CHILDREN})
		if(IS_DIRECTORY ${base_dir}/${child})
			string(TOUPPER ${child} CHILD_UPPER)
			set(ENABLE_CHILD_VAR "${prefix}_${CHILD_UPPER}")
			if(NOT DEFINED ${ENABLE_CHILD_VAR})
				set(${ENABLE_CHILD_VAR} ${enable} CACHE BOOL "Enable ${prefix} ${child}" FORCE)
			endif()
		endif()
	endforeach()
endfunction()

function(enable_all_packages base_dir enable)
	enable_all(${base_dir} ${enable} "ENABLE_PACKAGE")
endfunction()

function(add_packages base_dir output_dir)
	add_subdirectories_with_options(${base_dir} ${output_dir} "ENABLE_PACKAGE")
endfunction()

function(add_plugins base_dir output_dir)
	add_subdirectories_with_options(${base_dir} ${output_dir} "ENABLE_PLUGIN")
endfunction()

function(include_emu_xml base_dir output_dir)
	if(IS_DIRECTORY ${base_dir})
		message(STATUS "Found IIO Emulator XMLs in: " ${base_dir})
		file(GLOB EMU_FILES ${base_dir}/*)
		if(EMU_FILES)
			file(COPY ${EMU_FILES} DESTINATION ${output_dir})
		else()
			message(NOTICE "No emulator files found in: ${base_dir}")
		endif()
	endif()
endfunction()

function(include_resources base_dir output_dir)
	if(NOT EXISTS ${base_dir})
		message(NOTICE "Resources directory doesn't exist: ${base_dir}")
		return()
	endif()
	file(GLOB children RELATIVE ${base_dir} ${base_dir}/*)
	foreach(child IN LISTS children)
		# Skip "translations" directory
		if(child STREQUAL "translations")
			message(STATUS "Skipping excluded directory: ${child}")
			continue()
		endif()
		# Check if it's a directory
		if(IS_DIRECTORY ${base_dir}/${child})
			message(STATUS "Copying: ${child} -> ${output_dir}")
			file(COPY ${base_dir}/${child} DESTINATION ${output_dir})
		endif()
	endforeach()
endfunction()

function(install_plugins SRC_DIR INSTALL_DEST TARGET_PREFIX)
	file(GLOB PLUGIN_DIRS RELATIVE ${SRC_DIR} ${SRC_DIR}/*)
	foreach(plugin ${PLUGIN_DIRS})
		set(target_name "${TARGET_PREFIX}-${plugin}")
		if(TARGET ${target_name})
			get_target_property(target_type ${target_name} TYPE)
			if(target_type STREQUAL "STATIC_LIBRARY")
				message(STATUS "Skipping install for ${target_name} (static plugin, linked into scopy)")
			else()
				install(
					TARGETS ${target_name}
					RUNTIME DESTINATION ${INSTALL_DEST}
					LIBRARY DESTINATION ${INSTALL_DEST}
					ARCHIVE DESTINATION ${INSTALL_DEST}
				)
			endif()
		else()
			message(STATUS "Skipping install for ${target_name} (target not defined)")
		endif()
		set(PLUGIN_DIR ${SRC_DIR}/${plugin})
		if(IS_DIRECTORY ${PLUGIN_DIR})
			set(RESOURCES_DIR ${PLUGIN_DIR}/resources)
			if(EXISTS ${RESOURCES_DIR})
				file(GLOB RESOURCES_CONTENT RELATIVE ${RESOURCES_DIR} ${RESOURCES_DIR}/*)
				list(REMOVE_ITEM RESOURCES_CONTENT "resources.qrc.depends")
				if(RESOURCES_CONTENT)
					message(STATUS "Installing resources: ${RESOURCES_CONTENT}")
					install(DIRECTORY ${RESOURCES_DIR} DESTINATION ${INSTALL_DEST}/${plugin}
						PATTERN "resources.qrc.depends" EXCLUDE
					)
				else()
					message(
						NOTICE
						"No resources to install for: ${plugin} (only resources.qrc.depends found)."
					)
				endif()
			endif()
		endif()
	endforeach()
endfunction()

function(install_pkg pkg_src_dir install_dir)
	install(FILES ${pkg_src_dir}/MANIFEST.json DESTINATION ${install_dir})
	if(EXISTS ${pkg_src_dir}/emu-xml)
		install(DIRECTORY ${pkg_src_dir}/emu-xml DESTINATION ${install_dir})
	endif()
	if(EXISTS ${pkg_src_dir}/style)
		install(DIRECTORY ${pkg_src_dir}/style DESTINATION ${install_dir})
	endif()
	if(EXISTS ${pkg_src_dir}/translations)
		install(DIRECTORY ${pkg_src_dir}/translations DESTINATION ${install_dir})
	endif()
	if(EXISTS ${pkg_src_dir}/resources)
		install(DIRECTORY ${pkg_src_dir}/resources DESTINATION ${install_dir})
	endif()
endfunction()
