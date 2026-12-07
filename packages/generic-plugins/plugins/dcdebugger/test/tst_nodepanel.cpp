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
#include "componenttreemodel.h"
#include "dcdebuggertool.h"
#include "fakestream.h"
#include "log/commandlogview.h"
#include "nodepanel.h"
#include "readpolicy.h"

#include <QAbstractProxyModel>
#include <QLineEdit>
#include <QLabel>
#include <QMainWindow>
#include <QSignalSpy>
#include <QScrollArea>
#include <QTabWidget>
#include <QTableWidget>
#include <QTreeView>
#include <QtTest>

#include <component/attribute.h>
#include <component/channel.h>
#include <component/commandmonitor.h>
#include <component/connection.h>
#include <component/context.h>
#include <component/device.h>
#include <iiowidget.h>
#include <menusectionwidget.h>
#include <pluginbase/preferences.h>
#include <scopy-core_config.h>
#include <widgets/animatedrefreshbtn.h>

using namespace scopy;
using namespace scopy::component;
using namespace scopy::dcdebugger;
using namespace scopy::dcdebugger::test;

class TST_NodePanel : public QObject
{
	Q_OBJECT
private Q_SLOTS:
	void init();
	void cleanup();
	void generalInfoStartsExpanded();
	void tabsAreAttributesThenInfo();
	void noAttributesNoAttributesTab();
	void generalInfoHelpsTheUser();
	void membersAreInTheInfoTab();
	void infoIsRefreshedWhenShown();
	void generalInfoAndMembersAlwaysShown();
	void editorsAreBuiltInSlicesWhileShown();
	void hiddenSectionBuildsNothing();
	void readsAskedEarlyApplyLater();
	void filterAppliesToLaterEditors();
	void cachedAttributeIsNotReadOnSelection_data();
	void cachedAttributeIsNotReadOnSelection();
	void cachedValueIsShown();
	void policyAutoReadsUncachedOnce();
	void failedAutoReadIsNotRetried();
	void refreshButtonAlwaysReads();
	void readButtonOfTheWidgetReads();
	void everySelectionReadsEachTime();
	void treeSelectionFollowsThePolicy_data();
	void treeSelectionFollowsThePolicy();
	void preferenceChangeAppliesOnNextSelection();
	void logNavigationDoesNotRead_data();
	void logNavigationDoesNotRead();
	void deferredViewsAreBuiltOnceShown();
	void deferredViewsFinishLoading();

private:
	static void setMode(const char *mode) { Preferences::set(ReadPolicy::PREF, QString::fromLatin1(mode)); }
	int totalReads() const { return m_ra->reads + m_rb->reads; }
	// Built at once (the editors are otherwise built a few at a time while shown).
	NodePanel *devicePanel()
	{
		NodePanel *panel = createNodePanel(m_dev, NodeKind::Device, "dev", {}, {});
		panel->finishLoading();
		return panel;
	}
	void showTool();
	void selectNode(QObject *node);
	// Waits until the shown panel has built its views and editors: every read they trigger
	// (the widgets' own, the policy's automatic one) has been issued by then.
	void waitShownPanelLoaded();
	NodePanel *shownPanel() const;
	QObject *currentNode() const;
	QTreeView *tree() const;

	Connection *m_conn = nullptr;
	Context *m_ctx = nullptr;
	Device *m_dev = nullptr;
	// "a" holds a cached value, "b" has none.
	Attribute *m_a = nullptr;
	Attribute *m_b = nullptr;
	FakeAttributeReader *m_ra = nullptr;
	FakeAttributeReader *m_rb = nullptr;
	QMainWindow *m_win = nullptr;
	DCDebuggerTool *m_tool = nullptr;
};

