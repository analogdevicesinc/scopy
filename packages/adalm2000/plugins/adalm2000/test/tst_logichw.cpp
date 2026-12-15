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

// Skipped when M2K_URI is unset, so a plain ctest run never waits on a network timeout.

#include "adalm2000logic_api.h"
#include "m2kcontext.h"
#include "m2kdigitalstreams.h"
#include "m2kcontextfactory.h"
#include "m2klogiccontroller.h"
#include "m2ksource.h"

#include <core/acq_engine/acquisitionengine.h>
#include <core/acq_engine/datastore.h>
#include <core/acq_ui/acqinstrument.h>
#include <core/acq_ui/acqplot.h>
#include <core/decoder/decodermanager.h>
#include <core/decoder/decoderpanel.h>

#include <component/attribute.h>
#include <component/attributereader.h>
#include <component/channel.h>
#include <component/controller.h>
#include <component/device.h>
#include <component/navigation.h>

#include <libm2k/digital/m2kdigital.hpp>
#include <libm2k/m2k.hpp>

#include <QElapsedTimer>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

#include <pluginbase/preferences.h>
#include <qcoro/qcorotask.h>
#include <qwt_axis.h>

#include <memory>

using namespace scopy;
using namespace scopy::adalm2000;

class TST_LogicHw : public QObject
{
	Q_OBJECT

private:
	component::ContextHandle m_handle;
	M2kContext *m_ctx = nullptr;
	QString m_uri;

	component::Device *digital() const
	{
		return m_ctx->findChild<component::Device *>(QStringLiteral("digital"), Qt::FindDirectChildrenOnly);
	}

	QString read(QObject *node, const QString &name) const
	{
		component::Attribute *attr = component::attributeByName(node, name);
		if(!attr || !attr->readCapability()) {
			return QString();
		}
		const auto resp = QCoro::waitFor(attr->readCapability()->readAsync());
		return resp ? QString::fromUtf8(resp.value()) : QString();
	}

	static void capture(M2kLogicController &tool)
	{
		tool.single();
		QTRY_VERIFY_WITH_TIMEOUT(tool.ui()->engine()->isRunning(), 5000);
		QTRY_VERIFY_WITH_TIMEOUT(!tool.ui()->engine()->isRunning(), 10000);
	}

	void write(QObject *node, const QString &name, const QString &value) const
	{
		component::Attribute *attr = component::attributeByName(node, name);
		QVERIFY(attr && attr->writeCapability());
		QVERIFY(QCoro::waitFor(attr->writeCapability()->writeAsync(value)));
	}

	M2kDigitalOutputStream *counterOut() const
	{
		return digital()->findChild<M2kDigitalOutputStream *>(QString(), Qt::FindDirectChildrenOnly);
	}

	void startCounter(double rate)
	{
		M2kDigitalOutputStream *out = counterOut();
		QVERIFY(out);
		write(digital(), "sample_rate_out", QString::number(rate, 'g', 12));
		QVERIFY(out->setCyclic(true));
		QVERIFY(QCoro::waitFor(out->openAsync({{0, 1, 2, 3, 4, 5, 6, 7}, 256})));
		auto *words = static_cast<quint16 *>(out->writeFormat().data);
		for(int i = 0; i < 256; ++i) {
			words[i] = static_cast<quint16>(i);
		}
		QVERIFY(QCoro::waitFor(out->pushAsync()));
	}

	void stopCounter()
	{
		QCoro::waitFor(counterOut()->closeAsync());
		for(int pin = 0; pin < 8; ++pin) {
			m_ctx->m2k()->getDigital()->setDirection(static_cast<libm2k::digital::DIO_CHANNEL>(pin),
								 libm2k::digital::DIO_INPUT);
		}
	}

