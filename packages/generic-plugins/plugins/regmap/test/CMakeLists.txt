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

cmake_minimum_required(VERSION 3.16)

# set(CMAKE_FIND_DEBUG_MODE ON)
include(ScopyTest)

setup_scopy_tests(pluginloader)

# RegisterMapValues against fake strategies
set(VALUES_TEST_TARGET ${PROJECT_NAME}_test_registermapvalues)
add_executable(
	${VALUES_TEST_TARGET} tst_registermapvalues.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../src/registermapvalues.cpp
			      ${CMAKE_CURRENT_SOURCE_DIR}/../src/logging_categories.cpp
)
target_include_directories(
	${VALUES_TEST_TARGET} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src ${CMAKE_CURRENT_SOURCE_DIR}/../include/regmap
)
target_link_libraries(${VALUES_TEST_TARGET} Qt${QT_VERSION_MAJOR}::Test component scopy-pluginbase)
add_test(NAME ${VALUES_TEST_TARGET} COMMAND ${VALUES_TEST_TARGET})

# template-only mode and the template load errors, on the plugin library
set(TEMPLATE_ONLY_TEST_TARGET ${PROJECT_NAME}_test_templateonly)
add_executable(${TEMPLATE_ONLY_TEST_TARGET} tst_templateonly.cpp)
set_target_properties(${TEMPLATE_ONLY_TEST_TARGET} PROPERTIES AUTOMOC ON)
target_include_directories(
	${TEMPLATE_ONLY_TEST_TARGET} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src
					     ${CMAKE_CURRENT_SOURCE_DIR}/../include/regmap
)
target_link_libraries(${TEMPLATE_ONLY_TEST_TARGET} Qt${QT_VERSION_MAJOR}::Test ${PROJECT_NAME} scopy-gui)
add_test(NAME ${TEMPLATE_ONLY_TEST_TARGET} COMMAND ${TEMPLATE_ONLY_TEST_TARGET})
set_tests_properties(${TEMPLATE_ONLY_TEST_TARGET} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# the .space template parser, built with the template loader and the models it fills
find_package(Qt${QT_VERSION_MAJOR} COMPONENTS Test Widgets Xml REQUIRED)
set(REGMAP_SRC ${CMAKE_CURRENT_SOURCE_DIR}/../src)
set(SPACE_TEST_TARGET ${PROJECT_NAME}_test_spacetemplateparser)
add_executable(
	${SPACE_TEST_TARGET}
	tst_spacetemplateparser.cpp
	${REGMAP_SRC}/templates/registermaptemplateloader.cpp
	${REGMAP_SRC}/templates/spacetemplateparser.cpp
	${REGMAP_SRC}/templates/xmltemplateparser.cpp
	${REGMAP_SRC}/registermaptemplate.cpp
	${REGMAP_SRC}/register/registermodel.cpp
	${REGMAP_SRC}/register/bitfield/bitfieldmodel.cpp
	${REGMAP_SRC}/register/bitfield/bitfieldoption.cpp
	${REGMAP_SRC}/utils.cpp
	${REGMAP_SRC}/logging_categories.cpp
)
set_target_properties(${SPACE_TEST_TARGET} PROPERTIES AUTOMOC ON)
target_include_directories(${SPACE_TEST_TARGET} PRIVATE ${REGMAP_SRC} ${CMAKE_CURRENT_SOURCE_DIR}/../include/regmap)
target_compile_definitions(
	${SPACE_TEST_TARGET} PRIVATE SCOPY_REGMAP_STATIC_DEFINE
				     CONVERTERS_DIR="${CMAKE_SOURCE_DIR}/tools/regmap-converters"
)
target_link_libraries(
	${SPACE_TEST_TARGET}
	Qt${QT_VERSION_MAJOR}::Test
	Qt${QT_VERSION_MAJOR}::Widgets
	Qt${QT_VERSION_MAJOR}::Xml
	scopy-pluginbase
	scopy-pkg-manager
)
add_test(NAME ${SPACE_TEST_TARGET} COMMAND ${SPACE_TEST_TARGET})