void TST_NodePanel::init()
{
	Preferences::init(ReadPolicy::PREF, QString::fromLatin1(ReadPolicy::ONLY_UNCACHED));
	setMode(ReadPolicy::ONLY_UNCACHED);
	// An IIOWidget reads its attribute once on its own: when built with lazy loading off (here, so the
	// counts are deterministic), on its first show with it on.
	Preferences::set("iiowidgets_use_lazy_loading", false);

	m_conn = new Connection("fake:0", "fake");
	m_ctx = new Context();
	m_ctx->setName("ctx");
	m_conn->add("fake", m_ctx);
	m_dev = new Device(m_ctx);
	m_dev->setName("dev");
	m_a = makeAttribute(m_dev, "a", "10", &m_ra);
	m_a->setCachedValue("cached");
	m_b = makeAttribute(m_dev, "b", "20", &m_rb);
}

void TST_NodePanel::cleanup()
{
	if(m_tool) {
		m_tool->clear();
	}
	delete m_win;
	m_win = nullptr;
	m_tool = nullptr;
	delete m_conn;
	m_conn = nullptr;
}

void TST_NodePanel::showTool()
{
	m_win = new QMainWindow();
	m_win->resize(1400, 900);
	m_win->show();
	m_tool = new DCDebuggerTool(m_conn);
	m_win->setCentralWidget(m_tool);
	QVERIFY(QTest::qWaitForWindowExposed(m_win));
}

QTreeView *TST_NodePanel::tree() const
{
	// The command log has a tree view too: take the one over the component tree.
	for(QTreeView *t : m_tool->findChildren<QTreeView *>()) {
		if(qobject_cast<QAbstractProxyModel *>(t->model())) {
			return t;
		}
	}
	return nullptr;
}

void TST_NodePanel::selectNode(QObject *node)
{
	auto *model = m_tool->findChild<ComponentTreeModel *>();
	auto *proxy = qobject_cast<QAbstractProxyModel *>(tree()->model());
	const QModelIndex idx = proxy->mapFromSource(model->indexOf(node));
	QVERIFY(idx.isValid());
	tree()->scrollTo(idx);
	tree()->setCurrentIndex(idx);
	waitShownPanelLoaded();
}

NodePanel *TST_NodePanel::shownPanel() const
{
	for(NodePanel *p : m_tool->findChildren<NodePanel *>()) {
		if(p->isVisible()) {
			return p;
		}
	}
	return nullptr;
}

void TST_NodePanel::waitShownPanelLoaded()
{
	QTRY_VERIFY(shownPanel());
	QTRY_VERIFY(shownPanel()->isLoaded());
}

QObject *TST_NodePanel::currentNode() const
{
	auto *model = m_tool->findChild<ComponentTreeModel *>();
	auto *proxy = qobject_cast<QAbstractProxyModel *>(tree()->model());
	return model->objectAt(proxy->mapToSource(tree()->currentIndex()));
}

void TST_NodePanel::generalInfoStartsExpanded()
{
	// A node with attributes used to get its "General info" collapsed.
	NodePanel *panel = devicePanel();
	auto *info = panel->findChild<MenuSectionCollapseWidget *>("generalInfoSection");
	QVERIFY(info);
	QVERIFY(!info->collapsed());
	// The developers' properties: open, in DEV_MODE builds only.
	auto *props = panel->findChild<MenuSectionCollapseWidget *>("propertiesSection");
#ifdef SCOPY_DEV_MODE
	QVERIFY(props && !props->collapsed());
#else
	QVERIFY(!props);
#endif
	delete panel;
}

namespace {
QStringList tabTitles(NodePanel *panel)
{
	QStringList out;
	auto *tabs = panel->findChild<QTabWidget *>();
	for(int i = 0; tabs && i < tabs->count(); ++i) {
		out.append(tabs->tabText(i));
	}
	return out;
}

QStringList infoRow(NodePanel *panel, const QString &label)
{
	auto *section = panel->findChild<MenuSectionCollapseWidget *>("generalInfoSection");
	auto *table = section ? section->findChild<QTableWidget *>() : nullptr;
	for(int r = 0; table && r < table->rowCount(); ++r) {
		if(table->item(r, 0)->text() == label) {
			return {label, table->item(r, 1)->text()};
		}
	}
	return {};
}
} // namespace

