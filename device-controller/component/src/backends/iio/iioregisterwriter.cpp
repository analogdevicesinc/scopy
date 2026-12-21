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

#include "component/backends/iio/iioregisterwriter.h"

#include "component/capabilityexecutor.h"
#include "component/commandmonitor.h"
#include "core/icmdexecutor.h"
#include "iioutil/commands/regwritecommand.h"

#include <QPointer>
#include <qcoro/qcorofuture.h>

using namespace scopy;
using namespace scopy::component::iio;

IIORegisterWriter::IIORegisterWriter(scopy::iio::IDeviceOps *ops, scopy::iio::DeviceHandle handle,
				     scopy::ICmdExecutor *executor, QObject *parent)
	: RegisterWriter(parent)
	, m_ops(ops)
	, m_handle(handle)
	, m_executor(executor)
{}

QCoro::Task<CommandResponse<void>> IIORegisterWriter::writeAsync(uint32_t addr, uint32_t value)
{
	auto *cmd = new scopy::iio::RegWriteCommand(m_ops, m_handle, addr, value);
	CommandMonitor::tag(cmd, this);
	// see IIORegisterReader::readAsync: no emit on a leaf deleted while the command runs
	QPointer<IIORegisterWriter> self(this);
	return runCommand(
		m_executor, cmd,
		[self, addr](Result<void> &) {
			if(self) {
				Q_EMIT self->writeSucceeded(addr);
			}
		},
		[self](const scopy::Error &error) {
			if(self) {
				Q_EMIT self->writeFailed(error);
			}
		});
}

QCoro::Task<QVector<component::RegisterResponse<void>>>
IIORegisterWriter::writeRangeAsync(QVector<QPair<uint32_t, uint32_t>> values)
{
	return writeEach(this, std::move(values));
}
