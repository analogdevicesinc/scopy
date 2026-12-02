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

#ifndef CHANNELMONITORVIEW_H
#define CHANNELMONITORVIEW_H

#include "attributemonitor.h"
#include "scopy-dcdebugger_export.h"

#include <QList>
#include <QPointer>
#include <QStringList>
#include <QWidget>

class QLabel;
class QPushButton;
class QTableWidget;
class QTimer;

namespace scopy {
class MenuCombo;
class ToolTemplate;
namespace gui {
class MenuSpinbox;
}
} // namespace scopy

namespace scopy::component {
class Attribute;
class Channel;
} // namespace scopy::component

namespace scopy::dcdebugger {
class SideSplitter;

// Table-only Monitor of a Device: polls the monitor attribute of its channels (the one the
// backend's builder chose, Channel::monitorAttribute()) and shows its raw value with min / max /
// mean over the history window. Channels without one are not listed. No scaling.
class SCOPY_DCDEBUGGER_EXPORT ChannelMonitorView : public QWidget
{
	Q_OBJECT
public:
	static constexpr int DefaultPeriodMs = 1000;

	explicit ChannelMonitorView(QObject *device, QWidget *parent = nullptr);
	~ChannelMonitorView() override;

	AttributeMonitor *monitor() const { return m_monitor; }

	// The attribute of `ch` polled: its monitor attribute when readable, else nullptr.
	static component::Attribute *monitoredAttribute(const component::Channel *ch);
	// Channels of `device` with a monitored attribute; empty for anything but a Device.
	static QList<component::Channel *> monitoredChannels(QObject *device);

	// Monitor keys of the polled channels, in table order.
	QStringList polledKeys() const;
	// The attribute polled on a channel (by key).
	QString attributeOf(const QString &key) const;

private:
	struct Entry
	{
		QString key;
		QString channel;
		QString attribute;
		QPointer<component::Channel> ch;
	};

	QWidget *buildSettings(QWidget *parent);
	void buildTable();
	void updateTable();
	void updateStatus();

	QPointer<QObject> m_root;
	AttributeMonitor *m_monitor;
	QList<Entry> m_entries;

	ToolTemplate *m_tool;
	SideSplitter *m_sides;
	QPushButton *m_runBtn;
	QPushButton *m_clearBtn;
	QLabel *m_status;
	gui::MenuSpinbox *m_period = nullptr;
	gui::MenuSpinbox *m_history = nullptr;
	QTableWidget *m_table = nullptr;
	QTimer *m_redraw;
	bool m_dirty = false;
};

} // namespace scopy::dcdebugger

#endif // CHANNELMONITORVIEW_H
