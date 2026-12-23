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
 */

#pragma once

#include <core/acq_engine/sourceblock.h>

#include <QByteArray>
#include <QList>
#include <QMutex>
#include <QString>

#include <atomic>

namespace scopy::component {
class Channel;
class Device;
} // namespace scopy::component

namespace libm2k::context {
class M2k;
}

namespace scopy::adalm2000 {
class M2kContext;
class M2kDigitalInputStream;
class M2kInputStream;

class M2kSource : public scopy::acq::SourceBlock
{
	Q_OBJECT
public:
	enum Input
	{
		Analog,
		Digital,
		INPUT_COUNT
	};

	enum Apply
	{
		Write,
		Restart,
		Reopen,
	};

	enum Unit
	{
		Volts,
		FullScale,
	};

	struct Setting
	{
		QObject *node;
		QByteArray attr;
		QString value;
	};

	static constexpr int ANALOG_CHANNELS = 2;
	static constexpr int DIGITAL_CHANNELS = 16;

	explicit M2kSource(M2kContext *ctx, const QString &id = QStringLiteral("m2k"), QObject *parent = nullptr);

	static QString channelId(Input in, int i);
	static QString timeChannelId() { return QStringLiteral("time"); }
	scopy::acq::DataKey rawKey(Input in, int i) const;
	scopy::acq::DataKey timeKey() const { return scopy::acq::DataKey::raw(id(), timeChannelId()); }

	scopy::component::Device *device(Input in) const { return m_dev[in]; }
	scopy::component::Channel *channel(Input in, int i) const;

	void set(QObject *node, const char *attr, const QString &value, Apply apply = Write);
	QString value(QObject *node, const char *attr) const;
	void resend(QObject *node, const char *attr, Apply apply = Write);
	void setKernelBuffers(Input in, unsigned n);
	void setAnalogUnit(Unit unit) { m_unit = unit; }
	void setAutoTrigger(Input in, int timeoutMs, const QList<Setting> &untriggered);
	void watch(QObject *node, const char *attr);
	void restoreOnStop(QObject *node, const char *attr);

	double sampleRate(Input in) const { return m_rate[in].load(); }
	int bufferDelay(Input in) const { return m_bufDelay[in].load(); }
	bool lastTimedOut(Input in) const { return m_timedOut[in].load(); }
	// Analog and digital enabled together at the last start: one rate, one trigger, one acquisition.
	bool paired() const { return m_paired; }

	void onStart() override;
	void acquire(scopy::acq::DataStore *store) override;
	void onStop() override;
	void requestStop() override;
	std::optional<scopy::acq::StreamInfo> streamInfo(const scopy::acq::DataKey &key) const override;

Q_SIGNALS:
	void sampleRateChanged(int input, double hz);
	void attributeRead(QObject *node, const QByteArray &attr, const QString &value);

private:
	struct Entry
	{
		Setting setting;
		Apply apply;
		bool dirty;
		bool failed{false};
	};

	int indexOf(QObject *node, const char *attr) const;
	void markFailed(const Setting &s);
	Input inputOf(QObject *node) const;
	bool hasStream(Input in) const;
	void cancel(Input in);
	void invalidate(Input in);
	bool wanted(Input in) const;
	void written(Input in, const Setting &s);
	void open(Input in);
	void close(Input in);
	void stopAll();
	void openPair();
	void closePair();
	void armPair();
	void stopPair();
	void rearmPair();
	void saveRestored();
	void restore();
	void applyChanges();
	void readWatched();
	bool refill(Input in);
	void publish(Input in, scopy::acq::DataStore *store);

	scopy::component::Device *m_dev[INPUT_COUNT]{};
	M2kInputStream *m_ain{nullptr};
	M2kDigitalInputStream *m_din{nullptr};
	libm2k::context::M2k *m_m2k{nullptr};

	mutable QMutex m_mutex;
	QList<Entry> m_entries;
	QList<Setting> m_watched;
	QList<Setting> m_restored;
	QList<Setting> m_saved;
	unsigned m_kernelBuffers[INPUT_COUNT]{1, 1};
	bool m_reopen[INPUT_COUNT]{};
	int m_autoMs[INPUT_COUNT]{};
	QList<Setting> m_untriggered[INPUT_COUNT];

	std::atomic<Unit> m_unit{Volts};
	std::atomic<bool> m_open[INPUT_COUNT]{};
	qint64 m_streamed[INPUT_COUNT]{};
	int m_armedDelay[INPUT_COUNT]{};
	bool m_armedStreaming[INPUT_COUNT]{};
	std::atomic<double> m_rate[INPUT_COUNT]{};
	std::atomic<int> m_bufDelay[INPUT_COUNT]{};
	std::atomic<bool> m_timedOut[INPUT_COUNT]{};
	std::atomic<bool> m_started{false};
	std::atomic<bool> m_paired{false};
	bool m_pairArmed{false};
	std::atomic<bool> m_interrupted{false};
};
} // namespace scopy::adalm2000
