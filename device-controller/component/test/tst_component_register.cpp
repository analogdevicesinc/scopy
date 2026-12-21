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

#include "component/backends/iio/iioregisterreader.h"
#include "component/backends/iio/iioregisterwriter.h"
#include "core/pooledcmdexecutor.h"
#include "iioutil/ideviceops.h"

#include <QHash>
#include <QPointer>
#include <QSignalSpy>
#include <QTest>
#include <qcoro/qcorofuture.h>
#include <qcoro/qcorotimer.h>

#include <chrono>
#include <optional>

using namespace scopy;
using namespace scopy::component;
using namespace scopy::component::iio;

namespace {

// In-memory IDeviceOps: only register I/O is exercised. addr 0xdead is poisoned
// to exercise the failure path.
class FakeDeviceOps : public scopy::iio::IDeviceOps
{
public:
	QHash<uint32_t, uint32_t> regs;
	QList<uint32_t> calls; // every address sent to the device

	QString id(scopy::iio::DeviceHandle) const override { return {}; }
	QString name(scopy::iio::DeviceHandle) const override { return {}; }
	QString label(scopy::iio::DeviceHandle) const override { return {}; }
	bool isTrigger(scopy::iio::DeviceHandle) const override { return false; }
	bool isHwmon(scopy::iio::DeviceHandle) const override { return false; }
	unsigned int channelsCount(scopy::iio::DeviceHandle) const override { return 0; }
	scopy::iio::ChannelHandle getChannel(scopy::iio::DeviceHandle, unsigned int) const override { return {}; }
	scopy::iio::ChannelHandle findChannel(scopy::iio::DeviceHandle, const QString &, bool) const override
	{
		return {};
	}
	unsigned int attrsCount(scopy::iio::DeviceHandle) const override { return 0; }
	QString attrName(scopy::iio::DeviceHandle, unsigned int) const override { return {}; }
	unsigned int debugAttrsCount(scopy::iio::DeviceHandle) const override { return 0; }
	QString debugAttrName(scopy::iio::DeviceHandle, unsigned int) const override { return {}; }
	unsigned int buffersCount(scopy::iio::DeviceHandle) const override { return 1; }
	unsigned int bufferAttrsCount(scopy::iio::DeviceHandle, unsigned int) const override { return 0; }
	QString bufferAttrName(scopy::iio::DeviceHandle, unsigned int, unsigned int) const override { return {}; }
	scopy::iio::DeviceHandle getTrigger(scopy::iio::DeviceHandle) const override { return {}; }
	ssize_t sampleSize(scopy::iio::DeviceHandle, scopy::iio::ChannelsMaskHandle) const override { return 0; }

	scopy::Result<uint32_t> regRead(scopy::iio::DeviceHandle, uint32_t addr) override
	{
		calls.append(addr);
		if(addr == 0xdead) {
			return scopy::Unexpected{scopy::Error{-EIO, QStringLiteral("bad addr")}};
		}
		return regs.value(addr, 0);
	}
	scopy::Result<void> regWrite(scopy::iio::DeviceHandle, uint32_t addr, uint32_t val) override
	{
		calls.append(addr);
		if(addr == 0xdead) {
			return scopy::Unexpected{scopy::Error{-EIO, QStringLiteral("bad addr")}};
		}
		regs.insert(addr, val);
		return {};
	}
	scopy::Result<void> setTrigger(scopy::iio::DeviceHandle, scopy::iio::DeviceHandle) override { return {}; }
};

// Register leaves of a backend that is not IIO (another transport, say), with the default range. Each call
// suspends, as a real command does; at deleteAt the leaf deletes itself while the call runs.
class FakeLeafReader : public RegisterReader
{
public:
	using RegisterReader::RegisterReader;
	QHash<uint32_t, uint32_t> regs;
	std::optional<uint32_t> deleteAt;

	QCoro::Task<CommandResponse<uint32_t>> readAsync(uint32_t addr) override
	{
		// copies only: the leaf can be gone after the co_await
		const uint32_t value = regs.value(addr, 0);
		if(deleteAt == addr) {
			deleteLater();
		}
		co_await QCoro::sleepFor(std::chrono::milliseconds(1));
		co_return CommandResponse<uint32_t>(QUuid::createUuid(), value);
	}
	QCoro::Task<QVector<RegisterResponse<uint32_t>>> readRangeAsync(QVector<uint32_t> addrs) override
	{
		return readEach(this, std::move(addrs));
	}
};

class FakeLeafWriter : public RegisterWriter
{
public:
	using RegisterWriter::RegisterWriter;
	QHash<uint32_t, uint32_t> regs;
	std::optional<uint32_t> deleteAt;

