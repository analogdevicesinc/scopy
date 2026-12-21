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

#include "file/fileregisterwriter.hpp"

#include <QUuid>

using namespace scopy;
using namespace scopy::component;
using namespace scopy::regmap::file;

FileRegisterWriter::FileRegisterWriter(const QString &path, QObject *parent)
	: RegisterWriter(parent)
	, m_file(path)
{}

QString FileRegisterWriter::path() const { return m_file.path(); }

QCoro::Task<CommandResponse<void>> FileRegisterWriter::writeAsync(uint32_t addr, uint32_t value)
{
	const QVector<QPair<uint32_t, uint32_t>> values{{addr, value}};
	co_return writeValues(values).first().response;
}

QCoro::Task<QVector<RegisterResponse<void>>>
FileRegisterWriter::writeRangeAsync(QVector<QPair<uint32_t, uint32_t>> values)
{
	co_return writeValues(values);
}

QVector<RegisterResponse<void>> FileRegisterWriter::writeValues(const QVector<QPair<uint32_t, uint32_t>> &values)
{
	// one pass over the file, in order
	const Result<void> written = values.isEmpty() ? Result<void>() : m_file.write(values);
	QVector<RegisterResponse<void>> results;
	results.reserve(values.size());
	for(const auto &[addr, value] : values) {
		if(written) {
			results.append({addr, CommandResponse<void>(QUuid())});
			Q_EMIT writeSucceeded(addr);
		} else {
			results.append({addr, CommandResponse<void>(QUuid(), Unexpected{written.error()})});
			Q_EMIT writeFailed(written.error());
		}
	}
	return results;
}
