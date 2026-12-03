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
#include "trigger/triggerview.h"

#include <QComboBox>
#include <QLabel>
#include <QtTest>

#include <component/trigger.h>
#include <menucombo.h>
#include <qcoro/qcorotask.h>

using namespace scopy;
using namespace scopy::component;
using namespace scopy::dcdebugger;

namespace {
class FakeTrigger : public Trigger
{
public:
	FakeTrigger(const QString &name, QObject *parent)
		: Trigger(parent)
		, m_name(name)
	{}
	QString name() const override { return m_name; }

private:
	QString m_name;
};

// Accepts any source but "bad".
class FakeTriggerable : public Triggerable
{
public:
	explicit FakeTriggerable(QObject *parent)
		: Triggerable(parent)
	{
		setAssignedTrigger(QString()); // known from the start: none
	}
	// The device's assignment (m_assigned) becomes the known one.
	QCoro::Task<CommandResponse<QString>> readTriggerAsync() override
	{
		setAssignedTrigger(m_assigned);
		co_return CommandResponse<QString>(QUuid(), m_assigned);
	}
	QCoro::Task<CommandResponse<void>> setTriggerAsync(Trigger *source) override
	{
		if(source && source->name() == QLatin1String("bad")) {
			co_return CommandResponse<void>(QUuid(), Unexpected<Error>{Error{-EINVAL, "rejected"}});
		}
		m_assigned = source ? source->name() : QString();
		setAssignedTrigger(m_assigned);
		calls++;
		Q_EMIT triggerSucceeded();
		co_return CommandResponse<void>(QUuid());
	}
	QCoro::Task<CommandResponse<void>> clearTriggerAsync() override { return setTriggerAsync(nullptr); }

	QString m_assigned;
	int calls = 0;
};
} // namespace

class TST_TriggerView : public QObject
{
	Q_OBJECT
private Q_SLOTS:
	void init();
	void cleanup();
	void listsNoneAndTheSources();
	void showsTheAssignedTrigger();
	void pickAssignsAndNoneClears();
	void failedAssignmentGoesBack();
	void followsOtherAssignments();
	void registeredForTriggerableDevices();

private:
	QComboBox *combo() const { return m_view->findChild<MenuCombo *>("triggerSource")->combo(); }
	void pick(const QString &text)
	{
		const int i = combo()->findText(text);
		QVERIFY(i >= 0);
		combo()->setCurrentIndex(i);
		Q_EMIT combo()->activated(i);
	}

	QObject *m_root = nullptr;
	QObject *m_device = nullptr;
	FakeTriggerable *m_triggerable = nullptr;
	TriggerView *m_view = nullptr;
};

void TST_TriggerView::init()
{
	m_root = new QObject;
	m_device = new QObject(m_root);
	m_triggerable = new FakeTriggerable(m_device);
	auto *other = new QObject(m_root);
	new FakeTrigger("trigger0", other);
	new FakeTrigger("trigger1", other);
	new FakeTrigger("bad", other);
	m_view = new TriggerView(m_triggerable);
}

void TST_TriggerView::cleanup()
{
	delete m_view;
	delete m_root;
}

void TST_TriggerView::listsNoneAndTheSources()
{
	QCOMPARE(TriggerView::triggerableOf(m_device), m_triggerable);
	QVERIFY(!TriggerView::triggerableOf(m_root)); // only a direct child
	QCOMPARE(combo()->count(), 4);
	QCOMPARE(combo()->itemText(0), QString(TriggerView::NONE));
	QCOMPARE(combo()->itemText(1), QStringLiteral("trigger0"));
	QCOMPARE(combo()->currentIndex(), 0);
	QCOMPARE(m_view->findChild<QLabel *>("triggerStatus")->text(), QStringLiteral("Not triggered"));
}

void TST_TriggerView::showsTheAssignedTrigger()
{
	m_triggerable->m_assigned = "trigger1";
	m_view->refresh();
	QCOMPARE(combo()->currentText(), QStringLiteral("trigger1"));
	QCOMPARE(m_view->findChild<QLabel *>("triggerStatus")->text(), QStringLiteral("Triggered by trigger1"));
}

void TST_TriggerView::pickAssignsAndNoneClears()
{
	pick("trigger0");
	QTRY_COMPARE(m_triggerable->m_assigned, QStringLiteral("trigger0"));
	QTRY_COMPARE(combo()->currentText(), QStringLiteral("trigger0"));
	pick(TriggerView::NONE);
	QTRY_VERIFY(!m_triggerable->hasTrigger());
	QTRY_COMPARE(combo()->currentIndex(), 0);
	QCOMPARE(m_triggerable->calls, 2);
}

void TST_TriggerView::failedAssignmentGoesBack()
{
	pick("bad");
	auto *status = m_view->findChild<QLabel *>("triggerStatus");
	QTRY_VERIFY(status->text().contains("rejected"));
	QCOMPARE(combo()->currentIndex(), 0); // still None
	QVERIFY(m_view->findChild<MenuCombo *>("triggerSource")->isEnabled());
}

void TST_TriggerView::followsOtherAssignments()
{
	m_triggerable->setTriggerAsync(m_root->findChildren<Trigger *>().at(1));
	QTRY_COMPARE(combo()->currentText(), QStringLiteral("trigger1"));
}

void TST_TriggerView::registeredForTriggerableDevices()
{
	NodeViewFactory *f = NodeViewRegistry::instance()->factory("trigger");
	QVERIFY(f);
	QCOMPARE(f->title(), QStringLiteral("Trigger"));
	QVERIFY(f->supports(m_device, NodeKind::Device));
	QVERIFY(!f->supports(m_device, NodeKind::Context));
	QVERIFY(!f->supports(m_root, NodeKind::Device));
	// Low priority: after the other views of a device, before the Info page.
	const QList<NodeViewFactory *> all = NodeViewRegistry::instance()->factories();
	QCOMPARE(all.at(all.size() - 2)->id(), QStringLiteral("trigger"));
}

QTEST_MAIN(TST_TriggerView)
#include "tst_triggerview.moc"
