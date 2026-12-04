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

#include "triggerview.h"

#include "nodepanel.h"
#include "readpolicy.h"
#include "streamutils.h"

#include <QComboBox>
#include <QLabel>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <component/context.h>
#include <component/trigger.h>
#include <menucombo.h>
#include <menusectionwidget.h>
#include <qcoro/qcorotask.h>
#include <style.h>

using namespace scopy;
using namespace scopy::dcdebugger;
using namespace scopy::component;

TriggerView::TriggerView(Triggerable *triggerable, QWidget *parent)
	: QWidget(parent)
	, m_triggerable(triggerable)
{
	auto *viewLay = new QVBoxLayout(this);
	viewLay->setContentsMargins(0, 0, 0, 0);

	QWidget *wrapper = new QWidget(parent);
	auto *lay = new QVBoxLayout(wrapper);
	lay->setContentsMargins(0, 0, 0, 0);
	lay->setSpacing(10);
	wrapper->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

	MenuSectionCollapseWidget *section = makeSection("Trigger", this);
	section->setObjectName("triggerSection");
	QVBoxLayout *content = section->contentLayout();
	content->setSpacing(8);
	m_source = new MenuCombo("Source", section);
	m_source->setObjectName("triggerSource");
	m_source->setToolTip("The trigger the device's acquisition is gated by; None: not triggered");
	content->addWidget(m_source);
	m_status = new QLabel(section);
	m_status->setObjectName("triggerStatus");
	m_status->setWordWrap(true);
	content->addWidget(m_status);
	lay->addWidget(section);
	lay->addStretch();

	viewLay->addWidget(wrapper);

	// activated: only the user's picks, not the refreshes.
	connect(m_source->combo(), qOverload<int>(&QComboBox::activated), this, &TriggerView::assign);
	if(m_triggerable) {
		connect(m_triggerable, &Triggerable::assignedTriggerChanged, this, &TriggerView::populate);
		connect(m_triggerable, &QObject::destroyed, this, &TriggerView::populate, Qt::QueuedConnection);
	}
	// The read itself comes with the panel being shown (selected -> refresh).
	populate();
}

Triggerable *TriggerView::triggerableOf(QObject *node)
{
	return node ? node->findChild<Triggerable *>(QString(), Qt::FindDirectChildrenOnly) : nullptr;
}

QList<Trigger *> TriggerView::sourcesFor(Triggerable *triggerable)
{
	if(!triggerable) {
		return {};
	}
	QObject *root = contextOf(triggerable);
	if(!root) { // no context (e.g. a bare tree): the top of the tree
		root = triggerable;
		while(root->parent()) {
			root = root->parent();
		}
	}
	return root->findChildren<Trigger *>();
}

void TriggerView::refresh()
{
	populate();
	if(!m_triggerable || ReadPolicy::suppressed()) {
		return;
	}
	// Queued behind the device's other commands; the answer comes back via assignedTriggerChanged.
	QCoro::connect(m_triggerable->readTriggerAsync(), this, [this](const CommandResponse<QString> &r) {
		if(!r) {
			m_source->setEnabled(true); // still assignable
			setStatus("Trigger: " + r.error().errorString(), true);
		}
	});
}

void TriggerView::populate()
{
	QComboBox *combo = m_source->combo();
	QSignalBlocker blocker(combo);
	combo->clear();
	if(!m_triggerable) {
		m_source->setEnabled(false);
		setStatus("The device is no longer available", true);
		return;
	}
	combo->addItem(NONE, QVariant::fromValue<QObject *>(nullptr));
	const QString assigned = m_triggerable->assignedTriggerName();
	bool found = assigned.isEmpty();
	for(Trigger *t : sourcesFor(m_triggerable)) {
		combo->addItem(t->name(), QVariant::fromValue<QObject *>(t));
		if(!assigned.isEmpty() && t->name() == assigned) {
			combo->setCurrentIndex(combo->count() - 1);
			found = true;
		}
	}
	if(!found) { // assigned to a source this context does not list
		combo->addItem(assigned, QVariant::fromValue<QObject *>(nullptr));
		combo->setCurrentIndex(combo->count() - 1);
	}
	if(!m_triggerable->isAssignmentKnown()) {
		m_source->setEnabled(false);
		setStatus(QStringLiteral("Reading the trigger..."));
		return;
	}
	m_source->setEnabled(true);
	setStatus(assigned.isEmpty() ? QStringLiteral("Not triggered") : QStringLiteral("Triggered by ") + assigned);
}

void TriggerView::assign(int index)
{
	if(!m_triggerable) {
		return;
	}
	auto *trigger = qobject_cast<Trigger *>(m_source->combo()->itemData(index).value<QObject *>());
	const bool none = index == 0;
	if(!none && !trigger) {
		return; // the unlisted assigned source: nothing to change
	}
	m_source->setEnabled(false);
	auto task = none ? m_triggerable->clearTriggerAsync() : m_triggerable->setTriggerAsync(trigger);
	QCoro::connect(std::move(task), this, [this](const CommandResponse<void> &r) {
		populate(); // back to what is assigned (a success updated it already)
		if(!r) {
			setStatus("Trigger: " + r.error().errorString(), true);
		}
	});
}

void TriggerView::setStatus(const QString &text, bool error)
{
	m_status->setText(text);
	Style::setStyle(m_status, style::properties::label::warning, error);
	Style::setStyle(m_status, style::properties::label::subtle, !error);
}

#include "moc_triggerview.cpp"