void TST_NodePanel::tabsAreAttributesThenInfo()
{
	NodePanel *panel = devicePanel();
	QCOMPARE(tabTitles(panel), QStringList({"Attributes", "Info"}));
	auto *tabs = panel->findChild<QTabWidget *>();
	QCOMPARE(tabs->currentWidget()->objectName(), QStringLiteral("nodePanelAttributes"));
	QVERIFY(panel->findChild<QScrollArea *>("nodePanelInfo")
			->isAncestorOf(panel->findChild<MenuSectionCollapseWidget *>("generalInfoSection")));
	delete panel;
}

void TST_NodePanel::noAttributesNoAttributesTab()
{
	auto *bare = new Device(m_ctx);
	bare->setName("bare");
	NodePanel *panel = createNodePanel(bare, NodeKind::Device, "bare", {}, {});
	QCOMPARE(tabTitles(panel), QStringList({"Info"}));
	QVERIFY(!panel->findChild<QScrollArea *>("nodePanelAttributes"));
	delete panel;
}

void TST_NodePanel::generalInfoHelpsTheUser()
{
	auto *ch = new Channel(m_dev);
	ch->setId("voltage0");
	NodePanel *panel = devicePanel();
	QCOMPARE(infoRow(panel, "Type"), QStringList({"Type", "Device"}));
	QCOMPARE(infoRow(panel, "Name"), QStringList({"Name", "dev"}));
	QCOMPARE(infoRow(panel, "Attributes"), QStringList({"Attributes", "2"}));
	QCOMPARE(infoRow(panel, "Channels"), QStringList({"Channels", "1 (1 input, 0 output)"}));
	QVERIFY(infoRow(panel, "class").isEmpty()); // no class name
	delete panel;

	panel = createNodePanel(m_a, NodeKind::Attribute, "a", {}, {});
	QCOMPARE(infoRow(panel, "Value"), QStringList({"Value", m_a->cachedValue()}));
	QCOMPARE(infoRow(panel, "Access"), QStringList({"Access", "read only"}));
	delete panel;
}

void TST_NodePanel::membersAreInTheInfoTab()
{
	auto *ch = new Channel(m_dev);
	ch->setId("voltage0");
	NodePanel *panel = createNodePanel(m_dev, NodeKind::Device, "dev", {}, {m_a, m_b, ch});
	auto *members = panel->findChild<QWidget *>("membersSection");
	QVERIFY(members);
	QVERIFY(panel->findChild<QScrollArea *>("nodePanelInfo")->isAncestorOf(members));
	auto *table = members->findChild<QTableWidget *>();
	QCOMPARE(table->rowCount(), 1); // the attributes have their own tab
	QCOMPARE(table->item(0, 0)->text(), QStringLiteral("voltage0"));
	delete panel;
}

void TST_NodePanel::infoIsRefreshedWhenShown()
{
	NodePanel *panel = createNodePanel(m_a, NodeKind::Attribute, "a", {}, {});
	panel->resize(800, 600);
	panel->show();
	QVERIFY(QTest::qWaitForWindowExposed(panel));
	auto *tabs = panel->findChild<QTabWidget *>();
	tabs->setCurrentWidget(panel->findChild<QScrollArea *>("nodePanelAttributes"));
	const int reads = totalReads();
	m_a->setCachedValue("42");
	QVERIFY(infoRow(panel, "Value") != QStringList({"Value", "42"}));
	// Opening the Info tab updates it from the cached value, without reading the device.
	tabs->setCurrentWidget(panel->findChild<QScrollArea *>("nodePanelInfo"));
	QCOMPARE(infoRow(panel, "Value"), QStringList({"Value", "42"}));
	QCOMPARE(totalReads(), reads);
	delete panel;
}

