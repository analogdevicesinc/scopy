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

#ifndef NODEPANEL_H
#define NODEPANEL_H

#include "scopy-dcdebugger_export.h"

#include "componentnode.h"
#include "pathtitle.h"

#include <QList>
#include <QPointer>
#include <QWidget>

class QLabel;
class QScrollArea;
class QTableWidget;
class QTabWidget;
class QVBoxLayout;

namespace scopy {
class DockableAreaInterface;
class DockWrapperInterface;
class MenuSectionCollapseWidget;
} // namespace scopy

namespace scopy::dcdebugger {
class DCDebugger_API;

// Control widget shown right of the tree for the selected node, as tabs: the main views, then
// "Attributes" (only when the node has some) and "Info" (general info and members, always;
// capabilities when there are some; Qt properties in dev mode).
// Built by createNodePanel().
class SCOPY_DCDEBUGGER_EXPORT NodePanel : public QWidget
{
	Q_OBJECT
	friend class DCDebugger_API;

public:
	NodePanel(QObject *node, NodeKind kind, const QString &title, const QList<PathTitle::Segment> &path,
		  QWidget *parent = nullptr);
	~NodePanel() override;

	QObject *node() const { return m_node; }
	NodeKind kind() const { return m_kind; }
	// A section of the "Attributes" tab (created with the first one).
	void addSection(QWidget *section);
	// A section of the "Info" tab (created with the first one).
	void addInfoSection(QWidget *section);
	// Puts `view` in a tab before "Attributes" / "Info"; the attributes (else the info) stay the
	// current tab. May be called once per view. With docking (KDDockWidgets) every view and page
	// is a dock instead, tabbed at first: they can be split side by side or floated.
	void setMainView(const QString &title, QWidget *view);
	// Titles of the main views, in the order they were added.
	QStringList viewTitles() const { return m_viewTitles; }
	// Stops the acquisitions / generations of the panel, docked or floating.
	void shutdown();
	// The next time the panel is shown it reads nothing (ReadPolicy suppressed), e.g. after a
	// "go to origin" from the command log selected it while hidden.
	void setNextShowPassive(bool passive) { m_nextShowPassive = passive; }
	// Makes the "Attributes" tab (dock) current, if the panel has one.
	void showAttributesPage();
	// Every attribute editor is built (they are built a few at a time while shown).
	bool isLoaded() const;
	// Builds the remaining attribute editors now.
	void finishLoading();

public Q_SLOTS:
	// The Refresh button: everything re-reads from the device.
	virtual void refresh();

Q_SIGNALS:
	// The Refresh button was used.
	void refreshRequested();
	// The panel was shown (node selected): sections update, reading only what ReadPolicy allows.
	void selected();
	void pathSelected(QObject *node);
	// The last attribute editor was built.
	void loaded();
	// The Info page (tab or dock) was shown: its sections update from cached values.
	void infoShown();

protected:
	void showEvent(QShowEvent *event) override;
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	QPointer<QObject> m_node;
	NodeKind m_kind;
	QString m_path; // "ip:192.168.2.1/iio/cf-ad9361-lpc", for the dock titles
	QVBoxLayout *m_layout;
	QTabWidget *m_tabs = nullptr;
	DockableAreaInterface *m_area = nullptr;
	QList<DockWrapperInterface *> m_docks; // in the order they were added
	QStringList m_viewTitles;
	// The "Attributes" and "Info" pages: a scrolled column of sections each.
	QScrollArea *m_attrPage = nullptr;
	QScrollArea *m_infoPage = nullptr;
	DockWrapperInterface *m_attrDock = nullptr;
	DockWrapperInterface *m_infoDock = nullptr;
	bool m_nextShowPassive = false;

	QScrollArea *page(bool info);
	void addPage(const QString &title, QWidget *widget, int index);
	void showDefaultPage();
	DockWrapperInterface *addDock(const QString &title, QWidget *widget);
};

// What a user wants to know about a node, by kind: its identity (name, label, id, uri, backend),
// direction / access / unit, state and how many children of each kind it has.
class GeneralInfoSection : public QWidget
{
	Q_OBJECT
public:
	GeneralInfoSection(QObject *node, NodeKind kind, QWidget *parent = nullptr);
	// A group of the tree (no component of its own): its name and how many members it has.
	GeneralInfoSection(const QString &group, int members, QWidget *parent = nullptr);
	void refresh();
	// The rows shown: {label, value}.
	static QList<QStringList> rowsOf(QObject *node, NodeKind kind);

private:
	void build();

	QPointer<QObject> m_node;
	NodeKind m_kind;
	QString m_group;
	int m_members = 0;
	QTableWidget *m_table;
};

// Q_PROPERTY values (+ class) of one component, read from its metaobject; for developers.
class PropertiesSection : public QWidget
{
	Q_OBJECT
public:
	PropertiesSection(QObject *node, QWidget *parent = nullptr);
	void refresh();

private:
	QPointer<QObject> m_node;
	QTableWidget *m_table;
};

// name / value / info of a list of components (the members of a group).
class ChildrenSection : public QWidget
{
	Q_OBJECT
public:
	ChildrenSection(const QString &title, const QList<QObject *> &children, QWidget *parent = nullptr);
	void refresh();

private:
	QList<QPointer<QObject>> m_children;
	QTableWidget *m_table;
};

// The panel for a component node (node != nullptr) or a group (node == nullptr, children set).
SCOPY_DCDEBUGGER_EXPORT NodePanel *createNodePanel(QObject *node, NodeKind kind, const QString &title,
						   const QList<PathTitle::Segment> &path,
						   const QList<QObject *> &children, QWidget *parent = nullptr);

QString variantToString(const QVariant &v);

MenuSectionCollapseWidget *makeSection(const QString &title, QWidget *parent, bool collapsed = false);
QTableWidget *makeTable(const QStringList &headers, QWidget *parent);

} // namespace scopy::dcdebugger

#endif // NODEPANEL_H
