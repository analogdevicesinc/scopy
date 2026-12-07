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

#include "fakestream.h"
#include "monitor/channelmonitorview.h"

#include <QComboBox>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QtTest>

#include <component/channel.h>
#include <component/device.h>

using namespace scopy;
using namespace scopy::component;
using namespace scopy::dcdebugger;
using namespace scopy::dcdebugger::test;

// Table-only monitor: every channel with a monitor attribute is polled on it, raw values.
class TST_ChannelMonitorView : public QObject
{
	Q_OBJECT
private Q_SLOTS:
	void init();
	void cleanup();
	void onlyMonitoredChannels();
	void pollsTheMonitorAttribute();
	void unreadableMonitorAttributeIsSkipped();
	void pollsRawWithoutScale();
	void periodDefaultsToOneSecond();
	void contextHasNoChannels();

private:
	QTableWidget *table() const { return m_view->findChild<QTableWidget *>("channelMonitorTable"); }

	Device *m_dev = nullptr;
	ChannelMonitorView *m_view = nullptr;
};

void TST_ChannelMonitorView::init()
{
	m_dev = new Device();
	m_dev->setName("adc");
	// What a builder would set: the attribute named `monitored` ("" for none).
	auto add = [this](const char *id, bool out, const QStringList &attrs, const QString &monitored,
			  const char *name = "") {
		auto *ch = new Channel(m_dev);
		ch->setId(id);
		ch->setName(name);
		ch->setIsOutput(out);
		for(const QString &a : attrs) {
			Attribute *attr = makeAttribute(ch, a, a == "scale" ? "0.5" : "10");
			if(a == monitored) {
				ch->setMonitorAttribute(attr);
			}
		}
	};
	add("voltage0", false, {"raw", "scale"}, "raw");
	add("voltage1", false, {"raw", "scale"}, "raw", "vin");
	add("temp0", false, {"input"}, "input");
	add("voltage2", true, {"raw"}, "");
	m_view = new ChannelMonitorView(m_dev);
}

void TST_ChannelMonitorView::cleanup()
{
	delete m_view;
	m_view = nullptr;
	delete m_dev;
	m_dev = nullptr;
}

void TST_ChannelMonitorView::onlyMonitoredChannels()
{
	// voltage2 has a raw attribute but no monitor attribute.
	const QList<Channel *> chs = ChannelMonitorView::monitoredChannels(m_dev);
	QCOMPARE(chs.size(), 3);
	QVERIFY(!chs.contains(m_dev->findChild<Channel *>("voltage2")));
}

void TST_ChannelMonitorView::pollsTheMonitorAttribute()
{
	QCOMPARE(m_view->polledKeys(), QStringList({"voltage0", "voltage1", "temp0"}));
	QCOMPARE(table()->rowCount(), 3);
	QCOMPARE(table()->item(0, 0)->text(), QStringLiteral("voltage0"));
	QCOMPARE(table()->item(1, 0)->text(), QStringLiteral("voltage1 (vin)"));
	QCOMPARE(table()->item(0, 1)->text(), QStringLiteral("raw"));
	QCOMPARE(m_view->attributeOf("temp0"), QStringLiteral("input"));
}

void TST_ChannelMonitorView::unreadableMonitorAttributeIsSkipped()
{
	auto *ch = new Channel(m_dev);
	ch->setId("voltage3");
	auto *a = new Attribute(ch);
	a->setName("raw");
	ch->setMonitorAttribute(a);
	QVERIFY(!ChannelMonitorView::monitoredAttribute(ch));
	QCOMPARE(ChannelMonitorView::monitoredChannels(m_dev).size(), 3);
}

void TST_ChannelMonitorView::pollsRawWithoutScale()
{
	QVERIFY(!m_view->monitor()->scaled());
	m_view->monitor()->start();
	QTRY_VERIFY(m_view->monitor()->stats("voltage0").count > 0);
	QCOMPARE(m_view->monitor()->stats("voltage0").value, 10.0); // not (10 * 0.5)
	QVERIFY(m_view->monitor()->samples("voltage2").isEmpty());
	m_view->monitor()->stop();
}

void TST_ChannelMonitorView::periodDefaultsToOneSecond()
{
	QCOMPARE(m_view->monitor()->period(), 1000);
	// Shown as 1 s, not 1 next to the "ms" scale.
	auto *period = m_view->findChild<QWidget *>("channelMonitorPeriod");
	QVERIFY(period);
	QCOMPARE(period->findChild<QLineEdit *>()->text(), QStringLiteral("1"));
	QCOMPARE(period->findChild<QComboBox *>()->currentText(), QStringLiteral("s"));
}

void TST_ChannelMonitorView::contextHasNoChannels()
{
	QObject ctx;
	m_dev->setParent(&ctx);
	QVERIFY(ChannelMonitorView::monitoredChannels(&ctx).isEmpty());
	m_dev->setParent(nullptr);
}

QTEST_MAIN(TST_ChannelMonitorView)
#include "tst_channelmonitorview.moc"
