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

#pragma once

#include "file/registervaluesfile.hpp"
#include "scopy-regmap_export.h"

#include <component/registerreader.h>

namespace scopy::regmap::file {

// Reads registers from a register values file, as if it were a device. No command runs: every response has a
// null command id. A range is one pass over the file; an address with no line in the file gets -ENOENT (the
// first line of an address wins), a file that can't be read gives -EIO for every register.
class SCOPY_REGMAP_EXPORT FileRegisterReader : public component::RegisterReader
{
	Q_OBJECT
public:
	explicit FileRegisterReader(const QString &path, QObject *parent = nullptr);

	QString path() const;

	QCoro::Task<CommandResponse<uint32_t>> readAsync(uint32_t addr) override;
	QCoro::Task<QVector<component::RegisterResponse<uint32_t>>> readRangeAsync(QVector<uint32_t> addrs) override;

private:
	// synchronous: the file is read once, and nothing is awaited
	QVector<component::RegisterResponse<uint32_t>> readValues(const QVector<uint32_t> &addrs);

	RegisterValuesFile m_file;
};

} // namespace scopy::regmap::file