	static int counterJumps(M2kLogicController &tool, int n)
	{
		QVector<QVector<quint8>> bits;
		for(int pin = 0; pin < 8; ++pin) {
			bits.append(tool.ui()->store()->windowAs<QVector<quint8>>(
				scopy::acq::DataKey::raw("logic", M2kSource::channelId(M2kSource::Digital, pin)), n));
			if(bits.last().size() != n) {
				return -1;
			}
		}
		auto value = [&bits](int s) {
			int v = 0;
			for(int pin = 0; pin < 8; ++pin) {
				v |= bits[pin][s] << pin;
			}
			return v;
		};
		int jumps = 0;
		int run = 1;
		for(int s = 1; s < n; ++s) {
			const int step = (value(s) - value(s - 1)) & 0xff;
			run = step == 0 ? run + 1 : 1;
			if(step > 1 || run > 2) {
				++jumps;
			}
		}
		return jumps;
	}

	static int samples(M2kLogicController &tool, int pin, int n)
	{
		return tool.ui()
			->store()
			->windowAs<QVector<quint8>>(
				scopy::acq::DataKey::raw("logic", M2kSource::channelId(M2kSource::Digital, pin)), n)
			.size();
	}

private Q_SLOTS:
	void initTestCase()
	{
		m_uri = qEnvironmentVariable("M2K_URI");
		if(m_uri.isEmpty()) {
			QSKIP("M2K_URI not set");
		}
		Preferences *p = Preferences::GetInstance();
		p->init("general_plot_target_fps", "60");
		p->init("adc_plot_xaxis_label_position", QwtAxis::XBottom);
		p->init("adc_plot_yaxis_label_position", QwtAxis::YLeft);
		component::Controller::GetInstance()->registerBackend(std::make_shared<M2kContextFactory>());
		m_handle = component::Controller::connectCtx(m_uri, M2kContextFactory::ID);
		m_ctx = qobject_cast<M2kContext *>(m_handle.get());
		QVERIFY2(m_ctx, qPrintable(QStringLiteral("could not open ") + m_uri));
	}

	void oneShotFillsEveryChannel()
	{
		M2kLogicController tool(nullptr, m_ctx, m_uri);
		tool.init(m_ctx);
		Adalm2000Logic_API api(&tool);
		api.setSampleRate(1e6);
		api.setBufferSize(1000);
		capture(tool);
		QVERIFY(qAbs(api.sampleRate() - 1e6) < 1.0);
		for(int pin = 0; pin < M2kLogicController::CHANNELS; ++pin) {
			QCOMPARE(samples(tool, pin, 1000), 1000);
		}
	}

	void disabledChannelIsNotWritten()
	{
		M2kLogicController tool(nullptr, m_ctx, m_uri);
		tool.init(m_ctx);
		tool.setChannelEnabled(3, false);
		capture(tool);
		QCOMPARE(samples(tool, 3, 1000), 0);
		QCOMPARE(samples(tool, 4, 1000), 1000);
	}

	void wideWindowStreams()
	{
		M2kLogicController tool(nullptr, m_ctx, m_uri);
		tool.init(m_ctx);
		Adalm2000Logic_API api(&tool);
		api.setBufferSize(1000);
		api.setCustomPlotWindow(true);
		api.setPlotWindow(5000);
		api.setShowBuffers(true);
		capture(tool);
		QCOMPARE(read(digital(), "trigger_streaming_flag"), QStringLiteral("1"));
		QCOMPARE(samples(tool, 0, 5000), 5000);
		auto *plot = tool.ui()->findChild<scopy::adc::AcqPlot *>();
		QVERIFY(plot);
		QCOMPARE(plot->bufferEdges().size(), 6);
		api.setShowBuffers(false);
		QVERIFY(plot->bufferEdges().isEmpty());
	}