	QCoro::Task<CommandResponse<void>> writeAsync(uint32_t addr, uint32_t value) override
	{
		regs.insert(addr, value);
		if(deleteAt == addr) {
			deleteLater();
		}
		co_await QCoro::sleepFor(std::chrono::milliseconds(1));
		co_return CommandResponse<void>(QUuid::createUuid());
	}
	QCoro::Task<QVector<RegisterResponse<void>>> writeRangeAsync(QVector<QPair<uint32_t, uint32_t>> values) override
	{
		return writeEach(this, std::move(values));
	}
};

} // namespace

class TstComponentRegister : public QObject
{
	Q_OBJECT
private Q_SLOTS:
	void writeThenReadBack();
	void readEmitsSucceeded();
	void failurePaths();
	void readRangeCarriesOn();
	void writeRangeCarriesOn();
	void emptyRange();
	void leafDeletedDuringRange();
	void leafDeletedWhileCommandRuns();
	void genericBaseDiscovery();
};

void TstComponentRegister::writeThenReadBack()
{
	PooledCmdExecutor exec(1);
	FakeDeviceOps ops;
	scopy::iio::DeviceHandle dh{reinterpret_cast<void *>(0x1)};

	IIORegisterWriter writer(&ops, dh, &exec);
	IIORegisterReader reader(&ops, dh, &exec);

	QVERIFY(QCoro::waitFor(writer.writeAsync(0x10, 0xabcd)));
	const auto r = QCoro::waitFor(reader.readAsync(0x10));
	QVERIFY(r);
	QCOMPARE(r.value(), 0xabcdu);
}

void TstComponentRegister::readEmitsSucceeded()
{
	PooledCmdExecutor exec(1);
	FakeDeviceOps ops;
	ops.regs.insert(0x20, 0x55);
	scopy::iio::DeviceHandle dh{reinterpret_cast<void *>(0x1)};

	IIORegisterReader reader(&ops, dh, &exec);
	QSignalSpy ok(&reader, &IIORegisterReader::readSucceeded);
	QVERIFY(QCoro::waitFor(reader.readAsync(0x20)));
	QCOMPARE(ok.count(), 1);
	QCOMPARE(ok.at(0).at(0).toUInt(), 0x20u);
	QCOMPARE(ok.at(0).at(1).toUInt(), 0x55u);
}

void TstComponentRegister::failurePaths()
{
	PooledCmdExecutor exec(1);
	FakeDeviceOps ops;
	scopy::iio::DeviceHandle dh{reinterpret_cast<void *>(0x1)};

	IIORegisterReader reader(&ops, dh, &exec);
	IIORegisterWriter writer(&ops, dh, &exec);
	QSignalSpy rfail(&reader, &IIORegisterReader::readFailed);
	QSignalSpy wfail(&writer, &IIORegisterWriter::writeFailed);

	QVERIFY(!QCoro::waitFor(reader.readAsync(0xdead)));
	QVERIFY(!QCoro::waitFor(writer.writeAsync(0xdead, 1)));
	QCOMPARE(rfail.count(), 1);
	QCOMPARE(wfail.count(), 1);
}

void TstComponentRegister::readRangeCarriesOn()
{
	PooledCmdExecutor exec(1);
	FakeDeviceOps ops;
	ops.regs.insert(0x1, 0x11);
	ops.regs.insert(0x5, 0x55);
	scopy::iio::DeviceHandle dh{reinterpret_cast<void *>(0x1)};
	IIORegisterReader reader(&ops, dh, &exec);
	QSignalSpy ok(&reader, &IIORegisterReader::readSucceeded);

	// not contiguous, a register twice, with a failing register in the middle
	const QVector<uint32_t> addrs{0x5, 0xdead, 0x1, 0x5};
	const auto results = QCoro::waitFor(reader.readRangeAsync(addrs));

	QCOMPARE(results.size(), 4);
	QCOMPARE(results[0].address, 0x5u);
	QVERIFY(results[0].response);
	QCOMPARE(results[0].response.value(), 0x55u);
	QCOMPARE(results[1].address, 0xdeadu);
	QVERIFY(!results[1].response);
	QCOMPARE(results[1].response.error().code, -EIO);
	QCOMPARE(results[2].address, 0x1u);
	QCOMPARE(results[2].response.value(), 0x11u);
	QCOMPARE(results[3].address, 0x5u);
	QCOMPARE(results[3].response.value(), 0x55u);
	// one command per register, each with its own id
	QVERIFY(!results[0].response.commandId().isNull());
	QVERIFY(results[0].response.commandId() != results[3].response.commandId());
	QCOMPARE(ops.calls, (QList<uint32_t>{0x5, 0xdead, 0x1, 0x5}));
	QCOMPARE(ok.count(), 3);
}

