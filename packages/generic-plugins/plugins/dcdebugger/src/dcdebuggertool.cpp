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

#include "dcdebuggertool.h"

#include "componenttreemodel.h"
#include "log/commandlogview.h"
#include "nodepanel.h"
#include "splitterpane.h"
#include "readpolicy.h"
#include "sidesplitter.h"

#include <QCursor>
#include <climits>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QStackedWidget>
#include <QTabBar>
#include <QTabWidget>
#include <QTreeView>
#include <QVBoxLayout>

#include <component/attribute.h>
#include <component/attributereader.h>
#include <component/commandmonitor.h>
#include <component/connection.h>
#include <dcdebugger/style_properties.h>
#include <style.h>
#include <tooltemplate.h>
#include <widgets/searchbar.h>

using namespace scopy;
using namespace scopy::dcdebugger;

namespace {
constexpr const char *MAIN_SPLIT_KEY = "tool/mainSplit";
constexpr const char *TAB_KEY = "tool/tab";
} // namespace

DCDebuggerTool::DCDebuggerTool(component::Connection *conn, QWidget *parent)
	: QWidget(parent)
	, m_conn(conn)
{
	auto *lay = new QVBoxLayout(this);
	lay->setContentsMargins(0, 0, 0, 0);

	m_tool = new ToolTemplate(this);
	m_tool->layout()->setContentsMargins(0, 0, 0, 0);
	m_tool->topContainer()->setVisible(false);
	m_tool->topContainerMenuControl()->setVisible(false);
	m_tool->bottomContainer()->setVisible(false);
	m_tool->rightContainer()->setVisible(false);
	m_tool->leftContainer()->setVisible(false);
	m_tool->topCentral()->setVisible(false);
	m_tool->centralContainer()->setVisible(true);
	lay->addWidget(m_tool);

	// Both sides are SplitterPanes: the handle moves smoothly over the whole width.
	auto *splitter = new QSplitter(Qt::Horizontal, this);
	splitter->setContentsMargins(8, 8, 8, 8);
	splitter->setChildrenCollapsible(true);
	m_mainSplitter = splitter;

	auto *treeContainer = new QWidget();
	Style::setBackgroundColor(treeContainer, json::theme::background_subtle);
	buildTree(treeContainer);

	auto *panelContainer = new QWidget();
	auto *panelLay = new QVBoxLayout(panelContainer);
	panelLay->setContentsMargins(0, 0, 0, 0);
	m_panels = new QStackedWidget(panelContainer);
	m_emptyPanel = new QLabel("Select a node in the tree", m_panels);
	static_cast<QLabel *>(m_emptyPanel)->setAlignment(Qt::AlignCenter);
	Style::setStyle(m_emptyPanel, style::properties::label::subtle);
	m_panels->addWidget(m_emptyPanel);
	panelLay->addWidget(m_panels);
	// Only the shown panel sizes the stack: a large cached one must not make the others scroll.
	connect(m_panels, &QStackedWidget::currentChanged, this, [this](int current) {
		for(int i = 0; i < m_panels->count(); ++i) {
			const auto policy = i == current ? QSizePolicy::Preferred : QSizePolicy::Ignored;
			m_panels->widget(i)->setSizePolicy(policy, policy);
		}
	});

	splitter->addWidget(new SplitterPane(treeContainer, splitter));
	splitter->addWidget(new SplitterPane(panelContainer, splitter));
	splitter->setStretchFactor(0, 1);
	splitter->setStretchFactor(1, 1);
	splitter->setSizes({INT_MAX / 2, INT_MAX / 2});

	// Two pages: Explore (tree | node panel) and Trace (the command log of this connection, with
	// its code generator).
	m_log = new CommandLogView();
	m_log->setContentsMargins(8, 8, 8, 8);
	if(m_conn) {
		m_log->setUri(m_conn->uri());
		// Every view (context) of the connection shares this one monitor.
		m_log->setMonitor(component::CommandMonitor::of(m_conn));
	}
	connect(m_log, &CommandLogView::nodeRequested, this, &DCDebuggerTool::selectOrigin);
	m_tabs = new QTabWidget(this);
	m_tabs->setObjectName("dcdebuggerTabs");
	m_tabs->setDocumentMode(true);
	m_tabs->setTabPosition(QTabWidget::South); // page tabs at the bottom, like a workbook
	m_tabs->addTab(splitter, EXPLORE_TITLE);
	m_tabs->addTab(m_log, TRACE_TITLE);
	m_tabs->setTabToolTip(ExploreTab, "Component tree and the selected node's views");
	m_tool->addWidgetToCentralContainerHelper(m_tabs);

	// The Trace page shows when commands are being recorded.
	connect(m_log, &CommandLogView::recordingChanged, this, &DCDebuggerTool::updateLogTab);
	updateLogTab();

	m_model->setConnection(m_conn);
}

