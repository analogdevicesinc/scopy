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

#include "nodepanel.h"

#include "readpolicy.h"

#include "acquisition/streamacquisition.h"
#include "attributessection.h"
#include "nodeviews.h"
#include "generation/streamgeneration.h"
#include "splitterpane.h"

#include <QHBoxLayout>

#include <algorithm>
#include <QHeaderView>
#include <QLabel>
#include <QMetaProperty>
#include <QSet>
#include <QSignalBlocker>
#include <QScrollArea>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <scopy-core_config.h>

#include <component/attribute.h>
#include <component/channel.h>
#include <component/connection.h>
#include <component/context.h>
#include <component/device.h>
#include <component/stream.h>
#include <gui/docking/dockablearea.h>
#include <gui/docking/dockwrapper.h>
#include <gui/nodeviewregistry.h>
#ifdef USE_KDDOCKWIDGETS
#include <kddockwidgets/core/DockWidget.h>
#endif
#include <menusectionwidget.h>
#include <pluginbase/preferences.h>
#include <style.h>
#include <widgets/animatedrefreshbtn.h>

using namespace scopy;
using namespace scopy::dcdebugger;

QTableWidget *scopy::dcdebugger::makeTable(const QStringList &headers, QWidget *parent)
{
	auto *t = new QTableWidget(parent);
	t->setColumnCount(headers.size());
	t->setHorizontalHeaderLabels(headers);
	t->horizontalHeader()->setStretchLastSection(true);
	t->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
	t->verticalHeader()->setVisible(false);
	t->setEditTriggers(QAbstractItemView::NoEditTriggers);
	t->setSelectionBehavior(QAbstractItemView::SelectRows);
	t->setSelectionMode(QAbstractItemView::SingleSelection);
	t->setWordWrap(false);
	Style::setStyle(t, style::properties::widget::tableViewWidget);
	return t;
}

namespace {

void setRow(QTableWidget *t, int row, const QStringList &cells)
{
	for(int c = 0; c < cells.size(); c++) {
		auto *item = new QTableWidgetItem(cells[c]);
		item->setToolTip(cells[c]);
		t->setItem(row, c, item);
	}
}

// Grows the table to its rows so the panel scrolls, not the table.
void fitHeight(QTableWidget *t)
{
	int h = t->horizontalHeader()->height() + 2 * t->frameWidth();
	for(int r = 0; r < t->rowCount(); ++r) {
		h += t->rowHeight(r);
	}
	t->setFixedHeight(h);
}

} // namespace

MenuSectionCollapseWidget *scopy::dcdebugger::makeSection(const QString &title, QWidget *parent, bool collapsed)
{
	auto *section = new MenuSectionCollapseWidget(title, MenuCollapseSection::MHCW_ARROW,
						      MenuCollapseSection::MHW_BASEWIDGET, parent);
	section->contentLayout()->setSpacing(6);
	Style::setStyle(section, style::properties::widget::border_interactive);
	section->setCollapsed(collapsed);
	return section;
}

QString scopy::dcdebugger::variantToString(const QVariant &v)
{
	if(!v.isValid()) {
		return {};
	}
	const QMetaType t = v.metaType();
	if(t == QMetaType::fromType<QStringList>()) {
		return v.toStringList().join(", ");
	}
	if(t == QMetaType::fromType<QList<double>>()) {
		QStringList out;
		for(double d : v.value<QList<double>>()) {
			out.append(QString::number(d));
		}
		return "[" + out.join(", ") + "]";
	}
	if(t == QMetaType::fromType<QList<int>>()) {
		QStringList out;
		for(int i : v.value<QList<int>>()) {
			out.append(QString::number(i));
		}
		return "[" + out.join(", ") + "]";
	}
	if(t == QMetaType::fromType<QVariantMap>()) {
		QStringList out;
		const QVariantMap m = v.toMap();
		for(auto it = m.cbegin(); it != m.cend(); ++it) {
			out.append(it.key() + "=" + variantToString(it.value()));
		}
		return out.join("; ");
	}
	if(t == QMetaType::fromType<bool>()) {
		return v.toBool() ? "true" : "false";
	}
	if(v.canConvert<QString>()) {
		return v.toString();
	}
	return QStringLiteral("<%1>").arg(QString::fromLatin1(t.name()));
}

