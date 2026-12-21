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

#include "component/registerreader.h"

#include <QUuid>
#include <cerrno>

using namespace scopy;
using namespace scopy::component;

QCoro::Task<QVector<RegisterResponse<uint32_t>>> RegisterReader::readEach(QPointer<RegisterReader> self,
									  QVector<uint32_t> addrs)
{
	QVector<RegisterResponse<uint32_t>> results;
	results.reserve(addrs.size());
	for(uint32_t addr : std::as_const(addrs)) {
		if(!self) {
			const CommandResponse<uint32_t> gone(
				QUuid(), Unexpected<Error>{Error{-ENODEV, "register reader deleted"}});
			results.append(RegisterResponse<uint32_t>{addr, gone});
			continue;
		}
		// in its own statement: GCC fails on a braced temporary around a co_await
		CommandResponse<uint32_t> response = co_await self->readAsync(addr);
		results.append(RegisterResponse<uint32_t>{addr, std::move(response)});
	}
	co_return results;
}
