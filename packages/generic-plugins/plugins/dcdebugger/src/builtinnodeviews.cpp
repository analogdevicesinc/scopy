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
#include "nodeviewregistry.h"
#include "ping/pingview.h"
#include "registers/registerview.h"
#include "trigger/triggerview.h"

#include <component/inputstream.h>
#include <component/outputstream.h>
#include <component/ping.h>

using namespace scopy;
using namespace scopy::dcdebugger;

namespace {

class RawAcquisitionViewFactory : public NodeViewFactory
{
public:
	QString id() const override { return QStringLiteral("rawacquisition"); }
	QString title() const override { return QStringLiteral("Acquisition"); }
	bool supports(QObject *node, NodeKind) const override { return qobject_cast<component::InputStream *>(node); }
	QWidget *create(QObject *node, NodeKind, NodePanel *panel) override
	{
		return new RawAcquisitionView(qobject_cast<component::InputStream *>(node), panel);
	}
};

class RawGeneratorViewFactory : public NodeViewFactory
{
public:
	QString id() const override { return QStringLiteral("rawgenerator"); }
	QString title() const override { return QStringLiteral("Generator"); }
	bool supports(QObject *node, NodeKind) const override { return qobject_cast<component::OutputStream *>(node); }
	QWidget *create(QObject *node, NodeKind, NodePanel *panel) override
	{
		return new RawGeneratorView(qobject_cast<component::OutputStream *>(node), panel);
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
	bool supports(QObject *node, NodeKind kind) const override { return kind != NodeKind::Group && pingOf(node); }
	QWidget *create(QObject *node, NodeKind, NodePanel *panel) override
	{
		auto *view = new PingView(pingOf(node), panel);
		QObject::connect(panel, &NodePanel::refreshRequested, view, &PingView::refresh);
		QObject::connect(panel, &NodePanel::selected, view, &PingView::refresh);
		return view;
	}
};

class ChannelMonitorViewFactory : public NodeViewFactory
{
public:
	QString id() const override { return QStringLiteral("channelmonitor"); }
	QString title() const override { return QStringLiteral("Monitor"); }
	bool supports(QObject *node, NodeKind kind) const override
	{
		return kind == NodeKind::Device && !ChannelMonitorView::monitoredChannels(node).isEmpty();
	}
	QWidget *create(QObject *node, NodeKind, NodePanel *panel) override
	{
		return new ChannelMonitorView(node, panel);
	}
};

class RegisterViewFactory : public NodeViewFactory
{
public:
	QString id() const override { return QStringLiteral("registers"); }
	QString title() const override { return QStringLiteral("Registers"); }
	bool supports(QObject *node, NodeKind kind) const override
	{
		return kind == NodeKind::Device && !RegisterView::targetsOf(node).isEmpty();
	}
	QWidget *create(QObject *node, NodeKind, NodePanel *panel) override { return new RegisterView(node, panel); }
};

class TriggerViewFactory : public NodeViewFactory
{
public:
	QString id() const override { return QStringLiteral("trigger"); }
	QString title() const override { return QStringLiteral("Trigger"); }
	bool supports(QObject *node, NodeKind kind) const override
	{
		return kind == NodeKind::Device && TriggerView::triggerableOf(node);
	}
	QWidget *create(QObject *node, NodeKind, NodePanel *panel) override
	{
		auto *view = new TriggerView(TriggerView::triggerableOf(node), panel);
		QObject::connect(panel, &NodePanel::refreshRequested, view, &TriggerView::refresh);
		QObject::connect(panel, &NodePanel::selected, view, &TriggerView::refresh);
		return view;
	}
};

// The panel's own pages: every node has them (Attributes only with attributes).
class AttributesViewFactory : public NodeViewFactory
{
public:
	QString id() const override { return QStringLiteral("attributes"); }
	QString title() const override { return QStringLiteral("Attributes"); }
	bool supports(QObject *, NodeKind) const override { return true; }
	QWidget *create(QObject *node, NodeKind kind, NodePanel *panel) override
	{
		return createAttributesPage(node, kind, panel);
	}
};

class InfoViewFactory : public NodeViewFactory
{
public:
	QString id() const override { return QStringLiteral("info"); }
	QString title() const override { return QStringLiteral("Info"); }
	bool supports(QObject *, NodeKind) const override { return true; }
	QWidget *create(QObject *node, NodeKind kind, NodePanel *panel) override
	{
		return createInfoPage(node, kind, panel);
	}
};

} // namespace

void scopy::dcdebugger::registerBuiltinNodeViews(NodeViewRegistry *registry)
{
	// The node's own instrument first, then what its children offer.
	registry->registerFactory(std::make_unique<RawAcquisitionViewFactory>(), 100);
	registry->registerFactory(std::make_unique<RawGeneratorViewFactory>(), 100);
	registry->registerFactory(std::make_unique<AttributesViewFactory>(), 95);
	registry->registerFactory(std::make_unique<PingViewFactory>(), 95);
	registry->registerFactory(std::make_unique<ChannelMonitorViewFactory>(), 50);
	registry->registerFactory(std::make_unique<RegisterViewFactory>(), 50);
	registry->registerFactory(std::make_unique<TriggerViewFactory>(), 45);
	registry->registerFactory(std::make_unique<InfoViewFactory>(), -100);
}