NodePanel::NodePanel(QObject *node, NodeKind kind, const QString &title, const QList<PathTitle::Segment> &path,
		     const QList<QObject *> &childNodes, QWidget *parent)
	: QWidget(parent)
	, m_node(node)
	, m_kind(kind)
	, m_title(title)
	, m_viewHost(new NodeViewHost(node, childNodes, this))
	, m_viewBuilder(new QTimer(this))
{
	connect(this, &NodePanel::refreshRequested, m_viewHost, &NodeViewHost::refreshRequested);
	connect(this, &NodePanel::selected, m_viewHost, &NodeViewHost::selected);
	m_viewBuilder->setInterval(0);
	connect(m_viewBuilder, &QTimer::timeout, this, [this]() {
		buildNextView();
		if(m_pendingViews.isEmpty()) {
			onViewsBuilt();
		}
	});
	QStringList names;
	for(const PathTitle::Segment &s : path) {
		names.append(s.first);
	}
	m_path = names.isEmpty() ? title : names.join(QLatin1Char('/'));

	m_layout = new QVBoxLayout(this);
	m_layout->setContentsMargins(0, 0, 0, 0);
	m_layout->setSpacing(6);
	QVBoxLayout *lay = m_layout;

	// Header: [path ... refresh] on the first row, the title and info below.
	auto *header = new QWidget(this);
	auto *headerLay = new QVBoxLayout(header);
	headerLay->setContentsMargins(0, 0, 0, 0);
	headerLay->setSpacing(2);
	auto *pathRow = new QWidget(header);
	pathRow->setObjectName("nodePanelPathRow");
	auto *pathLay = new QHBoxLayout(pathRow);
	pathLay->setContentsMargins(0, 0, 0, 0);
	pathLay->setSpacing(6);
	QString titleName = ComponentNode::kindName(kind) + ": " + title;
	auto *titleLabel = new QLabel(titleName, header);
	Style::setStyle(titleLabel, style::properties::label::menuBig);
	auto *pathTitle = new PathTitle(path, pathRow);
	connect(pathTitle, &PathTitle::pathSelected, this, &NodePanel::pathSelected);
	pathLay->addWidget(pathTitle, 1, Qt::AlignVCenter);

	// As tall as the path buttons, on their line.
	auto *refreshBtn = new AnimatedRefreshBtn(true, pathRow);
	refreshBtn->setToolTip("Refresh");
	const int h = PathTitle::buttonHeight();
	refreshBtn->setFixedHeight(h);
	refreshBtn->setIconSize(QSize(h - 6, h - 6));
	pathLay->addWidget(refreshBtn, 0, Qt::AlignVCenter);
	connect(refreshBtn, &QPushButton::clicked, this, &NodePanel::refresh);

	headerLay->addWidget(pathRow);
	headerLay->addWidget(titleLabel);
	// headerLay->addWidget(infoLabel);
	lay->addWidget(header);

	// The views and pages: KDDockWidgets when available and preferred (their own area: they only
	// dock with each other), else the classic tabs.
	DockableAreaInterface *area = createDockableArea(this);
	if(dynamic_cast<classic::DockableArea *>(area)) {
		delete area->asWidget();
		m_tabs = new QTabWidget(this);
		m_layout->addWidget(m_tabs, 1);
	} else {
		m_area = area;
		m_layout->addWidget(m_area->asWidget(), 1);
	}
}

QList<QObject *> NodePanel::childNodes() const { return m_viewHost->childNodes(); }