	void triggerSettingsReachTheHardware()
	{
		M2kLogicController tool(nullptr, m_ctx, m_uri);
		tool.init(m_ctx);
		Adalm2000Logic_API api(&tool);
		api.setTriggerLogic(1);
		api.setDelay(-100);
		tool.setTriggerCondition(2, 5);
		api.setRunning(true);
		QTRY_VERIFY_WITH_TIMEOUT(tool.ui()->engine()->isRunning(), 5000);
		QTRY_COMPARE(
			read(component::channelById(digital(), QStringLiteral("voltage2"), false), "trigger_condition"),
			QStringLiteral("ANY_EDGE_DIGITAL"));
		QTRY_COMPARE(read(digital(), "trigger_mode"), QStringLiteral("DIO_AND"));
		QTRY_COMPARE(read(digital(), "trigger_delay"), QStringLiteral("-100"));
		tool.setTriggerCondition(2, 0);
		QTRY_COMPARE(
			read(component::channelById(digital(), QStringLiteral("voltage2"), false), "trigger_condition"),
			QStringLiteral("NO_TRIGGER_DIGITAL"));
		api.setRunning(false);
		QTRY_VERIFY_WITH_TIMEOUT(!tool.ui()->engine()->isRunning(), 15000);
	}

	void delayStaysInsideTheBuffer()
	{
		M2kLogicController tool(nullptr, m_ctx, m_uri);
		tool.init(m_ctx);
		Adalm2000Logic_API api(&tool);
		api.setBufferSize(10000);
		api.setDelay(-9000);
		QCOMPARE(api.delay(), -8192);
		api.setBufferSize(5000);
		QCOMPARE(api.plotWindow(), 5000);
		api.setDelay(-8192);
		QCOMPARE(api.delay(), -5000);
		capture(tool);
		QCOMPARE(read(digital(), "trigger_delay"), QStringLiteral("-5000"));
		QCOMPARE(samples(tool, 0, 5000), 5000);
		api.setDelay(100);
		capture(tool);
		QCOMPARE(read(digital(), "trigger_delay"), QStringLiteral("100"));
		QCOMPARE(samples(tool, 0, 5000), 5000);
	}

	void exportsCsvAndVcd()
	{
		M2kLogicController tool(nullptr, m_ctx, m_uri);
		tool.init(m_ctx);
		capture(tool);
		QTemporaryDir dir;
		const QString csv = dir.filePath("out.csv");
		const QString vcd = dir.filePath("out.vcd");
		QVERIFY(tool.exportData(csv));
		QVERIFY(tool.exportData(vcd));
		QFile c(csv);
		QVERIFY(c.open(QIODevice::ReadOnly));
		QVERIFY(c.readLine().startsWith("Time (s),\"DIO 0\",\"DIO 1\""));
		QFile v(vcd);
		QVERIFY(v.open(QIODevice::ReadOnly));
		const QByteArray text = v.readAll();
		QVERIFY(text.contains("$var wire 1 ! DIO_0 $end"));
		QVERIFY(text.contains("$enddefinitions $end\n#0 "));
	}

	void decoderRunsOnThePins()
	{
		M2kLogicController tool(nullptr, m_ctx, m_uri);
		tool.init(m_ctx);
		Adalm2000Logic_API api(&tool);
		const QString uid = api.addDecoder(QStringLiteral("uart"));
		if(uid.isEmpty()) {
			QSKIP("no uart decoder (sigrok-cli missing?)");
		}
		QVERIFY(api.setDecoderChannel(uid, QStringLiteral("rx"), 0));
		QVERIFY(api.setDecoderOption(uid, QStringLiteral("baudrate"), QStringLiteral("9600")));
		const QStringList saved = api.decoders();
		QCOMPARE(saved.size(), 1);
		QVERIFY(saved.first().contains(QStringLiteral("\"channels\":{\"rx\":0}")));
		QVERIFY(saved.first().contains(QStringLiteral("\"baudrate\":\"9600\"")));

		capture(tool);
		const scopy::decoder::DecoderInstance *d = tool.decoders()->manager()->find(uid);
		QVERIFY(d && !d->outKeys.isEmpty());
		QVERIFY(tool.ui()->store()->contains(d->outKeys.first()));

		api.setDecoders(saved);
		QCOMPARE(api.decoders(), saved);
		api.setDecoders({});
		QVERIFY(api.decoders().isEmpty());
	}

