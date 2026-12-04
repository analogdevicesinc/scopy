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

#include "component/backends/iio/iiotriggerable.h"

#include "component/backends/iio/iiotrigger.h"
#include "component/capabilityexecutor.h"
#include "component/commandmonitor.h"
#include "core/icmdexecutor.h"
#include "iioutil/commands/gettriggercommand.h"
#include "iioutil/commands/settriggercommand.h"
#include "iioutil/ideviceops.h"

#include <QPointer>
#include <QUuid>
#include <cerrno>

#include <qcoro/qcorofuture.h>

using namespace scopy;
using namespace scopy::component::iio;

IIOTriggerable::IIOTriggerable(scopy::iio::IDeviceOps *ops, scopy::iio::DeviceHandle dev, scopy::ICmdExecutor *executor,
			       QObject *parent)
	: Triggerable(parent)
	, m_ops(ops)
	, m_dev(dev)
	, m_executor(executor)
{}

QCoro::Task<CommandResponse<QString>> IIOTriggerable::readTriggerAsync()
{
	auto *cmd = new scopy::iio::GetTriggerCommand(m_ops, m_dev);
	CommandMonitor::tag(cmd, this);
	// Guarded: the tree (and this object) can go away while the read is queued.
	QPointer<IIOTriggerable> self(this);
	return runCommand(
		m_executor, cmd,
		[self](Result<QString> &r) {
			if(self) {
				self->setAssignedTrigger(r.value());
			}
		},
		[](const scopy::Error &) {});
}

QCoro::Task<CommandResponse<void>> IIOTriggerable::setInternal(scopy::iio::SetTriggerCommand *cmd, QString name)
{
	CommandMonitor::tag(cmd, this);
	QPointer<IIOTriggerable> self(this);
	return runCommand(
		m_executor, cmd,
		[self, name](Result<void> &) {
			if(self) {
				self->setAssignedTrigger(name);
				Q_EMIT self->triggerSucceeded();
			}
		},
		[self](const scopy::Error &error) {
			if(self) {
				Q_EMIT self->triggerFailed(error);
			}
		});
}

static QCoro::Task<CommandResponse<void>> rejectForeignTrigger()
{
	co_return CommandResponse<void>(QUuid(), Unexpected<Error>{Error{-EINVAL, "not an IIO trigger"}});
}

// Only an IIOTrigger (an is_trigger device) can back an assignment; a null source
// clears it.
QCoro::Task<CommandResponse<void>> IIOTriggerable::setTriggerAsync(Trigger *source)
{
	auto *iioSource = qobject_cast<IIOTrigger *>(source);
	if(source && !iioSource) {
		return rejectForeignTrigger();
	}
	const scopy::iio::DeviceHandle handle = iioSource ? iioSource->handle() : scopy::iio::DeviceHandle{};
	return setInternal(new scopy::iio::SetTriggerCommand(m_ops, m_dev, handle),
			   iioSource ? iioSource->name() : QString());
}

QCoro::Task<CommandResponse<void>> IIOTriggerable::clearTriggerAsync()
{
	return setInternal(new scopy::iio::SetTriggerCommand(m_ops, m_dev, {}), QString());
}
