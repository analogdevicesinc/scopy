#
# Copyright (c) 2024 Analog Devices Inc.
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

if(DEFINED __INCLUDED_SCOPY_STYLESHEETS_CMAKE)
	return()
endif()
set(__INCLUDED_SCOPY_STYLESHEETS_CMAKE TRUE)

# Tell CMake to run moc when necessary:
set(CMAKE_AUTOMOC ON)
# As moc files are generated in the binary dir, tell CMake to always look for includes there:
set(CMAKE_INCLUDE_CURRENT_DIR ON)
find_package(Qt${QT_VERSION_MAJOR} COMPONENTS Test REQUIRED)

function(SETUP_SCOPY_TESTS)
	foreach(_testname ${ARGN})
		# The pluginloader test opens the plugin's .so file, which a static plugin doesn't have.
		if(_testname STREQUAL "pluginloader" AND COMMAND scopy_plugin_is_static)
			get_filename_component(_plugin_dir ${CMAKE_CURRENT_SOURCE_DIR}/.. ABSOLUTE)
			get_filename_component(_plugin ${_plugin_dir} NAME)
			scopy_plugin_is_static(${_plugin} _is_static)
			if(_is_static)
				message(
					STATUS
						"Skipping ${PROJECT_NAME}_test_pluginloader (static plugin, no library file to load)"
				)
				continue()
			endif()
		endif()
		set(_test_target ${PROJECT_NAME}_test_${_testname})
		add_executable(${_test_target} tst_${_testname}.cpp)
		add_test(NAME ${_test_target} COMMAND ${_test_target})
		target_link_libraries(${_test_target} Qt${QT_VERSION_MAJOR}::Test ${PROJECT_NAME})
	endforeach()
endfunction()
