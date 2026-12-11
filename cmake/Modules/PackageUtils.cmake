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

# Static plugins (SCOPY_STATIC_PLUGINS) are linked into the scopy executable and imported with Q_IMPORT_PLUGIN, instead
# of being loaded at runtime. Record each static plugin's target and its Qt plugin class name for that.
function(scopy_register_static_plugin plugin_dir child)
	set(target scopy-${child})
	if(NOT TARGET ${target})
		message(WARNING "Static plugin: no target ${target} for ${plugin_dir}")
		return()
	endif()
	file(GLOB_RECURSE headers ${plugin_dir}/include/*.h ${plugin_dir}/include/*.hpp)
	set(plugin_class "")
	foreach(header ${headers})
		file(STRINGS ${header} matches
		     REGEX "class [A-Za-z0-9_]+ +[A-Za-z0-9_]+ *: *public QObject, *public PluginBase"
		)
		if(matches)
			list(GET matches 0 match)
			string(REGEX REPLACE ".*class [A-Za-z0-9_]+ +([A-Za-z0-9_]+) *:.*" "\\1" plugin_class
					     "${match}"
			)
			break()
		endif()
	endforeach()
	if(NOT plugin_class)
		message(WARNING "Static plugin: no PluginBase class found in ${plugin_dir}/include")
		return()
	endif()
	file(GLOB_RECURSE plain_qrc ${plugin_dir}/resources.qrc)
	if(plain_qrc)
		message(
			FATAL_ERROR
				"Static plugin ${child}: rename ${plain_qrc} to scopy_${child}.qrc, so that its resource symbol is unique; THIS PLUGIN IS NOT YET TESTED WITH STATIC BUILD"
		)
	endif()
	# Without this, moc gives every plugin the same exported qt_plugin_instance() entry points.
	target_compile_definitions(${target} PRIVATE QT_STATICPLUGIN)
	get_filename_component(package_dir ${plugin_dir}/../.. ABSOLUTE)
	get_filename_component(package_name ${package_dir} NAME)
	set_property(GLOBAL APPEND PROPERTY SCOPY_STATIC_PLUGIN_TARGETS ${target})
	set_property(GLOBAL APPEND PROPERTY SCOPY_STATIC_PLUGIN_CLASSES ${plugin_class})
	set_property(GLOBAL APPEND PROPERTY SCOPY_STATIC_PLUGIN_PACKAGES ${package_name})
	# Resources compiled into a static library are only linked if something references them. A plugin whose .qrc is
	# named scopy_<child>.qrc (so its qInitResources_ symbol is unique) gets a Q_INIT_RESOURCE in the app.
	file(GLOB_RECURSE rcc_file ${plugin_dir}/scopy_${child}.qrc)
	if(rcc_file)
		set_property(GLOBAL APPEND PROPERTY SCOPY_STATIC_PLUGIN_RESOURCES scopy_${child})
	endif()
	message(STATUS "Static plugin: ${target} (${plugin_class}) resources: ${rcc_file}")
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
					# The libraries built inside a static plugin's folder are static too (see the
					# add_library wrapper in the top-level CMakeLists.txt).
					set(static_plugin OFF)
					if(prefix STREQUAL "ENABLE_PLUGIN"
					   AND (SCOPY_STATIC_PLUGINS STREQUAL "ALL" OR "${child}" IN_LIST
										       SCOPY_STATIC_PLUGINS)
					)
						set(static_plugin ON)
						set(SCOPY_STATIC_PLUGIN_BUILD ON)
					endif()
					add_subdirectory(${base_dir}/${child})
					unset(SCOPY_STATIC_PLUGIN_BUILD)
					if(static_plugin)
						scopy_register_static_plugin(${base_dir}/${child} ${child})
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
