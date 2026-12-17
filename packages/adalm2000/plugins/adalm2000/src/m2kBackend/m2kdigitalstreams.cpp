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

#include "m2kdigitalstreams.h"

#include "m2kcallcommand.h"
#include "m2ktrace.h"

#include "component/capabilityexecutor.h"

#include <component/commandmonitor.h>

#include <libm2k/digital/m2kdigital.hpp>

#include <qcoro/qcorofuture.h>

#include <QLoggingCategory>
#include <QtConcurrent/QtConcurrentRun>

#include <cerrno>
#include <memory>
#include <vector>

Q_LOGGING_CATEGORY(CAT_M2K_DIGITAL_STREAMS, "M2kDigitalStreams")

using namespace scopy;
using namespace scopy::adalm2000;

using libm2k::digital::DIO_CHANNEL;
using libm2k::digital::DIO_DIRECTION;
using libm2k::digital::M2kDigital;

// ---------------------------------------------------------------- input

M2kDigitalInputStream::M2kDigitalInputStream(void *resource, M2kDigital *digital, ICmdExecutor *executor,
					     QObject *parent)
	: component::InputStream(parent)
	, m_resource(resource)
	, m_digital(digital)
	, m_executor(executor)
{}

M2kDigitalInputStream::~M2kDigitalInputStream()
{
	pendingCancel().waitForFinished();
	if(!m_open || !m_digital) {
		return;
	}
	try {
		m_digital->cancelAcquisition();
		m_digital->stopAcquisition();
	} catch(const std::exception &e) {
		qWarning(CAT_M2K_DIGITAL_STREAMS) << "input teardown failed:" << e.what();
	}
}

Result<void> M2kDigitalInputStream::setKernelBuffers(unsigned n)
{
	if(m_open) {
		return Result<void>(Unexpected{Error{-EBUSY, QStringLiteral("cannot set kernelBuffers while open")}});
	}
	m_kernelBuffers = n;
	return Result<void>();
}

QCoro::Task<CommandResponse<void>> M2kDigitalInputStream::openAsync(const component::StreamConfig &cfg)
{
	if(m_open) {
		co_return CommandResponse<void>(QUuid(), Unexpected{Error{-EBUSY, QStringLiteral("already open")}});
	}
	co_await awaitCancel();
	if(!m_digital) {
		co_return CommandResponse<void>(QUuid(), Unexpected{Error{-ENODEV, QStringLiteral("stream detached")}});
	}
	if(m_open) {
		co_return CommandResponse<void>(QUuid(), Unexpected{Error{-EBUSY, QStringLiteral("already open")}});
	}

	component::StreamConfig effective = cfg;
	effective.samplesCount = stream::alignSamplesCount(cfg.samplesCount);
	if(effective.samplesCount != cfg.samplesCount) {
		qWarning(CAT_M2K_DIGITAL_STREAMS)
			<< "samplesCount" << cfg.samplesCount << "must be a multiple of 4 above 16; using"
			<< effective.samplesCount;
	}
	// Every pin is captured; the selection only picks which ones the format exposes.
	const Result<QList<int>> resolved = resolveForOpen(cfg.enabledChannels);
	if(!resolved) {
		co_return CommandResponse<void>(QUuid(), Unexpected{resolved.error()});
	}
	effective.enabledChannels = resolved.value();

	M2kDigital *digital = m_digital;
	const unsigned kernelBuffers = m_kernelBuffers;
	const unsigned samples = static_cast<unsigned>(effective.samplesCount);
	const bool paired = m_paired;

	// No per-channel input enable exists, and none is needed: the capture word
	// always carries all 16 pins. Channel selection is a descriptor concern.
	auto *cmd = new M2kCallCommand<void>(m_resource, [digital, kernelBuffers, samples, paired]() {
		M2K_CALL(digital, "M2kDigital::setKernelBuffersCountIn",
			 digital->setKernelBuffersCountIn(kernelBuffers), M2K_ARGN("count", kernelBuffers));
		if(!paired) {
			M2K_CALL(digital, "M2kDigital::startAcquisition", digital->startAcquisition(samples),
				 M2K_ARGN("nb_samples", samples));
		}
	});
	component::CommandMonitor::tag(cmd, this);

	auto result = co_await component::runCommand(
		m_executor, cmd, [](const Result<void> &) {}, [this](const Error &e) { Q_EMIT streamError(e); });

	if(result) {
		commitConfig(effective);
		m_stale = false;
		m_open = true;
		m_live = true;
		Q_EMIT openedChanged(true);
	}
	co_return result;
}

