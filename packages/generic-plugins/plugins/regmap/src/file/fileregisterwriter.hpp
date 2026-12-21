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

#include <component/registerwriter.h>

namespace scopy::regmap::file {

// Writes registers to a register values file: a write replaces the address's line (keeping its format) or
// appends one as "5,af". No command runs: every response has a null command id. A range is one pass over the
// file, in order; a file that can't be read or written gives -EIO for every register.
class SCOPY_REGMAP_EXPORT FileRegisterWriter : public component::RegisterWriter
{
	Q_OBJECT
public:
	explicit FileRegisterWriter(const QString &path, QObject *parent = nullptr);

	QString path() const;

	QCoro::Task<CommandResponse<void>> writeAsync(uint32_t addr, uint32_t value) override;
	QCoro::Task<QVector<component::RegisterResponse<void>>>
	writeRangeAsync(QVector<QPair<uint32_t, uint32_t>> values) override;

private:
	// synchronous: the file is written once, and nothing is awaited
	QVector<component::RegisterResponse<void>> writeValues(const QVector<QPair<uint32_t, uint32_t>> &values);

	RegisterValuesFile m_file;
};

} // namespace scopy::regmap::file