void DCDebuggerTool::storeLayout()
{
	layoutstate::setValue(MAIN_SPLIT_KEY, m_mainSplitter->saveState());
	layoutstate::setValue(TAB_KEY, int(currentTab()));
}

void DCDebuggerTool::restoreLayout()
{
	const QByteArray split = layoutstate::value(MAIN_SPLIT_KEY).toByteArray();
	if(!split.isEmpty()) {
		m_mainSplitter->restoreState(split);
	}
	const int tab = layoutstate::value(TAB_KEY, int(ExploreTab)).toInt();
	showTab(tab == TraceTab ? TraceTab : ExploreTab);
}

DCDebuggerTool::~DCDebuggerTool()
{
	// The log goes away with the children, after this object's own members.
	disconnect(m_log, nullptr, this, nullptr);
	clear();
}

void DCDebuggerTool::buildTree(QWidget *parent)
{
	auto *lay = new QVBoxLayout(parent);
	lay->setContentsMargins(0, 0, 0, 0);
	lay->setSpacing(6);

	m_search = new SearchBar({}, parent);
	m_search->getLineEdit()->setPlaceholderText("Filter by name");
	lay->addWidget(m_search);

	m_model = new ComponentTreeModel(this);
	m_proxy = new QSortFilterProxyModel(this);
	m_proxy->setSourceModel(m_model);
	m_proxy->setRecursiveFilteringEnabled(true);
	m_proxy->setFilterCaseSensitivity(Qt::CaseInsensitive);
	m_proxy->setFilterKeyColumn(ComponentTreeModel::NameColumn);

	m_tree = new QTreeView(parent);
	m_tree->setModel(m_proxy);
	m_tree->setUniformRowHeights(true);
	m_tree->setExpandsOnDoubleClick(false);
	m_tree->setSelectionBehavior(QAbstractItemView::SelectRows);
	m_tree->setSelectionMode(QAbstractItemView::SingleSelection);
	m_tree->header()->setStretchLastSection(true);
	m_tree->header()->setSectionResizeMode(QHeaderView::Interactive);
	m_tree->setColumnWidth(ComponentTreeModel::NameColumn, 320);
	Style::setStyle(m_tree, style::properties::dcdebugger::treeView);
	Style::setStyle(m_tree->header(), style::properties::dcdebugger::headerView);
	lay->addWidget(m_tree);

	connect(m_tree->selectionModel(), &QItemSelectionModel::currentChanged, this,
		[this](const QModelIndex &current) { onCurrentChanged(current); });
	connect(m_tree, &QTreeView::clicked, this, &DCDebuggerTool::onClicked);
	connect(m_tree, &QTreeView::expanded, this, &DCDebuggerTool::onExpanded);
	connect(m_search->getLineEdit(), &QLineEdit::textChanged, this, &DCDebuggerTool::onFilterChanged);
	connect(m_model, &ComponentTreeModel::rebuilt, this, &DCDebuggerTool::expandDefault);
}