int NodePanel::tabOf(const QString &objectName) const
{
	for(int i = 0; i < m_pages.size(); ++i) {
		if(m_pages[i]->objectName() == objectName) {
			return i;
		}
	}
	return -1;
}

void NodePanel::showFirstPage()
{
	if(m_tabs) {
		m_tabs->setCurrentIndex(0);
		return;
	}
#ifdef USE_KDDOCKWIDGETS
	if(auto *dock = m_docks.isEmpty() ? nullptr
					  : dynamic_cast<KDDockWidgets::QtWidgets::DockWidget *>(m_docks.first())) {
		dock->setAsCurrentTab();
	}
#endif
}

void NodePanel::showAttributesPage()
{
	// Not built yet: build up to it (the views before it keep their order).
	const bool pending = !m_pendingViews.isEmpty();
	while(tabOf(QStringLiteral("nodePanelAttributes")) < 0 && buildNextView()) {
	}
	if(pending && m_pendingViews.isEmpty()) {
		onViewsBuilt();
	}
	const int i = tabOf(QStringLiteral("nodePanelAttributes"));
	if(i < 0) {
		return;
	}
	if(m_tabs) {
		m_tabs->setCurrentIndex(i);
		return;
	}
#ifdef USE_KDDOCKWIDGETS
	if(auto *dock = dynamic_cast<KDDockWidgets::QtWidgets::DockWidget *>(m_docks.value(i))) {
		dock->setAsCurrentTab();
		dock->raise();
	}
#endif
}

NodePanel::~NodePanel()
{
	// A floating dock is a window of its own, not a child of the panel: it would outlive it.
	for(DockWrapperInterface *dock : std::as_const(m_docks)) {
		delete dynamic_cast<QWidget *>(dock);
	}
}

void NodePanel::setMainView(const QString &title, QWidget *view)
{
	// No minimum of its own: a large view (plots, menus) scrolls inside its tab instead of
	// growing the panel, which would scroll even on the attributes tab. A scroll area (the
	// "Attributes" / "Info" pages) scrolls already.
	QWidget *page = qobject_cast<QScrollArea *>(view) ? view : new SplitterPane(view, this);
	m_pages.append(page);
	if(m_area) {
		addDock(title, page);
	} else {
		m_tabs->addTab(page, title);
	}
	m_viewTitles.append(title);
	showFirstPage();
}

void NodePanel::deferViews(const QList<NodeViewFactory *> &factories)
{
	for(NodeViewFactory *factory : factories) {
		m_pendingViews.append(factory->id());
	}
	if(isVisible() && !m_pendingViews.isEmpty()) {
		m_viewBuilder->start();
	}
}

bool NodePanel::buildNextView()
{
	if(m_pendingViews.isEmpty()) {
		return false;
	}
	const QString id = m_pendingViews.takeFirst();
	if(!m_node && m_kind != NodeKind::Group) { // the node is gone: nothing more to show
		m_pendingViews.clear();
		return true;
	}
	NodeViewFactory *factory = nodeViewRegistry()->factory(id);
	QWidget *view = factory ? factory->create(m_viewHost) : nullptr;
	if(!view) {
		return true;
	}
	// The user may be on another tab already: it stays current.
	int currentTab = m_tabs ? m_tabs->currentIndex() : -1;
	QList<DockWrapperInterface *> currentDocks;
#ifdef USE_KDDOCKWIDGETS
	for(DockWrapperInterface *d : std::as_const(m_docks)) {
		auto *dock = dynamic_cast<KDDockWidgets::QtWidgets::DockWidget *>(d);
		if(dock && dock->dockWidget()->isCurrentTab()) {
			currentDocks.append(d);
		}
	}
#endif
	setMainView(factory->title(), view);
	if(m_tabs && currentTab >= 0) {
		m_tabs->setCurrentIndex(currentTab);
	}
#ifdef USE_KDDOCKWIDGETS
	for(DockWrapperInterface *d : std::as_const(currentDocks)) {
		dynamic_cast<KDDockWidgets::QtWidgets::DockWidget *>(d)->setAsCurrentTab();
	}
#endif
	return true;
}

