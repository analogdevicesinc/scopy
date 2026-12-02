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

#include <QObject>
#include <QPointer>
#include <QString>
#include "component/attribute.h"
#include "component/component_export.h"

namespace scopy::component {

// Identity component: a channel within a device. Plain QObject — its attributes
// are composed under it via Qt parent-child. Backend-agnostic: holds only shared
// identity (id/name/label + direction). Concrete backends subclass this
// (IIOChannel, ...) to carry backend handles; the base holds no backend types.
// Shared identity is exposed through Q_PROPERTY for uniform client binding.
// streamIndex is the channel's position in a stream sample mask (the value
// StreamConfig::enabledChannels refers to); -1 if the channel is not streamable.
// Stream membership lives on the stream (Stream::channels()), so one channel may
// belong to several streams (both directions, or several device buffers).
// monitorAttribute is the attribute a monitor polls for the channel's live value, chosen by the
// backend's builder (e.g. IIO "raw", else "input"); nullptr if the channel is not monitored.
class COMPONENT_EXPORT Channel : public QObject
{
	Q_OBJECT
	Q_PROPERTY(QString id READ id CONSTANT)
	Q_PROPERTY(QString name READ name CONSTANT)
	Q_PROPERTY(QString label READ label CONSTANT)
	Q_PROPERTY(bool isOutput READ isOutput CONSTANT)
	Q_PROPERTY(long streamIndex READ streamIndex CONSTANT)
	Q_PROPERTY(scopy::component::Attribute *monitorAttribute READ monitorAttribute CONSTANT)
public:
	explicit Channel(QObject *parent = nullptr)
		: QObject(parent)
	{}
	~Channel() override = default;

	QString id() const { return m_id; }
	QString name() const { return m_name; }
	QString label() const { return m_label; }
	bool isOutput() const { return m_isOutput; }
	long streamIndex() const { return m_streamIndex; }
	bool isStreamable() const { return m_streamIndex >= 0; }
	Attribute *monitorAttribute() const { return m_monitorAttribute; }

	void setId(const QString &id)
	{
		m_id = id;
		setObjectName(id);
	}
	void setName(const QString &name) { m_name = name; }
	void setLabel(const QString &label) { m_label = label; }
	void setIsOutput(bool isOutput) { m_isOutput = isOutput; }
	void setStreamIndex(long streamIndex) { m_streamIndex = streamIndex; }
	void setMonitorAttribute(Attribute *attr) { m_monitorAttribute = attr; }

protected:
	QString m_id;
	QString m_name;
	QString m_label;
	bool m_isOutput = false;
	long m_streamIndex = -1;
	QPointer<Attribute> m_monitorAttribute;
};

} // namespace scopy::component