void DCDebuggerTool::rebuild()
{
	clearPanels();
	m_model->setConnection(m_conn);
}

void DCDebuggerTool::clear()
{
	clearPanels();
	m_model->clearTree();
	m_conn = nullptr;
}

void DCDebuggerTool::clearPanels()
{
	m_panels->setCurrentWidget(m_emptyPanel);
	for(NodePanel *p : std::as_const(m_panelCache)) {
		// Running acquisitions close their streams before the tree can go away.
		p->shutdown();
		m_panels->removeWidget(p);
		delete p;
	}
	m_panelCache.clear();
}

void DCDebuggerTool::showTab(Tab tab) { m_tabs->setCurrentIndex(int(tab)); }

DCDebuggerTool::Tab DCDebuggerTool::currentTab() const
{
	return m_tabs->currentIndex() == TraceTab ? TraceTab : ExploreTab;
}

void DCDebuggerTool::updateLogTab()
{
	// "● Trace" while commands are being recorded; no entry count.
	const bool recording = m_log->isRecording();
	const QString text = (recording ? QStringLiteral("● ") : QString()) + QString::fromLatin1(TRACE_TITLE);
	const QString tip = QStringLiteral("Command log and code generator") +
		(recording ? QStringLiteral(" · recording commands") : QString());
	m_tabs->setTabText(TraceTab, text);
	m_tabs->setTabToolTip(TraceTab, tip);
}

void DCDebuggerTool::expandDefault()
{
	// Connection, its views and the top level of every view.
	const QModelIndex root = m_proxy->index(0, 0);
	if(!root.isValid()) {
		return;
	}
	m_tree->expand(root);
	for(int g = 0; g < m_proxy->rowCount(root); ++g) {
		const QModelIndex group = m_proxy->index(g, 0, root);
		m_tree->expand(group);
		for(int c = 0; c < m_proxy->rowCount(group); ++c) {
			if(m_model->kindAt(m_proxy->mapToSource(m_proxy->index(c, 0, group))) == NodeKind::Context) {
				m_tree->expand(m_proxy->index(c, 0, group));
			}
		}
	}
	m_tree->setCurrentIndex(root);
}

QString DCDebuggerTool::panelKey(const QModelIndex &sourceIndex) const
{
	const QModelIndex idx = sourceIndex.siblingAtColumn(ComponentTreeModel::NameColumn);
	if(m_model->isGroup(idx)) {
		return QStringLiteral("group:%1:%2")
			.arg(quintptr(m_model->objectAt(idx.parent())), 0, 16)
			.arg(idx.data(ComponentTreeModel::GroupNameRole).toString());
	}
	return QStringLiteral("node:%1").arg(quintptr(m_model->objectAt(idx)), 0, 16);
}

QModelIndex DCDebuggerTool::attributesOwner(const QModelIndex &group) const
{
	if(!m_model->isGroup(group)) {
		return {};
	}
	const QModelIndex owner = group.parent().siblingAtColumn(ComponentTreeModel::NameColumn);
	QObject *node = owner.isValid() && !m_model->isGroup(owner) ? m_model->objectAt(owner) : nullptr;
	if(!node) {
		return {};
	}
	const QList<QObject *> children = m_model->childObjects(group);
	const QList<component::Attribute *> own =
		node->findChildren<component::Attribute *>(QString(), Qt::FindDirectChildrenOnly);
	if(children.isEmpty() || children.size() != own.size()) {
		return {};
	}
	for(QObject *c : children) {
		auto *attr = qobject_cast<component::Attribute *>(c);
		if(!attr || !own.contains(attr)) {
			return {};
		}
	}
	return owner;
}

