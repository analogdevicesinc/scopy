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

#include "component/backends/iio/iioregisterreader.h"

#include "component/capabilityexecutor.h"
#include "component/commandmonitor.h"
#include "core/icmdexecutor.h"
#include "iioutil/commands/regreadcommand.h"

#include <QPointer>
#include <qcoro/qcorofuture.h>

using namespace scopy;
using namespace scopy::component::iio;

IIORegisterReader::IIORegisterReader(scopy::iio::IDeviceOps *ops, scopy::iio::DeviceHandle handle,
				     scopy::ICmdExecutor *executor, QObject *parent)
	: RegisterReader(parent)
	, m_ops(ops)
	, m_handle(handle)
	, m_executor(executor)
{}

QCoro::Task<CommandResponse<uint32_t>> IIORegisterReader::readAsync(uint32_t addr)
{
	auto *cmd = new scopy::iio::RegReadCommand(m_ops, m_handle, addr);
	CommandMonitor::tag(cmd, this);
	// The leaf can be deleted while the command runs (disconnect); the guard is nullptr then, so the result is
	// returned but not emitted on a freed object.
	QPointer<IIORegisterReader> self(this);
	return runCommand(
		m_executor, cmd,
		[self, addr](Result<uint32_t> &r) {
			if(self) {
				Q_EMIT self->readSucceeded(addr, r.value());
			}
		},
		[self](const scopy::Error &error) {
			if(self) {
				Q_EMIT self->readFailed(error);
			}
		});
}

QCoro::Task<QVector<component::RegisterResponse<uint32_t>>> IIORegisterReader::readRangeAsync(QVector<uint32_t> addrs)
{
	return readEach(this, std::move(addrs));
}
