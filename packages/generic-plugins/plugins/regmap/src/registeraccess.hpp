/*
 * Copyright (c) 2026 Analog Devices Inc.
 *
 * This file is part of Scopy
 * (see https://www.github.com/analogdevicesinc/scopy).
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 *
 */

#ifndef REGISTERACCESS_HPP
#define REGISTERACCESS_HPP

#include <QPointer>

#include <component/registerreader.h>
#include <component/registerwriter.h>

#include <cstdint>

namespace scopy::regmap {

// Where a device's register map reads and writes: a reader and a writer leaf (either can be null), and the
// address space OR-ed into every device call. The leaves belong to someone else (the device controller, or the
// plugin for a file): they are only held.
struct RegisterAccess
{
	QPointer<component::RegisterReader> reader;
	QPointer<component::RegisterWriter> writer;
	uint32_t addressSpace = 0;
};

} // namespace scopy::regmap

#endif // REGISTERACCESS_HPP
