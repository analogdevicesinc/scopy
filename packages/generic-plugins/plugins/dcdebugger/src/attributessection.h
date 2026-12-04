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

#ifndef ATTRIBUTESSECTION_H
#define ATTRIBUTESSECTION_H

#include "scopy-dcdebugger_export.h"

#include <QList>
#include <QPointer>
#include <QWidget>

class QLabel;
class QLineEdit;
class QTimer;

namespace scopy {
class IIOWidget;
class MenuSectionCollapseWidget;
class MouseWheelWidgetGuard;
} // namespace scopy

namespace scopy::component {
class Attribute;
}

namespace scopy::dcdebugger {

// Read / write editors (IIOWidgets over component::Attribute) for a list of attributes,
// with a name filter when the list is long.
//
// The editors are built a few at a time from the event loop (SliceMs per turn), and only while
// the section is shown: a device with many attributes shows its panel at once and stays
// responsive. A refresh / selection before an editor exists applies to it when it is built.
class SCOPY_DCDEBUGGER_EXPORT AttributesSection : public QWidget
{
	Q_OBJECT
public:
	static constexpr int SliceMs = 8;

	AttributesSection(const QString &title, const QList<component::Attribute *> &attributes,
			  QWidget *parent = nullptr);

	// Editors built so far.
	int count() const { return m_widgets.size(); }
	int total() const { return m_total; }
	bool isLoaded() const { return m_pending.isEmpty(); }

public Q_SLOTS:
	// Re-reads every attribute from the device.
	void refresh();
	// Reads the attributes ReadPolicy allows on selection (all, or the ones never read nor cached).
	void autoRefresh();
	// Builds the remaining editors now.
	void finishLoading();

Q_SIGNALS:
	// Every editor is built.
	void loaded();

protected:
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;

private:
	void applyFilter(const QString &text);
	void loadSlice();
	void build(component::Attribute *attr);
	void onLoaded();

	MenuSectionCollapseWidget *m_section;
	MouseWheelWidgetGuard *m_guard;
	QList<QPair<QString, IIOWidget *>> m_widgets;
	QList<QPointer<component::Attribute>> m_attributes; // parallel to m_widgets
	QList<QPointer<component::Attribute>> m_pending;    // not built yet, in order
	int m_total = 0;
	QLineEdit *m_filter = nullptr;
	QLabel *m_loading = nullptr;
	QTimer *m_loader;
	// Asked before every editor was built: applied to the ones built later.
	bool m_refreshPending = false;
	bool m_autoReadPending = false;
};

} // namespace scopy::dcdebugger

#endif // ATTRIBUTESSECTION_H
