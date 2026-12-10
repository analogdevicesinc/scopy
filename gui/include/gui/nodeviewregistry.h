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

#ifndef NODEVIEWREGISTRY_H
#define NODEVIEWREGISTRY_H

#include "scopy-gui_export.h"

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>

#include <memory>
#include <vector>

class QWidget;

namespace scopy {

// Where a NodeViewFactory builds its view: the panel showing a node of the component tree (the
// debugger's node panel, ...). Owned by that panel.
class SCOPY_GUI_EXPORT NodeViewHost : public QObject
{
	Q_OBJECT
public:
	// `widget`: the panel, parent of the host and of the views.
	NodeViewHost(QObject *node, const QList<QObject *> &childNodes, QWidget *widget);

	// The node shown; nullptr for a group of the tree (its members in childNodes()), or when the
	// node is gone.
	QObject *node() const;
	// The node's children in the tree (a group's members), the ones still alive.
	QList<QObject *> childNodes() const;
	// The parent of the views.
	QWidget *widget() const;

Q_SIGNALS:
	// The panel's Refresh button was used: views re-read from the device.
	void refreshRequested();
	// The panel was shown (node selected): views update.
	void selected();

private:
	QPointer<QObject> m_node;
	QList<QPointer<QObject>> m_childNodes;
	QWidget *m_widget;
};

// A main view a node panel can show (acquisition, monitor, ...): matched against the node, built
// when its panel is. Register it in the plugin's init().
class SCOPY_GUI_EXPORT NodeViewFactory
{
public:
	virtual ~NodeViewFactory() = default;

	// Stable, lowercase: the host's preference / JS name of the view.
	virtual QString id() const = 0;
	// The tab / dock title.
	virtual QString title() const = 0;
	// By tag, metaobject or children; never by backend type. node == nullptr for a group.
	virtual bool supports(QObject *node) const = 0;
	// Parented to host->widget(); may connect to the host's signals. nullptr: no tab after all.
	virtual QWidget *create(NodeViewHost *host) = 0;
};

// The views node panels can show, process-wide. Enabling / disabling a view is up to the host.
class SCOPY_GUI_EXPORT NodeViewRegistry
{
public:
	static NodeViewRegistry *instance();

	// Takes the factory; one with the same id is replaced. Hosts show the views by descending
	// priority, then registration order. Applies to panels built afterwards.
	void registerFactory(std::unique_ptr<NodeViewFactory> factory, int priority = 0);
	void unregisterFactory(const QString &id);

	QList<NodeViewFactory *> factories() const;
	NodeViewFactory *factory(const QString &id) const;
	// The views that support the node, in panel order.
	QList<NodeViewFactory *> factoriesFor(QObject *node) const;

private:
	NodeViewRegistry();

	struct Entry
	{
		std::unique_ptr<NodeViewFactory> factory;
		int priority = 0;
	};
	std::vector<Entry> m_entries;
};

} // namespace scopy

#endif // NODEVIEWREGISTRY_H