void NodePanel::onViewsBuilt()
{
	m_viewBuilder->stop();
	if(std::exchange(m_selectWhenBuilt, false)) {
		emitSelected();
	}
	if(isLoaded()) {
		Q_EMIT loaded();
	}
}

DockWrapperInterface *NodePanel::addDock(const QString &title, QWidget *widget)
{
	DockWrapperInterface *dock = createDockWrapper(title);
	dock->setTitle(title);
	dock->setInnerWidget(widget);
	if(m_docks.isEmpty()) {
		m_area->addDockWrapper(dock, DockableAreaInterface::Direction_RIGHT);
		m_docks.append(dock);
		return dock;
	}
	m_docks.append(dock);
#ifdef USE_KDDOCKWIDGETS
	// Tabbed with the first one, like the classic tabs.
	auto *first = dynamic_cast<KDDockWidgets::QtWidgets::DockWidget *>(m_docks.first());
	auto *added = dynamic_cast<KDDockWidgets::QtWidgets::DockWidget *>(dock);
	if(first && added) {
		added->setAffinities(first->affinities());
		// Parentless until tabbed, it reports itself floating meanwhile and DockWrapper would
		// open it as a floating window: a flash on screen.
		const QSignalBlocker blocker(added);
		first->addDockWidgetAsTab(added);
		return dock;
	}
#endif
	m_area->addDockWrapper(dock, DockableAreaInterface::Direction_RIGHT);
	return dock;
}

void NodePanel::shutdown()
{
	// Floating docks are not children of the panel: look in them too.
	QList<QWidget *> roots{this};
	for(DockWrapperInterface *dock : std::as_const(m_docks)) {
		if(auto *w = dynamic_cast<QWidget *>(dock)) {
			roots.append(w);
		}
	}
	QSet<StreamAcquisition *> acquisitions;
	QSet<StreamGeneration *> generations;
	for(QWidget *root : std::as_const(roots)) {
		for(StreamAcquisition *acq : root->findChildren<StreamAcquisition *>()) {
			acquisitions.insert(acq);
		}
		for(StreamGeneration *gen : root->findChildren<StreamGeneration *>()) {
			generations.insert(gen);
		}
	}
	for(StreamAcquisition *acq : std::as_const(acquisitions)) {
		acq->shutdown();
	}
	for(StreamGeneration *gen : std::as_const(generations)) {
		gen->shutdown();
	}
}

void NodePanel::refresh() { Q_EMIT refreshRequested(); }

bool NodePanel::isLoaded() const
{
	if(!m_pendingViews.isEmpty()) {
		return false;
	}
	const QList<AttributesSection *> sections = findChildren<AttributesSection *>();
	return std::all_of(sections.cbegin(), sections.cend(),
			   [](const AttributesSection *s) { return s->isLoaded(); });
}

void NodePanel::finishLoading()
{
	if(!m_pendingViews.isEmpty()) {
		while(buildNextView()) {
		}
		onViewsBuilt();
	}
	for(AttributesSection *s : findChildren<AttributesSection *>()) {
		s->finishLoading();
	}
}

bool NodePanel::eventFilter(QObject *watched, QEvent *event)
{
	if(event->type() == QEvent::Show && watched->objectName() == QLatin1String("nodePanelInfo")) {
		Q_EMIT infoShown();
	}
	return QWidget::eventFilter(watched, event);
}

void NodePanel::showEvent(QShowEvent *event)
{
	QWidget::showEvent(event);
	// Views still to come connect to `selected` when built: it waits for them.
	if(!m_pendingViews.isEmpty()) {
		m_selectWhenBuilt = true;
		// Shown while reads are off (e.g. a log row navigating): so is the later `selected`.
		m_nextShowPassive = m_nextShowPassive || ReadPolicy::suppressed();
		m_viewBuilder->start();
		return;
	}
	emitSelected();
}