	void settingsRoundTrip()
	{
		QTemporaryDir dir;
		QSettings s(dir.filePath("logic.ini"), QSettings::IniFormat);
		{
			M2kLogicController tool(nullptr, m_ctx, m_uri);
			tool.init(m_ctx);
			Adalm2000Logic_API api(&tool);
			api.setObjectName("logic");
			api.setBufferSize(2000);
			api.setCustomPlotWindow(true);
			api.setPlotWindow(4000);
			api.setShowBuffers(true);
			tool.setChannelName(1, QStringLiteral("CLK"));
			tool.setChannelEnabled(7, false);
			tool.setTriggerCondition(1, 1);
			tool.setChannelColor(2, QColor(QStringLiteral("#123456")));
			tool.setTraceHeight(3, 40);
			api.setTrackPositions({100});
			api.setShowSamples(true);
			api.setCursors(true);
			api.setCursorPositions({-1e-6, 2e-6});
			api.save(s);
			s.sync();
		}
		M2kLogicController tool(nullptr, m_ctx, m_uri);
		tool.init(m_ctx);
		Adalm2000Logic_API api(&tool);
		api.setObjectName("logic");
		QSettings loaded(dir.filePath("logic.ini"), QSettings::IniFormat);
		api.load(loaded);
		QCOMPARE(api.bufferSize(), 2000);
		QCOMPARE(api.plotWindow(), 4000);
		QVERIFY(api.showBuffers());
		QCOMPARE(tool.channelName(1), QStringLiteral("CLK"));
		QVERIFY(!tool.isChannelEnabled(7));
		QCOMPARE(tool.triggerCondition(1), 1);
		QCOMPARE(tool.channelColor(2), QColor(QStringLiteral("#123456")));
		QCOMPARE(tool.traceHeight(3), 40);
		QCOMPARE(api.trackPositions().first(), 100);
		QVERIFY(api.showSamples());
		QVERIFY(api.cursors());
		QCOMPARE(api.cursorPositions(), (QList<double>{-1e-6, 2e-6}));
	}

	void stackedDecodersRoundTrip()
	{
		M2kLogicController tool(nullptr, m_ctx, m_uri);
		tool.init(m_ctx);
		Adalm2000Logic_API api(&tool);
		const QString uid = api.addDecoder(QStringLiteral("i2c"));
		if(uid.isEmpty() || tool.decoders()->stackDecoder(uid, QStringLiteral("eeprom24xx")) != 1) {
			QSKIP("no i2c or eeprom24xx decoder (sigrok-cli missing?)");
		}
		QVERIFY(tool.decoders()->editor(uid)->setOption(QStringLiteral("addr_counter"), QStringLiteral("8"),
								1));
		const QStringList saved = api.decoders();
		QVERIFY(saved.first().contains(QStringLiteral("\"stack\":[{\"id\":\"eeprom24xx\"")));
		api.setDecoders(saved);
		QCOMPARE(api.decoders(), saved);
	}

	void singleWhileRunningStops()
	{
		M2kLogicController tool(nullptr, m_ctx, m_uri);
		tool.init(m_ctx);
		Adalm2000Logic_API api(&tool);
		api.setTriggerEnabled(false);
		api.setRunning(true);
		QTRY_VERIFY_WITH_TIMEOUT(tool.ui()->engine()->isRunning(), 5000);
		api.single();
		QTRY_VERIFY_WITH_TIMEOUT(!tool.ui()->engine()->isRunning(), 5000);
		QCOMPARE(samples(tool, 0, 1000), 1000);
	}

	void delaySurvivesABufferChange()
	{
		M2kLogicController tool(nullptr, m_ctx, m_uri);
		tool.init(m_ctx);
		Adalm2000Logic_API api(&tool);
		api.setDelay(300);
		api.setBufferSize(2000);
		QCOMPARE(api.delay(), 300);
	}

	void singleShowsThePositiveDelay()
	{
		M2kLogicController tool(nullptr, m_ctx, m_uri);
		tool.init(m_ctx);
		Adalm2000Logic_API api(&tool);
		api.setDelay(300);
		capture(tool);
		QTemporaryDir dir;
		const QString csv = dir.filePath("out.csv");
		QVERIFY(tool.exportData(csv));
		QFile c(csv);
		QVERIFY(c.open(QIODevice::ReadOnly));
		c.readLine();
		QCOMPARE(c.readLine().split(',').first().toDouble(), 300e-6);
	}
	void streamingIsContinuous_data()
	{
		QTest::addColumn<double>("rate");
		QTest::newRow("1 MSPS") << 1e6;
		QTest::newRow("5 MSPS") << 5e6;
		QTest::newRow("10 MSPS") << 10e6;
	}

