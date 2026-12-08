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

if(DEFINED __INCLUDED_SCOPY_ABOUT_CMAKE)
	return()
endif()
set(__INCLUDED_SCOPY_ABOUT_CMAKE TRUE)

# Get the GIT hash of the latest commit
include(FindGit OPTIONAL)
if(GIT_FOUND)
	execute_process(
		COMMAND ${GIT_EXECUTABLE} rev-parse --show-toplevel
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
		OUTPUT_VARIABLE SCOPY_GIT_REPO
		OUTPUT_STRIP_TRAILING_WHITESPACE
	)
	execute_process(
		COMMAND ${GIT_EXECUTABLE} rev-parse --short HEAD
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
		OUTPUT_VARIABLE SCOPY_VERSION_GIT
		OUTPUT_STRIP_TRAILING_WHITESPACE
	)

	execute_process(
		COMMAND ${GIT_EXECUTABLE} config --get remote.origin.url
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
		OUTPUT_VARIABLE SCOPY_REMOTE
		OUTPUT_STRIP_TRAILING_WHITESPACE
	)

	execute_process(
		COMMAND ${GIT_EXECUTABLE} rev-parse --abbrev-ref HEAD
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
		OUTPUT_VARIABLE SCOPY_BRANCH
		OUTPUT_STRIP_TRAILING_WHITESPACE
	)

	execute_process(
		COMMAND ${GIT_EXECUTABLE} log --oneline -n 150
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
		OUTPUT_VARIABLE GIT_LOG
		OUTPUT_STRIP_TRAILING_WHITESPACE
	)

	string(REPLACE "\n" "<br>" SCOPY_GIT_LOG ${GIT_LOG})

endif()

# Sets the build date, the CI info and the CI build-status text used by the about pages. A macro, so the variables land
# in the calling function's scope.
macro(scopy_about_build_vars)
	string(TIMESTAMP TODAY "%Y-%m-%d")
	string(TIMESTAMP NOW "%H:%M:%S")
	cmake_host_system_information(RESULT BUILD_HOST QUERY HOSTNAME)

	set(BUILD_INFO)
	if(DEFINED ENV{BUILD_HOST})
		if($ENV{USERNAME} STREQUAL "github-actions")
			set(CI_URL $ENV{GITHUB_SERVER_URL})
			set(CI_API_URL $ENV{GITHUB_API_URL})
			set(CI_ACCOUNT_NAME $ENV{GITHUB_REPOSITORY_OWNER})
			set(CI_PROJECT_NAME $ENV{GITHUB_REPOSITORY})
			set(CI_RUN_ID $ENV{GITHUB_RUN_ID})
			set(CI_RUN_NUMBER $ENV{GITHUB_RUN_NUMBER})
			set(CI_JOB_ID $ENV{GITHUB_RUN_ID})
			set(CI_JOB_NAME $ENV{GITHUB_JOB})
			set(CI_JOB_NUMBER $ENV{GITHUB_RUN_NUMBER})
			set(CI_JOB_LINK
			    $ENV{GITHUB_SERVER_URL}/$ENV{GITHUB_REPOSITORY_OWNER}/$ENV{GITHUB_REPOSITORY}/actions/runs/$ENV{GITHUB_RUN_ID}
			)
		else($ENV{USERNAME} STREQUAL "azure-pipelines")
			set(CI_URL $ENV{BUILD_REPO_URL})
			set(CI_API_URL "-")
			set(CI_ACCOUNT_NAME $ENV{ACCOUNT_NAME})
			set(CI_PROJECT_NAME $ENV{PROJECT_NAME})
			set(CI_RUN_ID $ENV{RUN_ID})
			set(CI_RUN_NUMBER $ENV{RUN_NUMBER})
			set(CI_JOB_ID $ENV{JOB_ID})
			set(CI_JOB_NAME $ENV{JOB_NAME})
			set(CI_JOB_NUMBER "-")
			set(CI_JOB_LINK "-")
		endif()

		set(BUILD_INFO ${BUILD_INFO}Built\ on\ $ENV{USERNAME}\n)
		set(BUILD_INFO ${BUILD_INFO}url:\ ${CI_URL}\n)
		set(BUILD_INFO ${BUILD_INFO}api_url:\ ${CI_API_URL}\n)
		set(BUILD_INFO ${BUILD_INFO}acc_name:\ ${CI_ACCOUNT_NAME}\n)
		set(BUILD_INFO ${BUILD_INFO}prj_name:\ ${CI_PROJECT_NAME}\n)
		set(BUILD_INFO ${BUILD_INFO}run_id:\ ${CI_RUN_ID}\n)
		set(BUILD_INFO ${BUILD_INFO}run_nr:\ ${CI_RUN_NUMBER}\n)
		set(BUILD_INFO ${BUILD_INFO}job_id:\ ${CI_JOB_ID}\n)
		set(BUILD_INFO ${BUILD_INFO}job_name:\ ${CI_JOB_NAME}\n)
		set(BUILD_INFO ${BUILD_INFO}job_nr:\ ${CI_JOB_NUMBER}\n)
		set(BUILD_INFO ${BUILD_INFO}job_link:\ ${CI_JOB_LINK}\n)

		if(EXISTS ${CMAKE_SOURCE_DIR}/build-status)
			file(READ ${CMAKE_SOURCE_DIR}/build-status SCOPY_BUILD_STATUS_INFO)
		endif()
	else()
		set(BUILD_INFO ${BUILD_INFO} "Built locally")
	endif()
