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

#include "component/registerwriter.h"

#include <QUuid>
#include <cerrno>

using namespace scopy;
using namespace scopy::component;

QCoro::Task<QVector<RegisterResponse<void>>> RegisterWriter::writeEach(QPointer<RegisterWriter> self,
								       QVector<QPair<uint32_t, uint32_t>> values)
{
	QVector<RegisterResponse<void>> results;
	results.reserve(values.size());
	for(const auto &[addr, value] : std::as_const(values)) {
		if(!self) {
			const CommandResponse<void> gone(QUuid(),
							 Unexpected<Error>{Error{-ENODEV, "register writer deleted"}});
			results.append(RegisterResponse<void>{addr, gone});
			continue;
		}
		// in its own statement: GCC fails on a braced temporary around a co_await
		CommandResponse<void> response = co_await self->writeAsync(addr, value);
		results.append(RegisterResponse<void>{addr, std::move(response)});
	}
	co_return results;
}
