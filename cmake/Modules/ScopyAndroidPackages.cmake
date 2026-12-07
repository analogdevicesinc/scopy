#
# Copyright (c) 2026 Analog Devices Inc.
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

if(NOT DEFINED PACKAGES_SRC OR NOT DEFINED PACKAGES_DST)
	message(FATAL_ERROR "Usage: cmake -DPACKAGES_SRC=<dir> -DPACKAGES_DST=<dir> -P ScopyAndroidPackages.cmake")
endif()

file(REMOVE_RECURSE ${PACKAGES_DST})

file(GLOB PACKAGES RELATIVE ${PACKAGES_SRC} ${PACKAGES_SRC}/*)
foreach(pkg ${PACKAGES})
	set(pkg_src ${PACKAGES_SRC}/${pkg})
	set(pkg_dst ${PACKAGES_DST}/${pkg})
	if(NOT EXISTS ${pkg_src}/MANIFEST.json)
		continue()
	endif()

	file(COPY ${pkg_src}/MANIFEST.json DESTINATION ${pkg_dst})
	foreach(dir emu-xml style translations resources)
		if(IS_DIRECTORY ${pkg_src}/${dir})
			file(COPY ${pkg_src}/${dir} DESTINATION ${pkg_dst})
		endif()
	endforeach()

	file(GLOB plugin_libs ${pkg_src}/plugins/*.so)
	if(plugin_libs)
		file(COPY ${plugin_libs} DESTINATION ${pkg_dst}/plugins)
	endif()

	file(GLOB plugin_dirs RELATIVE ${pkg_src}/plugins ${pkg_src}/plugins/*)
	foreach(plugin ${plugin_dirs})
		if(IS_DIRECTORY ${pkg_src}/plugins/${plugin}/resources)
			file(COPY ${pkg_src}/plugins/${plugin}/resources DESTINATION ${pkg_dst}/plugins/${plugin}
			     PATTERN "resources.qrc.depends" EXCLUDE
			)
		endif()
	endforeach()
endforeach()