endmacro()

function(configure_about ABOUT_RESOURCES_DIR)
	scopy_about_build_vars()

	message(STATUS "AboutPage Info: " ${BUILD_INFO})
	if(DEFINED SCOPY_BUILD_STATUS_INFO)
		message(STATUS "build-status found in ${CMAKE_SOURCE_DIR}.. populating")
	endif()
	# TODO: Pack these in a GLOB and run foreach

	# The pages are generated into the build directory, so each build directory of one source tree packs its own
	set(ABOUT_RESOURCES_DIR ${CMAKE_CURRENT_SOURCE_DIR}/${ABOUT_RESOURCES_DIR})
	set(ABOUT_RESOURCES_TARGET_DIR ${CMAKE_BINARY_DIR}/resources/about)
	configure_file(${ABOUT_RESOURCES_DIR}/buildinfo.html.cmakein ${ABOUT_RESOURCES_TARGET_DIR}/buildinfo.html)
	configure_file(${ABOUT_RESOURCES_DIR}/scopy_osp.html.cmakein ${ABOUT_RESOURCES_TARGET_DIR}/scopy_osp.html)
	configure_file(${ABOUT_RESOURCES_DIR}/credits.html.cmakein ${ABOUT_RESOURCES_TARGET_DIR}/credits.html)
	configure_file(${ABOUT_RESOURCES_DIR}/about.html.cmakein ${ABOUT_RESOURCES_TARGET_DIR}/about.html)
	configure_file(${ABOUT_RESOURCES_DIR}/scopy_home.html.cmakein ${ABOUT_RESOURCES_TARGET_DIR}/scopy_home.html)

	set(ABOUT_HTML_SOURCES
	    ${ABOUT_RESOURCES_TARGET_DIR}/buildinfo.html
	    ${ABOUT_RESOURCES_TARGET_DIR}/scopy_osp.html
	    ${ABOUT_RESOURCES_TARGET_DIR}/credits.html
	    ${ABOUT_RESOURCES_TARGET_DIR}/about.html
	    ${ABOUT_RESOURCES_TARGET_DIR}/scopy_home.html
	    ${CMAKE_SOURCE_DIR}/resources/license.html
	)

	# Absolute paths with an alias keep every page at :/<name>, wherever the file lives
	set(ABOUT_HTML_QRC_SOURCES)
	foreach(file ${ABOUT_HTML_SOURCES})
		get_filename_component(file_name ${file} NAME)
		set(ABOUT_HTML_QRC_SOURCES "${ABOUT_HTML_QRC_SOURCES}\n<file alias=\"${file_name}\">${file}</file>")
	endforeach()

	configure_file(${ABOUT_RESOURCES_DIR}/aboutpage.qrc.cmakein ${ABOUT_RESOURCES_TARGET_DIR}/aboutpage.qrc @ONLY)
	message(STATUS "Built about page in - " ${ABOUT_RESOURCES_TARGET_DIR}/aboutpage.qrc)
	set(SCOPY_ABOUT_QRC ${ABOUT_RESOURCES_TARGET_DIR}/aboutpage.qrc PARENT_SCOPE)

