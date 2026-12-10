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

#include "nodeviewregistry.h"

#include <QWidget>

#include <algorithm>

using namespace scopy;

NodeViewHost::NodeViewHost(QObject *node, const QList<QObject *> &childNodes, QWidget *widget)
	: QObject(widget)
	, m_node(node)
	, m_widget(widget)
{
	for(QObject *c : childNodes) {
		m_childNodes.append(c);
	}
}

QObject *NodeViewHost::node() const { return m_node; }

QList<QObject *> NodeViewHost::childNodes() const
{
	QList<QObject *> out;
	for(const QPointer<QObject> &c : m_childNodes) {
		if(c) {
			out.append(c);
		}
	}
	return out;
}

QWidget *NodeViewHost::widget() const { return m_widget; }

NodeViewRegistry::NodeViewRegistry() = default;

NodeViewRegistry *NodeViewRegistry::instance()
{
	static NodeViewRegistry *registry = new NodeViewRegistry();
	return registry;
}

void NodeViewRegistry::registerFactory(std::unique_ptr<NodeViewFactory> factory, int priority)
{
	if(!factory) {
		return;
	}
	unregisterFactory(factory->id());
	// Stable: equal priorities keep the registration order.
	auto pos = std::find_if(m_entries.begin(), m_entries.end(),
				[priority](const Entry &e) { return e.priority < priority; });
	m_entries.insert(pos, Entry{std::move(factory), priority});
}

void NodeViewRegistry::unregisterFactory(const QString &id)
{
	m_entries.erase(std::remove_if(m_entries.begin(), m_entries.end(),
				       [&id](const Entry &e) { return e.factory->id() == id; }),
			m_entries.end());
}

QList<NodeViewFactory *> NodeViewRegistry::factories() const
{
	QList<NodeViewFactory *> out;
	for(const Entry &e : m_entries) {
		out.append(e.factory.get());
	}
	return out;
}

NodeViewFactory *NodeViewRegistry::factory(const QString &id) const
{
	for(const Entry &e : m_entries) {
		if(e.factory->id() == id) {
			return e.factory.get();
		}
	}
	return nullptr;
}

QList<NodeViewFactory *> NodeViewRegistry::factoriesFor(QObject *node) const
{
	QList<NodeViewFactory *> out;
	for(const Entry &e : m_entries) {
		if(e.factory->supports(node)) {
			out.append(e.factory.get());
		}
	}
	return out;
}

#include "moc_nodeviewregistry.cpp"