void TST_NodePanel::generalInfoAndMembersAlwaysShown()
{
	// A node without members still lists them (none).
	auto *bare = new Device(m_ctx);
	bare->setName("bare");
	NodePanel *panel = createNodePanel(bare, NodeKind::Device, "bare", {}, {});
	auto *members = panel->findChild<QWidget *>("membersSection");
	QVERIFY(members);
	auto *table = members->findChild<QTableWidget *>();
	QCOMPARE(table->rowCount(), 1);
	QCOMPARE(table->item(0, 0)->text(), QStringLiteral("No members"));
	QVERIFY(!panel->findChild<QWidget *>("capabilitiesSection")); // only when there are some
	delete panel;

	// A group: general info (type, name, member count) and its members.
	auto *ch = new Channel(m_dev);
	ch->setId("voltage0");
	panel = createNodePanel(nullptr, NodeKind::Group, "Channels", {}, {ch});
	QCOMPARE(tabTitles(panel), QStringList({"Info"}));
	QCOMPARE(infoRow(panel, "Type"), QStringList({"Type", "Group"}));
	QCOMPARE(infoRow(panel, "Name"), QStringList({"Name", "Channels"}));
	QCOMPARE(infoRow(panel, "Members"), QStringList({"Members", "1"}));
	QVERIFY(panel->findChild<QWidget *>("membersSection"));
	delete panel;

	// A group of attributes edits them and has the info too.
	panel = createNodePanel(nullptr, NodeKind::Group, "Attributes", {}, {m_a, m_b});
	QCOMPARE(tabTitles(panel), QStringList({"Attributes", "Info"}));
	QCOMPARE(infoRow(panel, "Members"), QStringList({"Members", "2"}));
	delete panel;
}

namespace {
QList<Attribute *> manyAttributes(QObject *parent, int n, QList<FakeAttributeReader *> *readers = nullptr)
{
	QList<Attribute *> out;
	for(int i = 0; i < n; ++i) {
		FakeAttributeReader *r = nullptr;
		out.append(makeAttribute(parent, QStringLiteral("attr%1").arg(i), "1", &r));
		if(readers) {
			readers->append(r);
		}
	}
	return out;
}
} // namespace

void TST_NodePanel::editorsAreBuiltInSlicesWhileShown()
{
	QObject owner;
	const QList<Attribute *> attrs = manyAttributes(&owner, 300);
	auto *dev = new Device(m_ctx);
	for(Attribute *a : attrs) {
		a->setParent(dev);
	}
	NodePanel *panel = createNodePanel(dev, NodeKind::Device, "many", {}, {});
	auto *section = panel->findChild<AttributesSection *>();
	QVERIFY(section);
	QCOMPARE(section->count(), 0); // nothing built before it is shown
	QVERIFY(!panel->isLoaded());
	QVERIFY(panel->findChild<QLabel *>("attributesLoading"));
	QSignalSpy loaded(panel, &NodePanel::loaded);
	panel->show();
	QVERIFY(QTest::qWaitForWindowExposed(panel));
	QTRY_VERIFY_WITH_TIMEOUT(panel->isLoaded(), 10000);
	QCOMPARE(section->count(), 300);
	QCOMPARE(loaded.count(), 1);
	QVERIFY(!panel->findChild<QLabel *>("attributesLoading"));
	delete panel;
}

void TST_NodePanel::hiddenSectionBuildsNothing()
{
	AttributesSection section("Attributes", {m_a, m_b});
	QCoreApplication::processEvents(); // the slice timer only starts when shown
	QCOMPARE(section.count(), 0);
	QCOMPARE(section.total(), 2);
	QSignalSpy loaded(&section, &AttributesSection::loaded);
	section.finishLoading();
	QCOMPARE(section.count(), 2);
	QVERIFY(section.isLoaded());
	QCOMPARE(loaded.count(), 1);
}

void TST_NodePanel::readsAskedEarlyApplyLater()
{
	setMode(ReadPolicy::EVERY_SELECTION);
	AttributesSection section("Attributes", {m_a, m_b});
	section.refresh(); // nothing built yet
	QCOMPARE(totalReads(), 0);
	section.finishLoading();
	// Each widget reads once on its own (lazy loading off), plus the refresh asked earlier.
	QCOMPARE(m_ra->reads, 2);
	QCOMPARE(m_rb->reads, 2);
	section.refresh();
	QCOMPARE(m_ra->reads, 3);
}