void NodePanel::hideEvent(QHideEvent *event)
{
	QWidget::hideEvent(event);
	m_viewBuilder->stop();
	m_selectWhenBuilt = false;
}

void NodePanel::emitSelected()
{
	if(m_nextShowPassive) {
		m_nextShowPassive = false;
		ReadPolicy::Suppress passive;
		Q_EMIT selected();
		return;
	}
	Q_EMIT selected();
}

namespace {
template <typename T>
int countOf(const QObject *node)
{
	return int(node->findChildren<T *>(QString(), Qt::FindDirectChildrenOnly).size());
}

QString yesNo(bool b) { return b ? QStringLiteral("yes") : QStringLiteral("no"); }
} // namespace

GeneralInfoSection::GeneralInfoSection(QObject *node, NodeKind kind, QWidget *parent)
	: QWidget(parent)
	, m_node(node)
	, m_kind(kind)
{
	build();
}

GeneralInfoSection::GeneralInfoSection(const QString &group, int members, QWidget *parent)
	: QWidget(parent)
	, m_kind(NodeKind::Group)
	, m_group(group)
	, m_members(members)
{
	build();
}

void GeneralInfoSection::build()
{
	auto *lay = new QVBoxLayout(this);
	lay->setContentsMargins(0, 0, 0, 0);
	auto *section = makeSection("General info", this);
	section->setObjectName("generalInfoSection");
	m_table = makeTable({"Property", "Value"}, section);
	section->contentLayout()->addWidget(m_table);
	lay->addWidget(section);
	refresh();
}

