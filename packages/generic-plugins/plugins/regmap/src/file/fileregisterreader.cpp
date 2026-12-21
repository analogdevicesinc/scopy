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

#include "file/fileregisterreader.hpp"

#include <QHash>
#include <QUuid>

#include <cerrno>

using namespace scopy;
using namespace scopy::component;
using namespace scopy::regmap::file;

FileRegisterReader::FileRegisterReader(const QString &path, QObject *parent)
	: RegisterReader(parent)
	, m_file(path)
{}

QString FileRegisterReader::path() const { return m_file.path(); }

QCoro::Task<CommandResponse<uint32_t>> FileRegisterReader::readAsync(uint32_t addr)
{
	const QVector<uint32_t> addrs{addr};
	co_return readValues(addrs).first().response;
}

QCoro::Task<QVector<RegisterResponse<uint32_t>>> FileRegisterReader::readRangeAsync(QVector<uint32_t> addrs)
{
	co_return readValues(addrs);
}

QVector<RegisterResponse<uint32_t>> FileRegisterReader::readValues(const QVector<uint32_t> &addrs)
{
	// one pass over the file
	const auto values = m_file.readAll();
	QVector<RegisterResponse<uint32_t>> results;
	results.reserve(addrs.size());
	if(!values) {
		for(uint32_t addr : addrs) {
			results.append({addr, CommandResponse<uint32_t>(QUuid(), Unexpected{values.error()})});
			Q_EMIT readFailed(values.error());
		}
		return results;
	}
	// the first line of an address wins
	QHash<uint32_t, uint32_t> byAddress;
	for(const auto &entry : values.value()) {
		if(!byAddress.contains(entry.first)) {
			byAddress.insert(entry.first, entry.second);
		}
	}
	for(uint32_t addr : addrs) {
		auto it = byAddress.constFind(addr);
		if(it != byAddress.constEnd()) {
			results.append({addr, CommandResponse<uint32_t>(QUuid(), it.value())});
			Q_EMIT readSucceeded(addr, it.value());
		} else {
			const Error error{
				-ENOENT,
				QString("no value for address 0x%1 in %2").arg(addr, 0, 16).arg(m_file.path())};
			results.append({addr, CommandResponse<uint32_t>(QUuid(), Unexpected{error})});
			Q_EMIT readFailed(error);
		}
	}
	return results;
}