QCoro::Task<CommandResponse<void>> M2kDigitalInputStream::closeAsync()
{
	if(!m_open) {
		co_return CommandResponse<void>(QUuid());
	}

	m_open = false;
	m_live = false;
	m_format = component::StreamFormat{};
	m_cancelRequested = false;
	startCancel();
	co_await awaitCancel();
	if(!m_digital) {
		Q_EMIT openedChanged(false);
		co_return CommandResponse<void>(QUuid());
	}

	M2kDigital *digital = m_digital;
	const bool paired = m_paired;
	auto *cmd = new M2kCallCommand<void>(m_resource, [digital, paired]() {
		if(!paired) {
			M2K_CALL(digital, "M2kDigital::stopAcquisition", digital->stopAcquisition());
		}
	});
	component::CommandMonitor::tag(cmd, this);

	auto result = co_await component::runCommand(
		m_executor, cmd, [](const Result<void> &) {}, [this](const Error &e) { Q_EMIT streamError(e); });

	Q_EMIT openedChanged(false);
	co_return result;
}

QCoro::Task<CommandResponse<void>> M2kDigitalInputStream::refillAsync()
{
	if(!m_open) {
		co_return CommandResponse<void>(QUuid(), Unexpected{Error{-EIO, QStringLiteral("stream not open")}});
	}
	co_await awaitCancel();
	if(!m_open) {
		co_return CommandResponse<void>(QUuid(),
						Unexpected{Error{-ECANCELED, QStringLiteral("refill cancelled")}});
	}

	M2kDigital *digital = m_digital;
	const unsigned samples = static_cast<unsigned>(m_config.samplesCount);
	const unsigned kernelBuffers = m_kernelBuffers;
	const bool restart = m_stale.exchange(false) && !m_paired;
	auto samplePtr = std::make_shared<const unsigned short *>(nullptr);

	auto *cmd = new M2kCallCommand<void>(m_resource, [digital, samples, kernelBuffers, restart, samplePtr]() {
		if(restart) {
			M2K_CALL(digital, "M2kDigital::stopAcquisition", digital->stopAcquisition());
			M2K_CALL(digital, "M2kDigital::setKernelBuffersCountIn",
				 digital->setKernelBuffersCountIn(kernelBuffers), M2K_ARGN("count", kernelBuffers));
			M2K_CALL(digital, "M2kDigital::startAcquisition", digital->startAcquisition(samples),
				 M2K_ARGN("nb_samples", samples));
		}
		*samplePtr = M2K_CALL(digital, "M2kDigital::getSamplesP", digital->getSamplesP(samples),
				      M2K_ARGN("nb_samples", samples));
	});
	component::CommandMonitor::tag(cmd, this);

	auto result = co_await component::runCommand(
		m_executor, cmd, [](const Result<void> &) {}, [](const Error &) {});

	const bool cancelled = m_cancelRequested.exchange(false) || !m_open;
	if(!result) {
		m_stale = true;
		if(cancelled) {
			const Error error{-ECANCELED, QStringLiteral("refill cancelled")};
			Q_EMIT refillFailed(error);
			co_return CommandResponse<void>(result.commandId(), Unexpected{error});
		}
		Q_EMIT refillFailed(result.error());
		co_return result;
	}
	if(!m_open || *samplePtr == nullptr) {
		co_return result;
	}

	m_format = stream::bitPackedUint16Format(const_cast<unsigned short *>(*samplePtr), m_config.samplesCount,
						 m_config.enabledChannels);
	Q_EMIT refillSucceeded();
	co_return result;
}

// --------------------------------------------------------------- output

M2kDigitalOutputStream::M2kDigitalOutputStream(void *resource, M2kDigital *digital, ICmdExecutor *executor,
					       QObject *parent)
	: component::OutputStream(parent)
	, m_resource(resource)
	, m_digital(digital)
	, m_executor(executor)
{}