QList<QStringList> GeneralInfoSection::rowsOf(QObject *node, NodeKind kind)
{
	using namespace component;
	QList<QStringList> rows;
	if(!node) {
		return rows;
	}
	// "Component" says nothing for a leaf without a generic base: its class does.
	rows.append({"Type", kind == NodeKind::Other ? ComponentNode::className(node) : ComponentNode::kindName(kind)});
	auto add = [&rows](const QString &label, const QString &value) {
		if(!value.isEmpty()) {
			rows.append({label, value});
		}
	};
	auto addCount = [&rows](const QString &label, int n) {
		if(n > 0) {
			rows.append({label, QString::number(n)});
		}
	};
	switch(kind) {
	case NodeKind::Connection: {
		auto *conn = qobject_cast<Connection *>(node);
		if(!conn) {
			break;
		}
		add("URI", conn->uri());
		add("Connection", conn->kind());
		addCount("Views", int(conn->contexts().size()));
		break;
	}
	case NodeKind::Context: {
		auto *ctx = qobject_cast<Context *>(node);
		if(!ctx) {
			break;
		}
		add("Backend", ctx->backend());
		add("Name", ctx->name());
		add("URI", ctx->uri());
		add("Description", ctx->description());
		addCount("Devices", countOf<Device>(ctx));
		addCount("Attributes", countOf<Attribute>(ctx));
		break;
	}
	case NodeKind::Device: {
		auto *dev = qobject_cast<Device *>(node);
		if(!dev) {
			break;
		}
		add("Name", dev->name());
		add("Label", dev->label());
		add("ID", dev->id());
		int inputs = 0;
		int outputs = 0;
		for(Channel *ch : dev->findChildren<Channel *>(QString(), Qt::FindDirectChildrenOnly)) {
			++(ch->isOutput() ? outputs : inputs);
		}
		if(inputs + outputs > 0) {
			add("Channels",
			    QStringLiteral("%1 (%2 input, %3 output)").arg(inputs + outputs).arg(inputs).arg(outputs));
		}
		addCount("Attributes", countOf<Attribute>(dev));
		addCount("Streams", countOf<Stream>(dev));
		break;
	}
	case NodeKind::Channel: {
		auto *ch = qobject_cast<Channel *>(node);
		if(!ch) {
			break;
		}
		add("ID", ch->id());
		add("Name", ch->name());
		add("Label", ch->label());
		const Attribute *dir = ComponentNode::directionAttribute(ch);
		add("Direction",
		    dir ? (dir->cachedValue().isEmpty() ? QStringLiteral("bidirectional")
							: dir->cachedValue() + QStringLiteral(" (bidirectional)"))
			: (ch->isOutput() ? QStringLiteral("output") : QStringLiteral("input")));
		add("Streamable",
		    ch->isStreamable() ? QStringLiteral("yes (index %1)").arg(ch->streamIndex())
				       : QStringLiteral("no"));
		addCount("Attributes", countOf<Attribute>(ch));
		break;
	}
	case NodeKind::Attribute: {
		auto *attr = qobject_cast<Attribute *>(node);
		if(!attr) {
			break;
		}
		add("Name", attr->name());
		add("Value", attr->cachedValue().isEmpty() ? QStringLiteral("(not read yet)") : attr->cachedValue());
		add("Unit", attr->unit());
		add("Access", attr->isWritable() ? QStringLiteral("read / write") : QStringLiteral("read only"));
		if(attr->hasRange()) {
			add("Range", variantToString(QVariant::fromValue(attr->range())));
		}
		if(attr->hasOptions()) {
			add("Options", attr->options().join(", "));
		}
		break;
	}
	case NodeKind::InputStream:
	case NodeKind::OutputStream: {
		auto *stream = qobject_cast<Stream *>(node);
		if(!stream) {
			break;
		}
		add("Buffer", QString::number(stream->bufferIndex()));
		add("State", stream->isOpen() ? QStringLiteral("open") : QStringLiteral("closed"));
		addCount("Channels", int(stream->channels().size()));
		QStringList on;
		for(int idx : stream->enabledChannels()) {
			const Channel *ch = stream->channelAt(idx);
			on.append(ch ? ch->id() : QString::number(idx));
		}
		add("Enabled", on.join(", "));
		if(stream->samplesCount() > 0) {
			add("Samples", QString::number(stream->samplesCount()));
		}
		break;
	}
	default:
		add("Name", ComponentNode::name(node, kind));
		add("Value", ComponentNode::value(node, kind));
		break;
	}
	return rows;
}

void GeneralInfoSection::refresh()
{
	const QList<QStringList> rows = m_kind == NodeKind::Group
		? QList<QStringList>{{"Type", "Group"}, {"Name", m_group}, {"Members", QString::number(m_members)}}
		: rowsOf(m_node, m_kind);
	m_table->setRowCount(rows.size());
	for(int r = 0; r < rows.size(); ++r) {
		setRow(m_table, r, rows[r]);
	}
	fitHeight(m_table);
}

PropertiesSection::PropertiesSection(QObject *node, QWidget *parent)
	: QWidget(parent)
	, m_node(node)
{
	auto *lay = new QVBoxLayout(this);
	lay->setContentsMargins(0, 0, 0, 0);
	// For developers: what the metaobject says, the class included.
	auto *section = makeSection("Properties", this);
	section->setObjectName("propertiesSection");
	m_table = makeTable({"Property", "Value"}, section);
	section->contentLayout()->addWidget(m_table);
	lay->addWidget(section);
	refresh();
}

void PropertiesSection::refresh()
{
	if(!m_node) {
		m_table->setRowCount(0);
		return;
	}
	QList<QStringList> rows;
	rows.append({"class", QString::fromLatin1(m_node->metaObject()->className())});
	const QMetaObject *mo = m_node->metaObject();
	for(int i = QObject::staticMetaObject.propertyCount(); i < mo->propertyCount(); ++i) {
		const QMetaProperty p = mo->property(i);
		rows.append({QString::fromLatin1(p.name()), variantToString(p.read(m_node))});
	}
	for(const QByteArray &name : m_node->dynamicPropertyNames()) {
		rows.append({QString::fromLatin1(name), variantToString(m_node->property(name))});
	}
	m_table->setRowCount(rows.size());
	for(int r = 0; r < rows.size(); ++r) {
		setRow(m_table, r, rows[r]);
	}
	fitHeight(m_table);
}