void TST_NodePanel::filterAppliesToLaterEditors()
{
	auto *dev = new Device(m_ctx);
	manyAttributes(dev, 10);
	NodePanel *panel = createNodePanel(dev, NodeKind::Device, "many", {}, {});
	auto *filter = panel->findChild<QLineEdit *>("attributesFilter");
	QVERIFY(filter);
	filter->setText("attr1"); // attr1 only (attr10+ do not exist)
	panel->finishLoading();
	int visible = 0;
	for(IIOWidget *w : panel->findChildren<IIOWidget *>()) {
		visible += w->isVisibleTo(panel) ? 1 : 0;
	}
	QCOMPARE(visible, 1);
	delete panel;
}

void TST_NodePanel::cachedAttributeIsNotReadOnSelection_data()
{
	QTest::addColumn<bool>("lazyLoading");
	QTest::addColumn<int>("builtReads");
	QTest::newRow("lazy loading off") << false << 1;
	QTest::newRow("lazy loading on") << true << 0;
}

void TST_NodePanel::cachedAttributeIsNotReadOnSelection()
{
	QFETCH(bool, lazyLoading);
	QFETCH(int, builtReads);
	Preferences::set("iiowidgets_use_lazy_loading", lazyLoading);
	// Each widget reads its attribute once (built or first shown); that read caches "b", so the
	// selection adds no read.
	NodePanel *panel = devicePanel();
	QCOMPARE(m_ra->reads, builtReads);
	QCOMPARE(m_rb->reads, builtReads);
	panel->show();
	QVERIFY(QTest::qWaitForWindowExposed(panel));
	QCOMPARE(m_ra->reads, 1);
	QCOMPARE(m_rb->reads, 1);
	delete panel;
}

void TST_NodePanel::cachedValueIsShown()
{
	// Lazy loading on: the widgets read nothing until shown, yet show what is cached.
	Preferences::set("iiowidgets_use_lazy_loading", true);
	m_b->setCachedValue("beta");
	NodePanel *panel = devicePanel();
	QCOMPARE(totalReads(), 0);
	QStringList texts;
	for(QLineEdit *e : panel->findChildren<QLineEdit *>()) {
		texts.append(e->text());
	}
	QVERIFY2(texts.contains("cached"), qPrintable(texts.join('|')));
	QVERIFY2(texts.contains("beta"), qPrintable(texts.join('|')));
	delete panel;
}

void TST_NodePanel::policyAutoReadsUncachedOnce()
{
	QVERIFY(!ReadPolicy::takeAutoRead(m_a)); // cached
	QVERIFY(ReadPolicy::takeAutoRead(m_b));	 // uncached, first time
	QVERIFY(!ReadPolicy::takeAutoRead(m_b)); // once, even while still uncached

	// Suppressed (log navigation): no read, and the one automatic read is not used up.
	Attribute *c = makeAttribute(m_dev, "c", "30");
	{
		ReadPolicy::Suppress suppress;
		QVERIFY(!ReadPolicy::takeAutoRead(c));
	}
	QVERIFY(ReadPolicy::takeAutoRead(c));

	setMode(ReadPolicy::EVERY_SELECTION);
	QVERIFY(ReadPolicy::takeAutoRead(m_a));
	QVERIFY(ReadPolicy::takeAutoRead(m_a));
	QVERIFY(ReadPolicy::takeAutoRead(m_b));
}

void TST_NodePanel::failedAutoReadIsNotRetried()
{
	m_rb->fail = true;
	NodePanel *panel = devicePanel();
	QCOMPARE(m_rb->reads, 1); // the widget's own read
	panel->show();
	QVERIFY(QTest::qWaitForWindowExposed(panel));
	QCOMPARE(m_rb->reads, 2); // still uncached: the one automatic read
	QVERIFY(m_b->cachedValue().isEmpty());
	panel->hide();
	panel->show();
	NodePanel *second = devicePanel(); // its widgets read on their own
	second->show();
	QCOMPARE(m_rb->reads, 3); // never auto-read twice
	QCOMPARE(m_ra->reads, 2);
	delete second;
	delete panel;
}