	void streamingIsContinuous()
	{
		QFETCH(double, rate);
		startCounter(rate / 2);
		M2kLogicController tool(nullptr, m_ctx, m_uri);
		tool.init(m_ctx);
		Adalm2000Logic_API api(&tool);
		api.setTriggerEnabled(false);
		api.setSampleRate(rate);
		api.setBufferSize(10000);
		api.setCustomPlotWindow(true);
		api.setPlotWindow(100000);
		capture(tool);
		const int jumps = counterJumps(tool, 100000);
		stopCounter();
		QCOMPARE(jumps, 0);
	}

	void externalTriggerOffDisarms()
	{
		M2kLogicController tool(nullptr, m_ctx, m_uri);
		tool.init(m_ctx);
		Adalm2000Logic_API api(&tool);
		api.setExternalTrigger(true);
		api.setExternalSource(0);
		api.setExternalCondition(1);
		api.setExternalTrigger(false);
		capture(tool);
		QCOMPARE(read(digital(), "trigger_external_condition"), QStringLiteral("NO_TRIGGER_DIGITAL"));
		QCOMPARE(samples(tool, 0, 1000), 1000);
	}

	void singleNeedsAnEnabledPin()
	{
		M2kLogicController tool(nullptr, m_ctx, m_uri);
		tool.init(m_ctx);
		Adalm2000Logic_API api(&tool);
		api.setEnabled(QList<bool>(M2kLogicController::CHANNELS, false));
		api.single();
		QTest::qWait(500);
		QVERIFY(!tool.ui()->engine()->isRunning());
		QCOMPARE(samples(tool, 0, 1000), 0);
	}

	void normalTriggerWaits()
	{
		M2kLogicController tool(nullptr, m_ctx, m_uri);
		tool.init(m_ctx);
		Adalm2000Logic_API api(&tool);
		QList<int> conditions(M2kLogicController::CHANNELS, 0);
		conditions[0] = 1;
		api.setTriggerConditions(conditions);
		api.single();
		QTRY_VERIFY_WITH_TIMEOUT(tool.ui()->engine()->isRunning(), 5000);
		QTest::qWait(8000);
		QVERIFY(tool.ui()->engine()->isRunning());
		api.setRunning(false);
		QTRY_VERIFY_WITH_TIMEOUT(!tool.ui()->engine()->isRunning(), 15000);
	}

	void autoTriggerForcesACapture()
	{
		M2kLogicController tool(nullptr, m_ctx, m_uri);
		tool.init(m_ctx);
		Adalm2000Logic_API api(&tool);
		QList<int> conditions(M2kLogicController::CHANNELS, 0);
		conditions[0] = 1;
		api.setTriggerConditions(conditions);
		api.setAutoTrigger(true);
		QElapsedTimer t;
		t.start();
		capture(tool);
		QVERIFY(t.elapsed() < 4000);
		QCOMPARE(samples(tool, 0, 1000), 1000);
		QCOMPARE(
			read(component::channelById(digital(), QStringLiteral("voltage0"), false), "trigger_condition"),
			QStringLiteral("RISING_EDGE_DIGITAL"));
	}

	void oneShotTakesFourMegasamples()
	{
		M2kLogicController tool(nullptr, m_ctx, m_uri);
		tool.init(m_ctx);
		Adalm2000Logic_API api(&tool);
		api.setSampleRate(100e6);
		api.setBufferSize(1 << 22);
		QCOMPARE(api.bufferSize(), 1 << 22);
		capture(tool);
		QCOMPARE(samples(tool, 0, 1 << 22), 1 << 22);
	}
};

QTEST_MAIN(TST_LogicHw)
#include "tst_logichw.moc"
