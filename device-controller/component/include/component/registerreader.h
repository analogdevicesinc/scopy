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

#include "component/registerresponse.h"
#include "core/result.h"

#include <QObject>
#include <QPointer>
#include <QVector>
#include <cstdint>
#include <qcoro/qcorotask.h>
#include "component/component_export.h"

namespace scopy::component {

// Register-read capability (abstract base): a value addressed by number. Child of a Device
// (IIO debug register access, I2C/SPI register access over a bus dongle, ...), discovered with
// findChild<RegisterReader*>() or the "capability:register-read" tag. addressBits/valueBits
// describe the widths the leaf accepts; 32/32 for libiio.
//
// Every reader has a single read and a range read. The contract:
// 1. a range gives one result per address, in the same order, with the address as given
// 2. a range carries on after an error: every address is tried and gets its own response
// 3. the leaf can be deleted while a call runs, so it never touches `this` after a co_await
class COMPONENT_EXPORT RegisterReader : public QObject
{
	Q_OBJECT
	Q_PROPERTY(int addressBits READ addressBits CONSTANT)
	Q_PROPERTY(int valueBits READ valueBits CONSTANT)
public:
	explicit RegisterReader(QObject *parent = nullptr)
		: QObject(parent)
	{}
	~RegisterReader() override = default;

	virtual int addressBits() const { return 32; }
	virtual int valueBits() const { return 32; }

	Q_INVOKABLE virtual QCoro::Task<CommandResponse<uint32_t>> readAsync(uint32_t addr) = 0;
	// the addresses don't have to be contiguous
	virtual QCoro::Task<QVector<RegisterResponse<uint32_t>>> readRangeAsync(QVector<uint32_t> addrs) = 0;

Q_SIGNALS:
	void readSucceeded(uint32_t addr, uint32_t value);
	void readFailed(const scopy::Error &error);

protected:
	// A range as one readAsync per address, in order, for a leaf with no batch access. If the leaf is
	// deleted during the range, the addresses not read yet get -ENODEV.
	static QCoro::Task<QVector<RegisterResponse<uint32_t>>> readEach(QPointer<RegisterReader> self,
									 QVector<uint32_t> addrs);
};

} // namespace scopy::component
