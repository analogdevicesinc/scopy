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

#include "m2kstreamformat.h"

#include "component/inputstream.h"

#include <QFuture>
#include <QMutex>
#include <QVector>

#include <atomic>
#include <functional>

namespace libm2k::analog {
class M2kAnalogIn;
}

namespace scopy {
class ICmdExecutor;
}

namespace scopy::adalm2000 {

// Buffered analog-in capture over libm2k. Parented to the "analog-in"
// component::Device; reach it with component::streamAt<component::InputStream>().
class M2kInputStream : public component::InputStream
{
	Q_OBJECT
public:
	static constexpr int HW_CHANNELS = 2;

	M2kInputStream(void *resource, libm2k::analog::M2kAnalogIn *ain, scopy::ICmdExecutor *executor,
		       QObject *parent = nullptr);
	~M2kInputStream() override;

	unsigned kernelBuffers() const { return m_kernelBuffers; }
	Result<void> setKernelBuffers(unsigned n);

	// libm2k enables both ADC channels around every buffer refill
	// (M2kAnalogIn::handleChannelsEnableState), so the stream is both-or-none:
	// any requested channel resolves to {0, 1}. Hide a channel consumer-side.
	QList<int> resolveEnabledChannels(const QList<int> &requested) const override;

	QCoro::Task<CommandResponse<void>> openAsync(const component::StreamConfig &cfg) override;
	QCoro::Task<CommandResponse<void>> closeAsync() override;
	QCoro::Task<CommandResponse<void>> refillAsync() override;

	void cancel();
	void invalidate();
	void detach();

	// A paired stream leaves the hardware start and stop to whoever arms both inputs together.
	void setPaired(bool on) { m_paired = on; }
	bool stale() const { return m_stale; }
	QCoro::Task<CommandResponse<void>> runAsync(std::function<void()> fn);

	QCoro::Task<CommandResponse<short>> convertVoltsToRawAsync(unsigned channel, double volts);

	const component::StreamFormat &readFormat() const override { return m_format; }

private:
	void startCancel();
	QCoro::Task<void> awaitCancel();
	QFuture<void> pendingCancel() const;

	void *m_resource;
	libm2k::analog::M2kAnalogIn *m_ain;
	scopy::ICmdExecutor *m_executor;
	unsigned m_kernelBuffers = 4;
	std::atomic<bool> m_cancelRequested{false};
	std::atomic<bool> m_stale{false};
	std::atomic<bool> m_live{false};
	std::atomic<bool> m_paired{false};
	mutable QMutex m_cancelMutex;
	QFuture<void> m_cancelFuture;
	QVector<stream::ChannelScale> m_scales;
	component::StreamFormat m_format;
};

} // namespace scopy::adalm2000