void TstComponentRegister::writeRangeCarriesOn()
{
	PooledCmdExecutor exec(1);
	FakeDeviceOps ops;
	scopy::iio::DeviceHandle dh{reinterpret_cast<void *>(0x1)};
	IIORegisterWriter writer(&ops, dh, &exec);

	const QVector<QPair<uint32_t, uint32_t>> values{{0x1, 0xa}, {0xdead, 0xb}, {0x3, 0xc}};
	const auto results = QCoro::waitFor(writer.writeRangeAsync(values));

	QCOMPARE(results.size(), 3);
	QCOMPARE(results[0].address, 0x1u);
	QVERIFY(results[0].response);
	QCOMPARE(results[1].address, 0xdeadu);
	QCOMPARE(results[1].response.error().code, -EIO);
	// the write after the failed one is still attempted
	QCOMPARE(results[2].address, 0x3u);
	QVERIFY(results[2].response);
	QCOMPARE(ops.regs.value(0x3), 0xcu);
	QCOMPARE(ops.calls, (QList<uint32_t>{0x1, 0xdead, 0x3}));
}

void TstComponentRegister::emptyRange()
{
	FakeLeafReader reader;
	FakeLeafWriter writer;
	QVERIFY(QCoro::waitFor(reader.readRangeAsync({})).isEmpty());
	QVERIFY(QCoro::waitFor(writer.writeRangeAsync({})).isEmpty());
}

// The default range never touches a deleted leaf: what is left gets -ENODEV, with the address and no command.
void TstComponentRegister::leafDeletedDuringRange()
{
	QPointer<FakeLeafReader> reader = new FakeLeafReader;
	reader->regs.insert(0x1, 0x11);
	reader->regs.insert(0x2, 0x22);
	reader->deleteAt = 0x2;
	const QVector<uint32_t> addrs{0x1, 0x2, 0x3};
	const auto read = QCoro::waitFor(reader->readRangeAsync(addrs));
	QVERIFY(!reader);
	QCOMPARE(read.size(), 3);
	QCOMPARE(read[0].response.value(), 0x11u);
	// the call that was running when the leaf went still answers
	QCOMPARE(read[1].response.value(), 0x22u);
	QCOMPARE(read[2].address, 0x3u);
	QCOMPARE(read[2].response.error().code, -ENODEV);
	QVERIFY(read[2].response.commandId().isNull());

	QPointer<FakeLeafWriter> writer = new FakeLeafWriter;
	writer->deleteAt = 0x1;
	const QVector<QPair<uint32_t, uint32_t>> values{{0x1, 0xa}, {0x2, 0xb}};
	const auto written = QCoro::waitFor(writer->writeRangeAsync(values));
	QVERIFY(!writer);
	QCOMPARE(written.size(), 2);
	QVERIFY(written[0].response);
	QCOMPARE(written[1].address, 0x2u);
	QCOMPARE(written[1].response.error().code, -ENODEV);
}

// An IIO leaf deleted while its command runs (a disconnect): the result still comes back, and the leaf's
// signals are not emitted on the freed object.
void TstComponentRegister::leafDeletedWhileCommandRuns()
{
	PooledCmdExecutor exec(1);
	FakeDeviceOps ops;
	ops.regs.insert(0x20, 0x55);
	scopy::iio::DeviceHandle dh{reinterpret_cast<void *>(0x1)};

	auto *reader = new IIORegisterReader(&ops, dh, &exec);
	auto read = reader->readAsync(0x20);
	delete reader;
	const auto r = QCoro::waitFor(std::move(read));
	QVERIFY(r);
	QCOMPARE(r.value(), 0x55u);

	auto *writer = new IIORegisterWriter(&ops, dh, &exec);
	auto write = writer->writeAsync(0xdead, 1);
	delete writer;
	QVERIFY(!QCoro::waitFor(std::move(write)));
}

// Consumers that do not know the backend find the leaves through the generic bases (or the
// capability tags) and read the widths from the properties.
void TstComponentRegister::genericBaseDiscovery()
{
	PooledCmdExecutor exec(1);
	FakeDeviceOps ops;
	ops.regs.insert(0x4, 0x9);
	scopy::iio::DeviceHandle dh{reinterpret_cast<void *>(0x1)};
	QObject dev;
	new IIORegisterReader(&ops, dh, &exec, &dev);
	new IIORegisterWriter(&ops, dh, &exec, &dev);

	auto *reader = dev.findChild<scopy::component::RegisterReader *>();
	auto *writer = dev.findChild<scopy::component::RegisterWriter *>();
	QVERIFY(reader);
	QVERIFY(writer);
	QCOMPARE(reader->property("addressBits").toInt(), 32);
	QCOMPARE(writer->property("valueBits").toInt(), 32);
	QVERIFY(reader->inherits("scopy::component::RegisterReader"));

	QSignalSpy ok(reader, &scopy::component::RegisterReader::readSucceeded);
	const auto r = QCoro::waitFor(reader->readAsync(0x4));
	QVERIFY(r);
	QCOMPARE(r.value(), 0x9u);
	QCOMPARE(ok.count(), 1);
	QVERIFY(QCoro::waitFor(writer->writeAsync(0x4, 0xa)));
	QCOMPARE(ops.regs.value(0x4), 0xau);
}

QTEST_MAIN(TstComponentRegister)
#include "tst_component_register.moc"
