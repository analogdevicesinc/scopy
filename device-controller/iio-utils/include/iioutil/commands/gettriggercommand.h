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

#include "core/resultcommand.h"
#include "iioutil/ideviceops.h"

#include <QString>
#include "iioutil/controller_iioutils_export.h"

namespace scopy::iio {

// The name of the trigger assigned to a device, empty when it has none.
class CONTROLLER_IIOUTILS_EXPORT GetTriggerCommand : public ResultCommand<QString>
{
	Q_OBJECT
public:
	GetTriggerCommand(IDeviceOps *ops, DeviceHandle handle, QObject *parent = nullptr)
		: ResultCommand(handle.ptr, parent)
		, m_ops(ops)
		, m_handle(handle)
	{}

protected:
	void run() override
	{
		const DeviceHandle trigger = m_ops->getTrigger(m_handle);
		setResult(trigger.ptr ? m_ops->name(trigger) : QString());
	}

private:
	IDeviceOps *m_ops;
	DeviceHandle m_handle;
};

} // namespace scopy::iio
