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

#include "component/backends/iio/iioping.h"

#include "component/capabilityexecutor.h"
#include "component/commandmonitor.h"
#include "iioutil/icontextops.h"
#include "iioutil/commands/pingcommand.h"

#include <QPointer>

using namespace scopy;
using namespace scopy::component::iio;

QCoro::Task<CommandResponse<void>> IIOPing::checkReachableAsync()
{
	auto *ops = m_ops;
	auto handle = m_handle;
	auto *cmd = new scopy::iio::PingCommand(handle, [ops, handle]() { return ops->ping(handle); });
	CommandMonitor::tag(cmd, this);
	// The connection may delete this ping while the command is in flight; the guard turns
	// into nullptr then, so a late result is dropped instead of emitted on a freed object.
	QPointer<IIOPing> self(this);
	return runCommand(
		m_executor, cmd,
		[self](const Result<void> &) {
			if(self) {
				Q_EMIT self->reachabilityChecked(true);
			}
		},
		[self](const Error &) {
			if(self) {
				Q_EMIT self->reachabilityChecked(false);
			}
		});
}
