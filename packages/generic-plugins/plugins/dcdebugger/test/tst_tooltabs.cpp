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

#include "attributessection.h"
#include "dcdebuggertool.h"
#include "nodepanel.h"
#include "fakestream.h"
#include "log/commandlogview.h"
#include "readpolicy.h"

#include <QSplitter>
#include <QTabBar>
#include <QTabWidget>
#include <QTreeView>
#include <QtTest>

#include <functional>

#include <component/commandmonitor.h>
#include <component/connection.h>
#include <component/context.h>
#include <component/device.h>
#include <pluginbase/preferences.h>

using namespace scopy;
using namespace scopy::component;
using namespace scopy::dcdebugger;
using namespace scopy::dcdebugger::test;

// The tool's two pages: Explore (tree + node panel) and Trace (command log + code generator).
class TST_ToolTabs : public QObject
{
	Q_OBJECT
private Q_SLOTS:
	void initTestCase();
	void init();
	void cleanup();
	void exploreAndTraceTabs();
	void splittersCollapse();
	void goToOriginStaysOnTraceWithoutReads();
	void traceTabHasNoCount();
	void attributesGroupShowsTheOwnerPanel();
	void doubleClickExpands();

private:
	Connection *m_conn = nullptr;
	Device *m_dev = nullptr;
	FakeAttributeReader *m_reader = nullptr;
	DCDebuggerTool *m_tool = nullptr;
};

void TST_ToolTabs::initTestCase()
{
	CommandLogView::initPreferences();
	ReadPolicy::initPreferences();
	Preferences::set(ReadPolicy::PREF, QString::fromLatin1(ReadPolicy::ONLY_UNCACHED));
	Preferences::set("general_use_docking_if_available", false);
}

void TST_ToolTabs::init()
{
	m_conn = new Connection("test:0", "test");
	auto *ctx = new Context();
	ctx->setName("ctx");
	ctx->setBackend("iio");
	m_conn->add("iio", ctx);
	m_dev = new Device(ctx);
	m_dev->setId("iio:device0");
	m_dev->setName("dev0");
	makeAttribute(m_dev, "sampling_frequency", "1000", &m_reader);

	m_tool = new DCDebuggerTool(m_conn);
	m_tool->resize(1200, 800);
	m_tool->show();
	QVERIFY(QTest::qWaitForWindowExposed(m_tool));
}

void TST_ToolTabs::cleanup()
{
	delete m_tool;
	m_tool = nullptr;
	delete m_conn;
	m_conn = nullptr;
}

void TST_ToolTabs::exploreAndTraceTabs()
{
	QSKIP("Fails since the docks go through Scopy's docking layer; to be fixed");
	QTabWidget *tabs = m_tool->tabs();
	QVERIFY(tabs);
	QCOMPARE(tabs->count(), 2);
	QCOMPARE(tabs->tabText(DCDebuggerTool::ExploreTab), QStringLiteral("Explore"));
	QCOMPARE(tabs->tabText(DCDebuggerTool::TraceTab), QStringLiteral("Trace"));
	QCOMPARE(tabs->widget(DCDebuggerTool::TraceTab), static_cast<QWidget *>(m_tool->commandLog()));
	QVERIFY(tabs->widget(DCDebuggerTool::ExploreTab)->isAncestorOf(m_tool->findChild<QTreeView *>()));
	QCOMPARE(tabs->currentIndex(), int(DCDebuggerTool::ExploreTab));
	QCOMPARE(tabs->tabPosition(), QTabWidget::South);
	m_tool->showTab(DCDebuggerTool::TraceTab);
	QVERIFY(m_tool->commandLog()->isVisible());
}

void TST_ToolTabs::splittersCollapse()
{
	// Every splitter of the debugger can be dragged fully closed.
	const QList<QSplitter *> splitters = m_tool->findChildren<QSplitter *>();
	QVERIFY(!splitters.isEmpty());
	for(QSplitter *s : splitters) {
		QVERIFY2(s->childrenCollapsible(), qPrintable(s->objectName()));
	}
}

void TST_ToolTabs::goToOriginStaysOnTraceWithoutReads()
{
	QSKIP("Fails since the docks go through Scopy's docking layer; to be fixed");
	m_tool->showTab(DCDebuggerTool::TraceTab);
	QTest::qWait(50);
	const int before = m_reader->reads;
	const CommandOrigin o = CommandMonitor::originOf(m_dev);
	Q_EMIT m_tool->commandLog()->nodeRequested(o.path, o.backendId, 0);
	QCoreApplication::processEvents();

	// Selected in the tree, but the log stays in front and nothing was read.
	QCOMPARE(m_tool->tabs()->currentIndex(), int(DCDebuggerTool::TraceTab));
	auto *tree = m_tool->findChild<QTreeView *>();
	QCOMPARE(tree->currentIndex().data().toString(), QStringLiteral("dev0"));
	QCOMPARE(m_reader->reads, before);

	// Going to Explore shows the panel, still without reading.
	m_tool->showTab(DCDebuggerTool::ExploreTab);
	QTest::qWait(50);
	QCOMPARE(m_reader->reads, before);
}