void DCDebuggerTool::onCurrentChanged(const QModelIndex &proxyIndex)
{
	QModelIndex src = m_proxy->mapToSource(proxyIndex).siblingAtColumn(ComponentTreeModel::NameColumn);
	if(!src.isValid()) {
		m_panels->setCurrentWidget(m_emptyPanel);
		return;
	}
	// A node's "Attributes" group shows the node's own panel on its attributes, instead of a
	// second set of editors for the same attributes. The tree selection stays on the group.
	const QModelIndex owner = attributesOwner(src);
	if(owner.isValid()) {
		src = owner;
	}
	const NodeKind kind = m_model->kindAt(src);
	QObject *node = m_model->objectAt(src);

	const QString key = panelKey(src);
	NodePanel *panel = m_panelCache.value(key);
	if(!panel) {
		panel = createNodePanel(kind == NodeKind::Group ? nullptr : node, kind, src.data().toString(),
					m_model->pathOf(src), m_model->childObjects(src), m_panels);
		connect(panel, &NodePanel::pathSelected, this, &DCDebuggerTool::selectNode);
		m_panels->addWidget(panel);
		m_panelCache.insert(key, panel);
	}
	if(owner.isValid()) {
		panel->showAttributesPage();
	}
	m_panels->setCurrentWidget(panel);
}

void DCDebuggerTool::onClicked(const QModelIndex &proxyIndex)
{
	// A click on a group row (not on its branch arrow) collapses / expands it.
	const QModelIndex idx = proxyIndex.siblingAtColumn(ComponentTreeModel::NameColumn);
	if(!m_model->isGroup(m_proxy->mapToSource(idx))) {
		return;
	}
	const QPoint pos = m_tree->viewport()->mapFromGlobal(QCursor::pos());
	if(!m_tree->visualRect(proxyIndex).contains(pos)) {
		return;
	}
	m_tree->setExpanded(idx, !m_tree->isExpanded(idx));
}

void DCDebuggerTool::onExpanded(const QModelIndex &proxyIndex)
{
	// Attribute values are read (as the read policy allows) when their group is opened.
	const QModelIndex src = m_proxy->mapToSource(proxyIndex);
	if(!m_bulkExpand && m_model->isGroup(src)) {
		readAttributes(m_model->childObjects(src));
	}
}

void DCDebuggerTool::readAttributes(const QList<QObject *> &objects)
{
	for(QObject *obj : objects) {
		auto *attr = qobject_cast<component::Attribute *>(obj);
		if(ReadPolicy::takeAutoRead(attr)) {
			attr->readCapability()->readAsync();
		}
	}
}

void DCDebuggerTool::onFilterChanged(const QString &text)
{
	// Bulk expansion must not read every attribute of the tree.
	m_bulkExpand = true;
	m_proxy->setFilterFixedString(text);
	if(text.isEmpty()) {
		m_tree->collapseAll();
		expandDefault();
	} else {
		m_tree->expandAll();
	}
	m_bulkExpand = false;
}

void DCDebuggerTool::selectOrigin(const QString &origin, const QString &backendId, quintptr object)
{
	// Following a log row only navigates: expanding the tree, building or later showing the panel
	// reads nothing, and the Trace tab stays current.
	ReadPolicy::Suppress passive;
	selectIndex(m_model->indexOfOrigin(origin, backendId, object));
	if(auto *panel = qobject_cast<NodePanel *>(m_panels->currentWidget()); panel && !panel->isVisible()) {
		panel->setNextShowPassive(true);
	}
}

void DCDebuggerTool::selectNode(QObject *node) { selectIndex(m_model->indexOf(node)); }

void DCDebuggerTool::selectIndex(const QModelIndex &src)
{
	if(!src.isValid()) {
		return;
	}
	QModelIndex idx = m_proxy->mapFromSource(src);
	if(!idx.isValid()) {
		// Filtered out: drop the filter so the node is reachable.
		m_search->getLineEdit()->clear();
		idx = m_proxy->mapFromSource(src);
	}
	m_tree->scrollTo(idx);
	m_tree->setCurrentIndex(idx);
}

#include "moc_dcdebuggertool.cpp"