M2kDigitalOutputStream::~M2kDigitalOutputStream()
{
	if(!m_open || !m_digital) {
		return;
	}
	try {
		m_digital->cancelBufferOut();
		m_digital->stopBufferOut();
	} catch(const std::exception &e) {
		qWarning(CAT_M2K_DIGITAL_STREAMS) << "output teardown failed:" << e.what();
	}
}

Result<void> M2kDigitalOutputStream::setCyclic(bool enable)
{
	if(m_open) {
		return Result<void>(Unexpected{Error{-EBUSY, QStringLiteral("cannot set cyclic while open")}});
	}
	m_cyclic = enable;
	return Result<void>();
}

QCoro::Task<CommandResponse<void>> M2kDigitalOutputStream::openAsync(const component::StreamConfig &cfg)
{
	if(!m_digital) {
		co_return CommandResponse<void>(QUuid(), Unexpected{Error{-ENODEV, QStringLiteral("stream detached")}});
	}
	if(m_open) {
		co_return CommandResponse<void>(QUuid(), Unexpected{Error{-EBUSY, QStringLiteral("already open")}});
	}

	component::StreamConfig effective = cfg;
	effective.samplesCount = stream::alignSamplesCount(cfg.samplesCount);
	if(effective.samplesCount != cfg.samplesCount) {
		qWarning(CAT_M2K_DIGITAL_STREAMS)
			<< "samplesCount" << cfg.samplesCount << "must be a multiple of 4 above 16; using"
			<< effective.samplesCount;
	}
	// TX pins are enabled individually (M2kDigital::enableChannel): base resolve.
	const Result<QList<int>> resolved = resolveForOpen(cfg.enabledChannels);
	if(!resolved) {
		co_return CommandResponse<void>(QUuid(), Unexpected{resolved.error()});
	}
	effective.enabledChannels = resolved.value();

	M2kDigital *digital = m_digital;
	const QList<int> pins = effective.enabledChannels;
	const QList<int> dropped = m_drivenPins;
	const bool cyclic = m_cyclic;

	auto *cmd = new M2kCallCommand<void>(m_resource, [digital, pins, dropped, cyclic]() {
		// Release the pins of the previous run that are no longer selected, so they
		// stop driving; their direction is left to the Digital I/O tool.
		for(int pin : dropped) {
			if(!pins.contains(pin)) {
				const DIO_CHANNEL index = static_cast<DIO_CHANNEL>(pin);
				M2K_CALL(digital, "M2kDigital::enableChannel", digital->enableChannel(index, false),
					 M2K_ARG(index), M2K_ARGN("enable", false));
			}
		}
		// Takes over direction for these pins; see the header's caution about the
		// Digital I/O tool's shadow going stale.
		for(int pin : pins) {
			const DIO_CHANNEL index = static_cast<DIO_CHANNEL>(pin);
			M2K_CALL(digital, "M2kDigital::setDirection",
				 digital->setDirection(index, DIO_DIRECTION::DIO_OUTPUT), M2K_ARG(index),
				 M2K_ARGN("dir", DIO_DIRECTION::DIO_OUTPUT));
			M2K_CALL(digital, "M2kDigital::enableChannel", digital->enableChannel(index, true),
				 M2K_ARG(index), M2K_ARGN("enable", true));
		}
		M2K_CALL(digital, "M2kDigital::setCyclic", digital->setCyclic(cyclic), M2K_ARG(cyclic));
	});
	component::CommandMonitor::tag(cmd, this);

	auto result = co_await component::runCommand(
		m_executor, cmd, [](const Result<void> &) {}, [this](const Error &e) { Q_EMIT streamError(e); });

	if(result) {
		commitConfig(effective);
		m_drivenPins = pins;
		m_buffer.fill(0, static_cast<qsizetype>(effective.samplesCount));
		m_format = stream::bitPackedUint16Format(m_buffer.data(), effective.samplesCount, pins);
		m_open = true;
		Q_EMIT openedChanged(true);
	}
	co_return result;
}

