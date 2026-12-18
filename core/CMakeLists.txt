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

set(SCOPY_MODULE core)
project(scopy-${SCOPY_MODULE} VERSION 0.1 LANGUAGES CXX)

include(GenerateExportHeader)

# TODO: split stylesheet/resources and add here TODO: export header files correctly

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_AUTOUIC_SEARCH_PATHS ${CMAKE_CURRENT_SOURCE_DIR}/ui)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

set(CMAKE_INCLUDE_CURRENT_DIR ON)

set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN TRUE)

set(SCOPY_QT_COMPONENTS
    Core
    Widgets
    Concurrent
    Network
    OpenGLWidgets
    Qml
)

file(
	GLOB
	SRC_LIST
	src/*.cpp
	src/*.cc
	src/pkggui/*.cpp
	src/acq_engine/*.cpp
	src/decoder/*.cpp
	# sigrok-cli-specific annotation-input machinery; private to the backend.
	src/decoder/sigrok/*.cpp
)
file(
	GLOB
	HEADER_LIST
	include/${SCOPY_MODULE}/*.h
	include/${SCOPY_MODULE}/*.hpp
	include/${SCOPY_MODULE}/pkggui/*.h
	include/${SCOPY_MODULE}/acq_engine/*.h
	include/${SCOPY_MODULE}/decoder/*.h
)
file(GLOB UI_LIST ui/*.ui)

if(ENABLE_TESTING)
	add_subdirectory(test)
endif()

option(WITH_PYTHON "Enable Python" ON)
if(${WITH_PYTHON})
	set(Python_ADDITIONAL_VERSIONS 3)
	if(PYTHON_EXECUTABLE)
		message(STATUS "Using custom Python EXECUTABLE: ${PYTHON_EXECUTABLE}")
		set(Python3_EXECUTABLE ${PYTHON_EXECUTABLE})
	else()
		message(STATUS "Using default Python EXECUTABLE")
	endif()

	if(CMAKE_SYSTEM_PROCESSOR MATCHES arm OR CMAKE_SYSTEM_PROCESSOR MATCHES aarch64)
		find_package(Python3 REQUIRED COMPONENTS Development)
	else()
		find_package(Python3 REQUIRED COMPONENTS Interpreter Development)
	endif()

	message(STATUS "Python Interpreter " ${Python3_EXECUTABLE})
	message(STATUS "Python Libraries " ${Python3_LIBRARIES})

	set(PYTHON_VERSION python${Python3_VERSION_MAJOR}.${Python3_VERSION_MINOR} CACHE STRING "PYTHON_USED")
	set(PYTHON_VERSION ${PYTHON_VERSION} PARENT_SCOPE)
	if(NOT Python3_FOUND)
		set(WITH_PYTHON OFF)
		message(NOTICE "Python not found")
	endif()
	set(BUILD_PYTHON_LIBRARY_DIRS ${Python3_LIBRARY_DIRS}/${PYTHON_VERSION})
endif()

option(WITH_SIGROK "Search for libsigrokdecode" OFF)
if(WITH_SIGROK)
	find_package(PkgConfig)
	set(PKG_CONFIG_USE_CMAKE_PREFIX_PATH ON)
	pkg_check_modules(GLIB REQUIRED glib-2.0)
	pkg_check_modules(LIBSIGROK_DECODE REQUIRED libsigrokdecode)
	pkg_get_variable(LIBSIGROK_DECODERS_DIR libsigrokdecode decodersdir)
	if(NOT LIBSIGROK_DECODE_FOUND)
		set(WITH_SIGROK OFF)
		message(NOTICE "Libsigrokdecode not found")
	endif()
endif()

option(SCOPY_DEV_MODE "Enable development specific scopy behavior - autoconnect to a context on start" FALSE)

configure_file(
	include/${SCOPY_MODULE}/${PROJECT_NAME}_config.h.cmakein
	${CMAKE_CURRENT_SOURCE_DIR}/include/${SCOPY_MODULE}/${PROJECT_NAME}_config.h @ONLY
)
set(SRC_LIST ${SRC_LIST} ${CMAKE_CURRENT_SOURCE_DIR}/include/${SCOPY_MODULE}/${PROJECT_NAME}_config.h)

set(PROJECT_SOURCES ${SRC_LIST} ${HEADER_LIST} ${UI_LIST})

find_package(Qt${QT_VERSION_MAJOR} COMPONENTS ${SCOPY_QT_COMPONENTS} REQUIRED)

add_library(${PROJECT_NAME} SHARED ${PROJECT_SOURCES})

generate_export_header(
	${PROJECT_NAME} EXPORT_FILE_NAME ${CMAKE_CURRENT_SOURCE_DIR}/include/${SCOPY_MODULE}/${PROJECT_NAME}_export.h
)

target_include_directories(
	${PROJECT_NAME}
	INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include
		  ${CMAKE_CURRENT_SOURCE_DIR}/include/${SCOPY_MODULE}
		  ${CMAKE_CURRENT_SOURCE_DIR}/include/${SCOPY_MODULE}/pkggui
		  ${CMAKE_CURRENT_SOURCE_DIR}/include/${SCOPY_MODULE}/acq_engine
		  ${CMAKE_CURRENT_SOURCE_DIR}/include/${SCOPY_MODULE}/decoder
)
target_include_directories(
	${PROJECT_NAME}
	# include/ so sources can spell public headers <core/decoder/X.h> — the same path external consumers use.
	PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include
		${CMAKE_CURRENT_SOURCE_DIR}/src
		${CMAKE_CURRENT_SOURCE_DIR}/include/${SCOPY_MODULE}
		${CMAKE_CURRENT_SOURCE_DIR}/include/${SCOPY_MODULE}/pkggui
		${CMAKE_CURRENT_SOURCE_DIR}/include/${SCOPY_MODULE}/acq_engine
		${CMAKE_CURRENT_SOURCE_DIR}/include/${SCOPY_MODULE}/decoder
		${GLIB_INCLUDE_DIRS}
		${GLIBCONFIG_INCLUDE_DIRS}
		${LIBSIGROK_DECODE_INCLUDE_DIRS}
		${Python3_INCLUDE_DIRS}
)

target_include_directories(
	${PROJECT_NAME}
	PUBLIC scopy-gui
	       scopy-pluginbase
	       scopy-iioutil
	       scopy-common
	       scopy-pkg-manager
)

foreach(comp ${SCOPY_QT_COMPONENTS})
	set(SCOPY_QT_LIBRARIES ${SCOPY_QT_LIBRARIES} Qt${QT_VERSION_MAJOR}::${comp})
endforeach()

find_library(
	GENALYZER_LIB
	NAMES genalyzer
	HINTS ${CMAKE_PREFIX_PATH}
	PATH_SUFFIXES lib lib64
)
if(NOT GENALYZER_LIB)
	message(FATAL_ERROR "libgenalyzer not found — required for GenalyzerFFTProcessor (acq_engine)")
endif()

if(EMSCRIPTEN)
	find_path(GENALYZER_INCLUDE_DIR cgenalyzer.h HINTS ${CMAKE_PREFIX_PATH} PATH_SUFFIXES include)
	if(GENALYZER_INCLUDE_DIR)
		target_include_directories(${PROJECT_NAME} PUBLIC ${GENALYZER_INCLUDE_DIR})
	endif()
endif()

target_link_libraries(
	${PROJECT_NAME}
	PUBLIC ${SCOPY_QT_LIBRARIES}
	       scopy-common
	       scopy-gui
	       scopy-pluginbase
	       scopy-iioutil
	       scopy-pkg-manager
	       component
	       ${LIBSIGROK_DECODE_LINK_LIBRARIES}
	       ${Python3_LIBRARIES}
	PRIVATE ${GENALYZER_LIB}
)

install(TARGETS ${PROJECT_NAME} LIBRARY DESTINATION ${SCOPY_DLL_INSTALL_PATH}
	RUNTIME DESTINATION ${SCOPY_DLL_INSTALL_PATH}
)