endfunction()

# Sets out_var to value, or to "not found" when value is empty.
function(scopy_dep_version out_var value)
	if("${value}" STREQUAL "")
		set(${out_var} "not found" PARENT_SCOPE)
	else()
		set(${out_var} "${value}" PARENT_SCOPE)
	endif()
endfunction()

# Writes the dependency versions Scopy was built with into buildinfo.html. Call it at the end of the top-level
# CMakeLists.txt, once every dependency has been looked up. configure_about() still runs early because rcc reads the
# about page's file list at configure time; this call overwrites buildinfo.html before the build packs it.
function(configure_build_info)
	scopy_about_build_vars()

	scopy_dep_version(SCOPY_DEP_QT "${QT_VERSION}")
	scopy_dep_version(SCOPY_DEP_KDDOCKWIDGETS "${KDDockWidgets-qt6_VERSION}")
	scopy_dep_version(SCOPY_DEP_QCORO "${QCoro6_VERSION}")
	scopy_dep_version(SCOPY_DEP_KARCHIVE "${KF6Archive_VERSION}")
	scopy_dep_version(SCOPY_DEP_ECM "${ECM_VERSION}")
	set(SCOPY_DEP_LIBIIO_API "v${SCOPY_LIBIIO_VERSION}")

	# libm2k is only linked by the adalm2000 package
	if(DEFINED ENABLE_PACKAGE_ADALM2000 AND NOT ENABLE_PACKAGE_ADALM2000)
		set(SCOPY_DEP_LIBM2K "disabled")
	else()
		include(ScopyDependencyChecks)
		find_package(libm2k QUIET)
		scopy_get_libm2k_libiio_version(_m2k_iio)
		if(libm2k_FOUND AND NOT "${_m2k_iio}" STREQUAL "")
			set(SCOPY_DEP_LIBM2K "${libm2k_VERSION}-${libm2k_VERSION_GIT} (built for libiio v${_m2k_iio})")
		else()
			scopy_dep_version(SCOPY_DEP_LIBM2K "${libm2k_VERSION}")
		endif()
	endif()

	if(WITH_SIGROK)
		find_package(PkgConfig QUIET)
		set(PKG_CONFIG_USE_CMAKE_PREFIX_PATH ON)
		# pkg_check_modules keeps the cached version once a module is found; clear it so an upgraded library
		# shows its new version on reconfigure
		unset(SCOPY_ABOUT_SIGROK_FOUND CACHE)
		unset(SCOPY_ABOUT_GLIB_FOUND CACHE)
		pkg_check_modules(SCOPY_ABOUT_SIGROK QUIET libsigrokdecode)
		pkg_check_modules(SCOPY_ABOUT_GLIB QUIET glib-2.0)
		scopy_dep_version(SCOPY_DEP_LIBSIGROKDECODE "${SCOPY_ABOUT_SIGROK_VERSION}")
		scopy_dep_version(SCOPY_DEP_GLIB "${SCOPY_ABOUT_GLIB_VERSION}")
	else()
		set(SCOPY_DEP_LIBSIGROKDECODE "disabled")
		set(SCOPY_DEP_GLIB "disabled")
	endif()

	# Python is required when WITH_PYTHON is on (core's lookup is REQUIRED), so it is always found here
	if(WITH_PYTHON)
		find_package(Python3 QUIET COMPONENTS Interpreter)
		set(SCOPY_DEP_PYTHON "${Python3_VERSION}")
	else()
		set(SCOPY_DEP_PYTHON "disabled")
	endif()

	configure_file(
		${CMAKE_SOURCE_DIR}/resources/about/buildinfo.html.cmakein
		${CMAKE_BINARY_DIR}/resources/about/buildinfo.html
	)
	message(
		STATUS
			"Build info: Qt ${SCOPY_DEP_QT}, KDDockWidgets ${SCOPY_DEP_KDDOCKWIDGETS}, QCoro ${SCOPY_DEP_QCORO}, "
			"KArchive ${SCOPY_DEP_KARCHIVE}, libm2k ${SCOPY_DEP_LIBM2K}"
	)
endfunction()
