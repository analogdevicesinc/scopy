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
class QTimer;
class QVBoxLayout;

namespace scopy {
class DockableAreaInterface;
class DockWrapperInterface;
class MenuSectionCollapseWidget;
class NodeViewFactory;
class NodeViewHost;
} // namespace scopy

namespace scopy::dcdebugger {
class DCDebugger_API;

// Control widget shown right of the tree for the selected node, as tabs: one per NodeViewFactory
// that supports the node, in registry order (the views, "Attributes" only when the node has some,
// "Info": general info and members, always; capabilities when there are some; Qt properties in
// dev mode); the first one is current. Built by createNodePanel().
class SCOPY_DCDEBUGGER_EXPORT NodePanel : public QWidget
{
	Q_OBJECT
	friend class DCDebugger_API;

public:
	NodePanel(QObject *node, NodeKind kind, const QString &title, const QList<PathTitle::Segment> &path,
		  const QList<QObject *> &childNodes = {}, QWidget *parent = nullptr);
	~NodePanel() override;

	QObject *node() const { return m_node; }
	NodeKind kind() const { return m_kind; }
	QString title() const { return m_title; }
	// The node's children in the tree (a group's members).
	QList<QObject *> childNodes() const;
	// What the views are built in: the node, its children and the panel's refreshRequested /
	// selected signals.
	NodeViewHost *viewHost() const { return m_viewHost; }
	// Puts `view` in the next tab; the first tab stays current. May be called once per view.
	// With docking (KDDockWidgets) every view is a dock instead, tabbed at first: they can be
	// split side by side or floated.
	void setMainView(const QString &title, QWidget *view);
	// Titles of the views (tabs), in the order they were added.
	QStringList viewTitles() const { return m_viewTitles; }
	// Stops the acquisitions / generations of the panel, docked or floating.
	void shutdown();
	// The next time the panel is shown it reads nothing (ReadPolicy suppressed), e.g. after a
	// "go to origin" from the command log selected it while hidden.
	void setNextShowPassive(bool passive) { m_nextShowPassive = passive; }
	// Makes the "Attributes" tab (dock) current, if the panel has one.
	void showAttributesPage();
	// Views built later, one per event loop pass while the panel is shown, after the ones
	// already there (see createNodePanel()). By id: a factory unregistered meanwhile is skipped.
	void deferViews(const QList<NodeViewFactory *> &factories);
	// Every view and attribute editor is built (they are built a few at a time while shown).
	bool isLoaded() const;
	// Builds the remaining views and attribute editors now.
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
	void hideEvent(QHideEvent *event) override;
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	QPointer<QObject> m_node;
	NodeKind m_kind;
	QString m_title;
	NodeViewHost *m_viewHost;
	QString m_path; // "ip:192.168.2.1/iio/cf-ad9361-lpc", for the dock titles
	QVBoxLayout *m_layout;
	QTabWidget *m_tabs = nullptr;
	DockableAreaInterface *m_area = nullptr;
	QList<DockWrapperInterface *> m_docks; // in the order they were added
	QList<QWidget *> m_pages;	       // the tabs (docks), in order
	QStringList m_viewTitles;
	bool m_nextShowPassive = false;
	QStringList m_pendingViews; // factory ids, in panel order
	QTimer *m_viewBuilder;
	// Shown while views were pending: they connect to `selected` when built, so it is emitted
	// once they all are.
	bool m_selectWhenBuilt = false;

	// The tab (dock) index of the page named `objectName` (the "Attributes" / "Info" pages), or -1.
	int tabOf(const QString &objectName) const;
	void showFirstPage();
	void emitSelected();
	// Builds the next pending view; true when one was taken.
	bool buildNextView();
	void onViewsBuilt();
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
// `deferred`: only the first tab is built now, the others while the panel is shown (see
// NodePanel::deferViews()), so selecting a node does not freeze the UI.
SCOPY_DCDEBUGGER_EXPORT NodePanel *createNodePanel(QObject *node, NodeKind kind, const QString &title,
						   const QList<PathTitle::Segment> &path,
						   const QList<QObject *> &children, QWidget *parent = nullptr,
						   bool deferred = false);

// The panel's own pages (the "attributes" / "info" view factories), a scrolled column of
// sections each ("nodePanelAttributes" / "nodePanelInfo"). The attributes of the node (of a group
// made only of attributes), nullptr without any; the info: general info, the members (but the
// attributes), the capabilities and, for developers, the Qt properties.
QWidget *createAttributesPage(QObject *node, NodeKind kind, NodePanel *panel);
QWidget *createInfoPage(QObject *node, NodeKind kind, NodePanel *panel);

QString variantToString(const QVariant &v);

MenuSectionCollapseWidget *makeSection(const QString &title, QWidget *parent, bool collapsed = false);
QTableWidget *makeTable(const QStringList &headers, QWidget *parent);

} // namespace scopy::dcdebugger

#endif // NODEPANEL_H
