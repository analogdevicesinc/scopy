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

#include "nodepanel.h"
#include "readpolicy.h"

#include <QElapsedTimer>
#include <QLabel>
#include <QLineEdit>
#include <QTimer>
#include <QVBoxLayout>

#include <component/attribute.h>
#include <iiowidget.h>
#include <iiowidgetbuilder.h>
#include <datastrategy/datastrategyinterface.h>
#include <guistrategy/guistrategyinterface.h>
#include <menusectionwidget.h>
#include <mousewheelwidgetguard.h>
#include <style.h>

using namespace scopy;
using namespace scopy::dcdebugger;

namespace {
// Lists shorter than this get no filter box.
constexpr int FILTER_THRESHOLD = 8;
} // namespace

AttributesSection::AttributesSection(const QString &title, const QList<component::Attribute *> &attributes,
				     QWidget *parent)
	: QWidget(parent)
	, m_loader(new QTimer(this))
{
	auto *lay = new QVBoxLayout(this);
	lay->setContentsMargins(0, 0, 0, 0);
	m_section = makeSection(title, this);
	m_section->contentLayout()->setSpacing(Style::getDimension(json::global::unit_1));
	lay->addWidget(m_section);

	if(attributes.size() >= FILTER_THRESHOLD) {
		m_filter = new QLineEdit(m_section);
		m_filter->setObjectName("attributesFilter");
		m_filter->setPlaceholderText("Filter attributes");
		m_filter->setClearButtonEnabled(true);
		Style::setStyle(m_filter, style::properties::lineedit::menuLineEdit);
		m_section->contentLayout()->addWidget(m_filter);
		connect(m_filter, &QLineEdit::textChanged, this, &AttributesSection::applyFilter);
	}

	for(component::Attribute *attr : attributes) {
		m_pending.append(attr);
	}
	m_total = int(m_pending.size());
	if(!m_pending.isEmpty()) {
		m_loading = new QLabel(m_section);
		m_loading->setObjectName("attributesLoading");
		Style::setStyle(m_loading, style::properties::label::subtle);
		m_loading->setText(QStringLiteral("Loading 0/%1…").arg(m_total));
		m_section->contentLayout()->addWidget(m_loading);
	}

	// Scrolling the panel must not change combo / spin values under the cursor.
	m_guard = new MouseWheelWidgetGuard(this);
	m_guard->installEventRecursively(m_section);

	// Started when shown: a hidden tab builds nothing until it is opened.
	m_loader->setInterval(0);
	connect(m_loader, &QTimer::timeout, this, &AttributesSection::loadSlice);
}

void AttributesSection::showEvent(QShowEvent *event)
{
	QWidget::showEvent(event);
	if(!m_pending.isEmpty()) {
		m_loader->start();
	}
}

void AttributesSection::hideEvent(QHideEvent *event)
{
	QWidget::hideEvent(event);
	m_loader->stop();
}

void AttributesSection::loadSlice()
{
	QElapsedTimer t;
	t.start();
	while(!m_pending.isEmpty() && t.elapsed() < SliceMs) {
		build(m_pending.takeFirst());
	}
	if(m_pending.isEmpty()) {
		onLoaded();
		return;
	}
	m_loading->setText(QStringLiteral("Loading %1/%2…").arg(m_total - m_pending.size()).arg(m_total));
}

void AttributesSection::finishLoading()
{
	if(m_pending.isEmpty()) {
		return;
	}
	while(!m_pending.isEmpty()) {
		build(m_pending.takeFirst());
	}
	onLoaded();
}

void AttributesSection::onLoaded()
{
	m_loader->stop();
	delete m_loading;
	m_loading = nullptr;
	m_refreshPending = false;
	m_autoReadPending = false;
	Q_EMIT loaded();
}

void AttributesSection::build(component::Attribute *attr)
{
	if(!attr) {
		return; // destroyed while waiting
	}
	IIOWidget *w = IIOWidgetBuilder(m_section).attribute(attr).manualReadWrite(true).buildSingle();
	if(!w) {
		return;
	}
	w->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
	// Before the "Loading" line, which stays last.
	QVBoxLayout *lay = m_section->contentLayout();
	const int at = m_loading ? lay->indexOf(m_loading) : -1;
	lay->insertWidget(at < 0 ? lay->count() : at, w);
	m_guard->installEventRecursively(w);
	m_widgets.append({attr->name(), w});
	m_attributes.append(attr);
	if(m_filter && !m_filter->text().isEmpty()) {
		w->setVisible(attr->name().contains(m_filter->text(), Qt::CaseInsensitive));
	}
	// Nothing is read here: show what is cached.
	if(!attr->cachedValue().isEmpty()) {
		DataStrategyInterface *ds = w->getDataStrategy();
		w->getUiStrategy()->receiveData(ds->data(), ds->optionalData());
	}
	// What was asked before it existed.
	if(m_refreshPending || (m_autoReadPending && ReadPolicy::takeAutoRead(attr))) {
		w->readAsync();
	}
}

void AttributesSection::refresh()
{
	for(const auto &w : std::as_const(m_widgets)) {
		w.second->readAsync();
	}
	m_refreshPending = !m_pending.isEmpty();
}

void AttributesSection::autoRefresh()
{
	for(int i = 0; i < m_widgets.size(); ++i) {
		if(m_attributes[i] && ReadPolicy::takeAutoRead(m_attributes[i])) {
			m_widgets[i].second->readAsync();
		}
	}
	// A passive selection (e.g. from the log) reads nothing, not even later.
	m_autoReadPending = !m_pending.isEmpty() && !ReadPolicy::suppressed();
}

void AttributesSection::applyFilter(const QString &text)
{
	for(const auto &w : std::as_const(m_widgets)) {
		w.second->setVisible(text.isEmpty() || w.first.contains(text, Qt::CaseInsensitive));
	}
}

#include "moc_attributessection.cpp"