QCoro::Task<CommandResponse<void>> M2kDigitalOutputStream::closeAsync()
{
	if(!m_open) {
		co_return CommandResponse<void>(QUuid());
	}

	m_open = false;
	m_format = component::StreamFormat{};
	m_cancelRequested = false;
	try {
		m_digital->cancelBufferOut();
	} catch(const std::exception &e) {
		qWarning(CAT_M2K_DIGITAL_STREAMS) << "cancelBufferOut failed:" << e.what();
	}

	M2kDigital *digital = m_digital;
	auto *cmd = new M2kCallCommand<void>(
		m_resource, [digital]() { M2K_CALL(digital, "M2kDigital::stopBufferOut", digital->stopBufferOut()); });
	component::CommandMonitor::tag(cmd, this);

	auto result = co_await component::runCommand(
		m_executor, cmd, [](const Result<void> &) {}, [this](const Error &e) { Q_EMIT streamError(e); });

	Q_EMIT openedChanged(false);
	co_return result;
}

QCoro::Task<CommandResponse<void>> M2kDigitalOutputStream::pushAsync()
{
	if(!m_open) {
		co_return CommandResponse<void>(QUuid(), Unexpected{Error{-EIO, QStringLiteral("stream not open")}});
	}

	M2kDigital *digital = m_digital;
	// Snapshot: the push runs on a worker thread while writeFormat() stays writable.
	auto payload = std::make_shared<std::vector<unsigned short>>(m_buffer.begin(), m_buffer.end());

	auto *cmd = new M2kCallCommand<void>(m_resource, [digital, payload]() {
		M2K_CALL(digital, "M2kDigital::push", digital->push(*payload), M2K_ARGN("data", *payload));
	});
	component::CommandMonitor::tag(cmd, this);

	auto result = co_await component::runCommand(
		m_executor, cmd, [](const Result<void> &) {}, [](const Error &) {});

	const bool cancelled = m_cancelRequested.exchange(false) || !m_open;
	if(!result) {
		if(cancelled) {
			const Error error{-ECANCELED, QStringLiteral("push cancelled")};
			Q_EMIT pushFailed(error);
			co_return CommandResponse<void>(result.commandId(), Unexpected{error});
		}
		Q_EMIT pushFailed(result.error());
		co_return result;
	}
	Q_EMIT pushSucceeded();
	co_return result;
}

void M2kDigitalInputStream::cancel()
{
	if(!m_live) {
		return;
	}
	m_cancelRequested = true;
	m_stale = true;
	startCancel();
}

void M2kDigitalInputStream::startCancel()
{
	QMutexLocker lock(&m_cancelMutex);
	if(!m_digital || !m_cancelFuture.isFinished()) {
		return;
	}
	M2kDigital *digital = m_digital;
	m_cancelFuture = QtConcurrent::run([digital]() {
		try {
			digital->cancelAcquisition();
		} catch(const std::exception &e) {
			qWarning(CAT_M2K_DIGITAL_STREAMS) << "cancelAcquisition failed:" << e.what();
		}
	});
}

QFuture<void> M2kDigitalInputStream::pendingCancel() const
{
	QMutexLocker lock(&m_cancelMutex);
	return m_cancelFuture;
}

QCoro::Task<void> M2kDigitalInputStream::awaitCancel()
{
	QFuture<void> pending = pendingCancel();
	if(!pending.isFinished()) {
		co_await pending;
	}
}

void M2kDigitalInputStream::detach()
{
	pendingCancel().waitForFinished();
	if(m_open && m_digital) {
		try {
			m_digital->stopAcquisition();
		} catch(const std::exception &e) {
			qWarning(CAT_M2K_DIGITAL_STREAMS) << "stopAcquisition failed:" << e.what();
		}
	}
	m_open = false;
	m_live = false;
	m_format = component::StreamFormat{};
	m_digital = nullptr;
}

void M2kDigitalInputStream::invalidate()
{
	if(m_open) {
		m_stale = true;
	}
}

void M2kDigitalOutputStream::detach()
{
	if(m_open && m_digital) {
		try {
			m_digital->stopBufferOut();
		} catch(const std::exception &e) {
			qWarning(CAT_M2K_DIGITAL_STREAMS) << "stopBufferOut failed:" << e.what();
		}
	}
	m_open = false;
	m_format = component::StreamFormat{};
	m_digital = nullptr;
}

void M2kDigitalOutputStream::cancel()
{
	if(!m_open || !m_digital) {
		return;
	}
	m_cancelRequested = true;
	try {
		m_digital->cancelBufferOut();
	} catch(const std::exception &e) {
		qWarning(CAT_M2K_DIGITAL_STREAMS) << "cancelBufferOut failed:" << e.what();
	}
}
