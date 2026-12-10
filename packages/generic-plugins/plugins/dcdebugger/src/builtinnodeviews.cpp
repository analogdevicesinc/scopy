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

#include "acquisition/rawacquisitionview.h"
#include "generation/rawgeneratorview.h"
#include "monitor/channelmonitorview.h"
#include "nodepanel.h"
#include "nodeviews.h"
#include "ping/pingview.h"
#include "registers/registerview.h"
#include "trigger/triggerview.h"

#include <component/inputstream.h>
#include <component/outputstream.h>
#include <component/ping.h>
#include <gui/nodeviewregistry.h>
#include <pluginbase/preferences.h>

using namespace scopy;
using namespace scopy::dcdebugger;

namespace {

class RawAcquisitionViewFactory : public NodeViewFactory
{
public:
	QString id() const override { return QStringLiteral("rawacquisition"); }
	QString title() const override { return QStringLiteral("Acquisition"); }
	bool supports(QObject *node) const override { return qobject_cast<component::InputStream *>(node) != nullptr; }
	QWidget *create(NodeViewHost *host) override
	{
		return new RawAcquisitionView(qobject_cast<component::InputStream *>(host->node()), host->widget());
	}
};

class RawGeneratorViewFactory : public NodeViewFactory
{
public:
	QString id() const override { return QStringLiteral("rawgenerator"); }
	QString title() const override { return QStringLiteral("Generator"); }
	bool supports(QObject *node) const override { return qobject_cast<component::OutputStream *>(node) != nullptr; }
	QWidget *create(NodeViewHost *host) override
	{
		return new RawGeneratorView(qobject_cast<component::OutputStream *>(host->node()), host->widget());
	}
};

class PingViewFactory : public NodeViewFactory
{
public:
	QString id() const override { return QStringLiteral("ping"); }
	QString title() const override { return QStringLiteral("Ping"); }
	// The Ping itself, or its owner (the connection): pings are not tree nodes.
	static component::Ping *pingOf(QObject *node)
	{
		if(auto *ping = qobject_cast<component::Ping *>(node)) {
			return ping;
		}
		return node ? node->findChild<component::Ping *>(QString(), Qt::FindDirectChildrenOnly) : nullptr;
	}
	bool supports(QObject *node) const override { return pingOf(node) != nullptr; }
	QWidget *create(NodeViewHost *host) override
	{
		auto *view = new PingView(pingOf(host->node()), host->widget());
		QObject::connect(host, &NodeViewHost::refreshRequested, view, &PingView::refresh);
		QObject::connect(host, &NodeViewHost::selected, view, &PingView::refresh);
		return view;
	}
};

class ChannelMonitorViewFactory : public NodeViewFactory
{
public:
	QString id() const override { return QStringLiteral("channelmonitor"); }
	QString title() const override { return QStringLiteral("Monitor"); }
	bool supports(QObject *node) const override
	{
		return ComponentNode::kindOf(node) == NodeKind::Device &&
			!ChannelMonitorView::monitoredChannels(node).isEmpty();
	}
	QWidget *create(NodeViewHost *host) override { return new ChannelMonitorView(host->node(), host->widget()); }
};

class RegisterViewFactory : public NodeViewFactory
{
public:
	QString id() const override { return QStringLiteral("registers"); }
	QString title() const override { return QStringLiteral("Registers"); }
	bool supports(QObject *node) const override
	{
		return ComponentNode::kindOf(node) == NodeKind::Device && !RegisterView::targetsOf(node).isEmpty();
	}
	QWidget *create(NodeViewHost *host) override { return new RegisterView(host->node(), host->widget()); }
};

class TriggerViewFactory : public NodeViewFactory
{
public:
	QString id() const override { return QStringLiteral("trigger"); }
	QString title() const override { return QStringLiteral("Trigger"); }
	bool supports(QObject *node) const override
	{
		return ComponentNode::kindOf(node) == NodeKind::Device && TriggerView::triggerableOf(node);
	}
	QWidget *create(NodeViewHost *host) override
	{
		auto *view = new TriggerView(TriggerView::triggerableOf(host->node()), host->widget());
		QObject::connect(host, &NodeViewHost::refreshRequested, view, &TriggerView::refresh);
		QObject::connect(host, &NodeViewHost::selected, view, &TriggerView::refresh);
		return view;
	}
};

// The panel's own pages: every node has them (Attributes only with attributes).
class AttributesViewFactory : public NodeViewFactory
{
public:
	QString id() const override { return QStringLiteral("attributes"); }
	QString title() const override { return QStringLiteral("Attributes"); }
	bool supports(QObject *) const override { return true; }
	QWidget *create(NodeViewHost *host) override
	{
		// Only in the debugger's own panel (it knows the node kind and its sections).
		auto *panel = qobject_cast<NodePanel *>(host->widget());
		return panel ? createAttributesPage(host->node(), panel->kind(), panel) : nullptr;
	}
};

class InfoViewFactory : public NodeViewFactory
{
public:
	QString id() const override { return QStringLiteral("info"); }
	QString title() const override { return QStringLiteral("Info"); }
	bool supports(QObject *) const override { return true; }
	QWidget *create(NodeViewHost *host) override
	{
		auto *panel = qobject_cast<NodePanel *>(host->widget());
		return panel ? createInfoPage(host->node(), panel->kind(), panel) : nullptr;
	}
};

} // namespace

void scopy::dcdebugger::registerBuiltinNodeViews(NodeViewRegistry *registry)
{
	auto add = [registry](std::unique_ptr<NodeViewFactory> factory, int priority) {
		Preferences::init(viewPreferenceKey(factory->id()), true);
		registry->registerFactory(std::move(factory), priority);
	};
	// The node's own instrument first, then what its children offer.
	add(std::make_unique<RawAcquisitionViewFactory>(), 100);
	add(std::make_unique<RawGeneratorViewFactory>(), 100);
	add(std::make_unique<AttributesViewFactory>(), 95);
	add(std::make_unique<PingViewFactory>(), 95);
	add(std::make_unique<ChannelMonitorViewFactory>(), 50);
	add(std::make_unique<RegisterViewFactory>(), 50);
	add(std::make_unique<TriggerViewFactory>(), 45);
	add(std::make_unique<InfoViewFactory>(), -100);
}