ChildrenSection::ChildrenSection(const QString &title, const QList<QObject *> &children, QWidget *parent)
	: QWidget(parent)
{
	for(QObject *c : children) {
		m_children.append(c);
	}
	auto *lay = new QVBoxLayout(this);
	lay->setContentsMargins(0, 0, 0, 0);
	auto *section = makeSection(QStringLiteral("%1 (%2)").arg(title).arg(children.size()), this);
	section->setObjectName(title.toLower() + "Section");
	m_table = makeTable({"Name", "Value", "Info"}, section);
	section->contentLayout()->addWidget(m_table);
	lay->addWidget(section);
	refresh();
}

void ChildrenSection::refresh()
{
	if(m_children.isEmpty()) {
		m_table->setRowCount(1);
		setRow(m_table, 0, {"No members", {}, {}});
		fitHeight(m_table);
		return;
	}
	m_table->setRowCount(m_children.size());
	for(int r = 0; r < m_children.size(); ++r) {
		QObject *c = m_children[r];
		if(!c) {
			setRow(m_table, r, {"<destroyed>", {}, {}});
			continue;
		}
		const NodeKind kind = ComponentNode::kindOf(c);
		setRow(m_table, r,
		       {ComponentNode::name(c, kind), ComponentNode::value(c, kind), ComponentNode::info(c, kind)});
	}
	fitHeight(m_table);
}

namespace {
QList<component::Attribute *> attributesOf(const QList<QObject *> &objects)
{
	QList<component::Attribute *> out;
	for(QObject *o : objects) {
		if(auto *a = qobject_cast<component::Attribute *>(o)) {
			out.append(a);
		}
	}
	return out;
}

// A scrolled column of sections, the panel's "Attributes" / "Info" page.
QScrollArea *makePage(const QString &objectName, QWidget *parent)
{
	auto *page = new QScrollArea(parent);
	page->setObjectName(objectName);
	page->setWidgetResizable(true);
	page->setFrameShape(QFrame::NoFrame);
	auto *content = new QWidget(page);
	auto *lay = new QVBoxLayout(content);
	lay->setContentsMargins(0, 0, 0, 0);
	lay->setSpacing(10);
	lay->addStretch();
	page->setWidget(content);
	return page;
}

void addToPage(QScrollArea *page, QWidget *section)
{
	auto *lay = static_cast<QVBoxLayout *>(page->widget()->layout());
	lay->insertWidget(lay->count() - 1, section);
}

void addAttributes(QScrollArea *page, NodePanel *panel, const QString &title,
		   const QList<component::Attribute *> &attrs)
{
	auto *section = new AttributesSection(title, attrs, page);
	QObject::connect(panel, &NodePanel::refreshRequested, section, &AttributesSection::refresh);
	QObject::connect(panel, &NodePanel::selected, section, &AttributesSection::autoRefresh);
	QObject::connect(section, &AttributesSection::loaded, panel, [panel]() {
		if(panel->isLoaded()) {
			Q_EMIT panel->loaded();
		}
	});
	addToPage(page, section);
}

// Shown even when empty with `always` (the members); else only when there are some.
void addMembers(QScrollArea *page, NodePanel *panel, const QString &title, const QList<QObject *> &members,
		bool always = false)
{
	if(members.isEmpty() && !always) {
		return;
	}
	auto *section = new ChildrenSection(title, members, page);
	QObject::connect(panel, &NodePanel::refreshRequested, section, &ChildrenSection::refresh);
	QObject::connect(panel, &NodePanel::selected, section, &ChildrenSection::refresh);
	QObject::connect(panel, &NodePanel::infoShown, section, &ChildrenSection::refresh);
	addToPage(page, section);
}
} // namespace