void TST_NodePanel::refreshButtonAlwaysReads()
{
	NodePanel *panel = devicePanel();
	panel->show();
	QVERIFY(QTest::qWaitForWindowExposed(panel));
	const int a0 = m_ra->reads;
	const int b0 = m_rb->reads;
	auto *refresh = panel->findChild<AnimatedRefreshBtn *>();
	QVERIFY(refresh);
	refresh->click();
	QCOMPARE(m_ra->reads, a0 + 1); // cached or not
	QCOMPARE(m_rb->reads, b0 + 1);
	refresh->click();
	QCOMPARE(m_ra->reads, a0 + 2);
	QCOMPARE(m_rb->reads, b0 + 2);
	delete panel;
}

void TST_NodePanel::readButtonOfTheWidgetReads()
{
	NodePanel *panel = devicePanel();
	panel->show();
	QVERIFY(QTest::qWaitForWindowExposed(panel));
	const auto widgets = panel->findChildren<IIOWidget *>();
	QCOMPARE(widgets.size(), 2);
	const int before = totalReads();
	for(IIOWidget *w : widgets) {
		w->readAsync(); // what the read button of the widget does
	}
	QCOMPARE(totalReads(), before + 2);
	delete panel;
}

void TST_NodePanel::everySelectionReadsEachTime()
{
	setMode(ReadPolicy::EVERY_SELECTION);
	NodePanel *panel = devicePanel();
	QCOMPARE(totalReads(), 2); // the widgets' own reads
	panel->show();
	QVERIFY(QTest::qWaitForWindowExposed(panel));
	QCOMPARE(m_ra->reads, 2);
	QCOMPARE(m_rb->reads, 2);
	panel->hide();
	panel->show();
	QCOMPARE(m_ra->reads, 3);
	QCOMPARE(m_rb->reads, 3);
	delete panel;
}

void TST_NodePanel::treeSelectionFollowsThePolicy_data()
{
	QTest::addColumn<QString>("mode");
	QTest::addColumn<int>("selectA");
	QTest::addColumn<int>("selectB");
	QTest::addColumn<int>("expandA");
	QTest::addColumn<int>("expandB");
	// Selecting builds the panel: its widgets read each attribute once, then the policy applies.
	QTest::newRow("only uncached") << QString(ReadPolicy::ONLY_UNCACHED) << 1 << 2 << 1 << 2;
	QTest::newRow("every selection") << QString(ReadPolicy::EVERY_SELECTION) << 2 << 2 << 3 << 3;
}

void TST_NodePanel::treeSelectionFollowsThePolicy()
{
	QFETCH(QString, mode);
	QFETCH(int, selectA);
	QFETCH(int, selectB);
	QFETCH(int, expandA);
	QFETCH(int, expandB);
	setMode(mode.toLatin1().constData());
	m_rb->fail = true; // "b" stays uncached
	showTool();
	QCOMPARE(totalReads(), 0);

	selectNode(m_dev);
	QCOMPARE(m_ra->reads, selectA);
	QCOMPARE(m_rb->reads, selectB);

	// Opening the group of attributes follows the same policy.
	auto *model = m_tool->findChild<ComponentTreeModel *>();
	auto *proxy = qobject_cast<QAbstractProxyModel *>(tree()->model());
	const QModelIndex group = model->indexOf(m_a).parent();
	QVERIFY(model->isGroup(group));
	tree()->expand(proxy->mapFromSource(group));
	QCOMPARE(m_ra->reads, expandA);
	QCOMPARE(m_rb->reads, expandB);
}

void TST_NodePanel::preferenceChangeAppliesOnNextSelection()
{
	m_rb->fail = true; // "b" stays uncached
	showTool();
	selectNode(m_dev); // the widgets' own reads, then the automatic read of "b"
	QCOMPARE(m_ra->reads, 1);
	QCOMPARE(m_rb->reads, 2);
	setMode(ReadPolicy::EVERY_SELECTION);
	selectNode(m_ctx);
	selectNode(m_dev); // the panel is reused: no widget reads
	QCOMPARE(m_ra->reads, 2);
	QCOMPARE(m_rb->reads, 3);
	setMode(ReadPolicy::ONLY_UNCACHED);
	selectNode(m_ctx);
	selectNode(m_dev);
	QCOMPARE(m_ra->reads, 2);
	QCOMPARE(m_rb->reads, 3);
}

