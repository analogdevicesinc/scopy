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

#include "core/result.h"

#include <QObject>
#include <QString>

#include <qcoro/qcorotask.h>
#include "component/component_export.h"

namespace scopy::component {

// Trigger SOURCE (abstract base): something a Triggerable can be gated by. Pure metadata.
// Parented to the device that provides it; discovered with findChildren<Trigger*>().
class COMPONENT_EXPORT Trigger : public QObject
{
	Q_OBJECT
	Q_PROPERTY(QString name READ name CONSTANT)
public:
	explicit Trigger(QObject *parent = nullptr)
		: QObject(parent)
	{}
	~Trigger() override = default;

	virtual QString name() const = 0;
};

// Consumer side of the trigger relationship (abstract base): the acquisition of the parent
// device can be assigned one Trigger. A null source (or clearTriggerAsync) assigns none. A
// backend only accepts its own sources; others fail with -EINVAL.
// The assignment is known from readTriggerAsync and from the assignments made through this
// object; the getters return that last known value and do no I/O.
class COMPONENT_EXPORT Triggerable : public QObject
{
	Q_OBJECT
	Q_PROPERTY(bool hasTrigger READ hasTrigger NOTIFY assignedTriggerChanged)
	Q_PROPERTY(QString assignedTriggerName READ assignedTriggerName NOTIFY assignedTriggerChanged)
	Q_PROPERTY(bool assignmentKnown READ isAssignmentKnown NOTIFY assignedTriggerChanged)
public:
	explicit Triggerable(QObject *parent = nullptr)
		: QObject(parent)
	{}
	~Triggerable() override = default;

	bool hasTrigger() const { return !m_assignedName.isEmpty(); }
	// Empty: no trigger, or not known yet (isAssignmentKnown).
	QString assignedTriggerName() const { return m_assignedName; }
	bool isAssignmentKnown() const { return m_assignmentKnown; }

	// Reads the assignment from the device: the trigger's name, empty for none.
	Q_INVOKABLE virtual QCoro::Task<CommandResponse<QString>> readTriggerAsync() = 0;
	Q_INVOKABLE virtual QCoro::Task<CommandResponse<void>> setTriggerAsync(scopy::component::Trigger *source) = 0;
	Q_INVOKABLE virtual QCoro::Task<CommandResponse<void>> clearTriggerAsync() = 0;

Q_SIGNALS:
	void triggerSucceeded();
	void triggerFailed(const scopy::Error &error);
	void assignedTriggerChanged();

protected:
	// For the implementations: what a read returned or an assignment set.
	void setAssignedTrigger(const QString &name)
	{
		if(m_assignmentKnown && m_assignedName == name) {
			return;
		}
		m_assignedName = name;
		m_assignmentKnown = true;
		Q_EMIT assignedTriggerChanged();
	}

private:
	QString m_assignedName;
	bool m_assignmentKnown = false;
};

} // namespace scopy::component