QWidget *scopy::dcdebugger::createAttributesPage(QObject *node, NodeKind kind, NodePanel *panel)
{
	QList<component::Attribute *> attrs;
	QString title;
	if(kind == NodeKind::Group) {
		// A group of attributes is edited in place; any other group lists its members (Info).
		const QList<QObject *> children = panel->childNodes();
		attrs = attributesOf(children);
		if(attrs.size() != children.size()) {
			return nullptr;
		}
	} else if(auto *attr = qobject_cast<component::Attribute *>(node)) {
		attrs.append(attr);
		title = QStringLiteral("Attribute");
	} else if(node) {
		attrs = node->findChildren<component::Attribute *>(QString(), Qt::FindDirectChildrenOnly);
	}
	if(attrs.isEmpty()) {
		return nullptr;
	}
	if(title.isEmpty()) {
		title = QStringLiteral("Attributes (%1)").arg(attrs.size());
	}
	QScrollArea *page = makePage(QStringLiteral("nodePanelAttributes"), panel);
	addAttributes(page, panel, title, attrs);
	return page;
}

QWidget *scopy::dcdebugger::createInfoPage(QObject *node, NodeKind kind, NodePanel *panel)
{
	QScrollArea *page = makePage(QStringLiteral("nodePanelInfo"), panel);
	// Its sections refresh (from cached values) each time it is shown.
	page->installEventFilter(panel);
	const QList<QObject *> children = panel->childNodes();
	if(kind == NodeKind::Group) {
		addToPage(page, new GeneralInfoSection(panel->title(), int(children.size()), page));
		addMembers(page, panel, "Members", children, true);
		return page;
	}

	auto *info = new GeneralInfoSection(node, kind, page);
	QObject::connect(panel, &NodePanel::refreshRequested, info, &GeneralInfoSection::refresh);
	QObject::connect(panel, &NodePanel::selected, info, &GeneralInfoSection::refresh);
	QObject::connect(panel, &NodePanel::infoShown, info, &GeneralInfoSection::refresh);
	addToPage(page, info);
	QList<QObject *> members;
	for(QObject *c : children) {
		if(!qobject_cast<component::Attribute *>(c)) {
			members.append(c);
		}
	}
	addMembers(page, panel, "Members", members, true);
	addMembers(page, panel, "Capabilities", ComponentNode::capabilitiesOf(node));
#ifdef SCOPY_DEV_MODE
	auto *props = new PropertiesSection(node, page);
	QObject::connect(panel, &NodePanel::refreshRequested, props, &PropertiesSection::refresh);
	QObject::connect(panel, &NodePanel::selected, props, &PropertiesSection::refresh);
	QObject::connect(panel, &NodePanel::infoShown, props, &PropertiesSection::refresh);
	addToPage(page, props);
#endif
	return page;
}

NodePanel *scopy::dcdebugger::createNodePanel(QObject *node, NodeKind kind, const QString &title,
					      const QList<PathTitle::Segment> &path, const QList<QObject *> &children,
					      QWidget *parent, bool deferred)
{
	auto *panel = new NodePanel(node, kind, title, path, children, parent);
	// One tab per supporting factory, in registry order: the views, Attributes, Info.
	QList<NodeViewFactory *> factories = enabledViewsFor(node);
	while(!factories.isEmpty()) {
		NodeViewFactory *factory = factories.takeFirst();
		if(QWidget *view = factory->create(panel->viewHost())) {
			panel->setMainView(factory->title(), view);
			// The first tab now; the others once the panel is on screen.
			if(deferred) {
				break;
			}
		}
	}
	panel->deferViews(factories);
	return panel;
}

#include "moc_nodepanel.cpp"