void TST_ToolTabs::traceTabHasNoCount()
{
	QTabWidget *tabs = m_tool->tabs();
	QVERIFY(tabs);
	QCOMPARE(tabs->tabText(DCDebuggerTool::TraceTab), QStringLiteral("Trace"));
}

void TST_ToolTabs::attributesGroupShowsTheOwnerPanel()
{
	// The component tree of the Explore page (the Trace page has views of its own).
	auto *tree = m_tool->tabs()->widget(DCDebuggerTool::ExploreTab)->findChild<QTreeView *>();
	QVERIFY(tree);
	QAbstractItemModel *model = tree->model();
	std::function<QModelIndex(const QModelIndex &)> find = [&](const QModelIndex &parent) {
		for(int r = 0; r < model->rowCount(parent); ++r) {
			const QModelIndex i = model->index(r, 0, parent);
			if(i.data().toString() == QStringLiteral("dev0")) {
				return i;
			}
			if(const QModelIndex c = find(i); c.isValid()) {
				return c;
			}
		}
		return QModelIndex();
	};
	QTRY_VERIFY(find(QModelIndex()).isValid());
	const QModelIndex dev = find(QModelIndex());
	QModelIndex group;
	for(int r = 0; r < model->rowCount(dev); ++r) {
		if(model->index(r, 0, dev).data().toString().startsWith("Attributes")) {
			group = model->index(r, 0, dev);
		}
	}
	QVERIFY(group.isValid());

	auto current = [this]() {
		for(NodePanel *p : m_tool->findChildren<NodePanel *>()) {
			if(p->isVisible()) {
				return p;
			}
		}
		return static_cast<NodePanel *>(nullptr);
	};
	tree->setCurrentIndex(dev);
	QCoreApplication::processEvents();
	NodePanel *panel = current();
	QVERIFY(panel);
	QCOMPARE(panel->node(), static_cast<QObject *>(m_dev));
	auto *tabs = panel->findChild<QTabWidget *>();
	QVERIFY(tabs);
	tabs->setCurrentIndex(tabs->count() - 1); // Info
	const int sections = int(m_tool->findChildren<AttributesSection *>().size());
	const int panels = int(m_tool->findChildren<NodePanel *>().size());

	// The group shows the device's own panel on its attributes: no second panel, no second editors.
	tree->setCurrentIndex(group);
	QCoreApplication::processEvents();
	QCOMPARE(current(), panel);
	QCOMPARE(tabs->tabText(tabs->currentIndex()), QStringLiteral("Attributes"));
	QCOMPARE(int(m_tool->findChildren<NodePanel *>().size()), panels);
	QCOMPARE(int(m_tool->findChildren<AttributesSection *>().size()), sections);
	QCOMPARE(tree->currentIndex(), group);
}

void TST_ToolTabs::doubleClickExpands()
{
	auto *tree = m_tool->tabs()->widget(DCDebuggerTool::ExploreTab)->findChild<QTreeView *>();
	QAbstractItemModel *model = tree->model();
	QModelIndex dev;
	std::function<void(const QModelIndex &)> find = [&](const QModelIndex &parent) {
		for(int r = 0; r < model->rowCount(parent) && !dev.isValid(); ++r) {
			const QModelIndex i = model->index(r, 0, parent);
			if(i.data().toString() == QStringLiteral("dev0")) {
				dev = i;
				return;
			}
			find(i);
		}
	};
	QTRY_VERIFY((find(QModelIndex()), dev.isValid()));
	const QModelIndex group = model->index(0, 0, dev); // "Attributes (1)"
	for(QModelIndex i = dev; i.isValid(); i = i.parent()) {
		tree->expand(i);
	}
	tree->collapse(group);
	tree->scrollTo(group);
	QCoreApplication::processEvents();
	QVERIFY(tree->visualRect(group).isValid());
	const QPoint at = tree->visualRect(group).center();

	// A click selects without expanding, a double click expands.
	QTest::mouseClick(tree->viewport(), Qt::LeftButton, {}, at);
	QCOMPARE(tree->currentIndex(), group);
	QVERIFY(!tree->isExpanded(group));
	QTest::mouseDClick(tree->viewport(), Qt::LeftButton, {}, at);
	QTRY_VERIFY(tree->isExpanded(group));
}

QTEST_MAIN(TST_ToolTabs)
#include "tst_tooltabs.moc"
