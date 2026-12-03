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

#ifndef TRIGGERVIEW_H
#define TRIGGERVIEW_H

#include "scopy-dcdebugger_export.h"

#include <QPointer>
#include <QWidget>

// Complete types: the inline triggerable() converts the QPointer.
#include <component/trigger.h>

class QLabel;

namespace scopy {
class MenuCombo;
} // namespace scopy

namespace scopy::dcdebugger {

// Trigger tab of a device with a Triggerable: the trigger its acquisition is gated by, picked from
// the Trigger sources of its context, or None. Shows the Triggerable's last known assignment and
// follows it (reads / assignments made elsewhere); a failed assignment shows the error and the
// combo goes back to what is assigned. Nothing blocks on the device: reads go through its executor.
class SCOPY_DCDEBUGGER_EXPORT TriggerView : public QWidget
{
	Q_OBJECT
public:
	static constexpr const char *NONE = "None";

	explicit TriggerView(component::Triggerable *triggerable, QWidget *parent = nullptr);

	// The device's own Triggerable (a direct child), or nullptr.
	static component::Triggerable *triggerableOf(QObject *node);
	// The Trigger sources a Triggerable can be assigned: every Trigger of its context.
	static QList<component::Trigger *> sourcesFor(component::Triggerable *triggerable);

	component::Triggerable *triggerable() const { return m_triggerable; }

public Q_SLOTS:
	// Re-reads the assigned trigger (asynchronously) and lists the sources again.
	void refresh();

private:
	// The sources and the last known assignment; no I/O.
	void populate();
	void assign(int index);
	void setStatus(const QString &text, bool error = false);

	QPointer<component::Triggerable> m_triggerable;
	MenuCombo *m_source;
	QLabel *m_status;
};

} // namespace scopy::dcdebugger

#endif // TRIGGERVIEW_H