void TST_NodePanel::logNavigationDoesNotRead_data()
{
	QTest::addColumn<QString>("mode");
	QTest::addColumn<int>("afterA");
	QTest::addColumn<int>("afterB");
	// Selecting the device afterwards: the navigation did not use up the one automatic read of "b".
	QTest::newRow("only uncached") << QString(ReadPolicy::ONLY_UNCACHED) << 1 << 3;
	QTest::newRow("every selection") << QString(ReadPolicy::EVERY_SELECTION) << 2 << 3;
}

void TST_NodePanel::logNavigationDoesNotRead()
{
	QFETCH(QString, mode);
	QFETCH(int, afterA);
	QFETCH(int, afterB);
	setMode(mode.toLatin1().constData());
	m_rb->fail = true; // "b" stays uncached
	showTool();
	selectNode(m_ctx);
	QCOMPARE(totalReads(), 0);

	// A click on a log row of "b": deep in a collapsed group, whose panel was never shown. Only the
	// new panel's widget reads (on its own), the policy adds nothing.
	const CommandOrigin o = CommandMonitor::originOf(m_b);
	Q_EMIT m_tool->commandLog()->nodeRequested(o.path, o.backendId, o.object);
	waitShownPanelLoaded();
	QCOMPARE(currentNode(), m_b);
	QCOMPARE(m_ra->reads, 0);
	QCOMPARE(m_rb->reads, 1);

	// The row of the device itself: its new panel's widgets read, nothing more.
	const CommandOrigin d = CommandMonitor::originOf(m_dev);
	Q_EMIT m_tool->commandLog()->nodeRequested(d.path, d.backendId, d.object);
	waitShownPanelLoaded();
	QCOMPARE(currentNode(), m_dev);
	QCOMPARE(m_ra->reads, 1);
	QCOMPARE(m_rb->reads, 2);

	// Normal selection reads again.
	selectNode(m_ctx);
	selectNode(m_dev);
	QCOMPARE(m_ra->reads, afterA);
	QCOMPARE(m_rb->reads, afterB);
}

void TST_NodePanel::deferredViewsAreBuiltOnceShown()
{
	const QStringList all = std::unique_ptr<NodePanel>(devicePanel())->viewTitles();
	QVERIFY(all.size() >= 2);
	std::unique_ptr<NodePanel> panel(createNodePanel(m_dev, NodeKind::Device, "dev", {}, {}, nullptr, true));
	QCOMPARE(panel->viewTitles(), all.mid(0, 1)); // the first tab only, until shown
	QVERIFY(!panel->isLoaded());

	QSignalSpy selected(panel.get(), &NodePanel::selected);
	panel->resize(800, 600);
	panel->show();
	QCOMPARE(selected.count(), 0); // the views still to come connect to it
	QTRY_COMPARE(panel->viewTitles(), all);
	QCOMPARE(selected.count(), 1);
	if(auto *tabs = panel->findChild<QTabWidget *>()) {
		QCOMPARE(tabs->currentIndex(), 0);
	}
}

void TST_NodePanel::deferredViewsFinishLoading()
{
	const QStringList all = std::unique_ptr<NodePanel>(devicePanel())->viewTitles();
	std::unique_ptr<NodePanel> panel(createNodePanel(m_dev, NodeKind::Device, "dev", {}, {}, nullptr, true));
	QSignalSpy loaded(panel.get(), &NodePanel::loaded);
	panel->finishLoading(); // hidden: built now
	QCOMPARE(panel->viewTitles(), all);
	QVERIFY(panel->isLoaded());
	QCOMPARE(loaded.count(), 1);
}

QTEST_MAIN(TST_NodePanel)
#include "tst_nodepanel.moc"
