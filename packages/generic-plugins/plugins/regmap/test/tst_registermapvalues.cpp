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

#include "registermapvalues.hpp"

#include "file/fileregisterreader.hpp"
#include "file/fileregisterwriter.hpp"

#include <QFile>
#include <QHash>
#include <QPointer>
#include <QSet>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <qcoro/qcorotask.h>
#include <qcoro/qcorotimer.h>
#include <QUuid>

#include <cerrno>
#include <chrono>

using namespace scopy;
using namespace scopy::component;
using namespace scopy::regmap;

namespace {
// A device in memory. Failing addresses answer -EIO; a delay keeps a call running.
struct FakeRegisters
{
	QHash<uint32_t, uint32_t> values;
	QSet<uint32_t> failing;
	std::chrono::milliseconds delay{0};
	QList<QVector<uint32_t>> reads;	    // the device addresses of every read call
	QList<QVector<uint32_t>> writes;    // the device addresses of every write call
	QPointer<QObject> deleteDuringRead; // deleted while the next read runs
};

CommandResponse<uint32_t> answer(FakeRegisters *regs, uint32_t address)
{
	if(regs->failing.contains(address)) {
		return CommandResponse<uint32_t>(QUuid(), Unexpected{Error{-EIO, "bad address"}});
	}
	return CommandResponse<uint32_t>(QUuid(), regs->values.value(address));
}

// a single read or a range is one call; both only use copies after the co_await, as the contract says
class FakeReader : public RegisterReader
{
public:
	explicit FakeReader(FakeRegisters *regs)
		: m_regs(regs)
	{}
	QCoro::Task<CommandResponse<uint32_t>> readAsync(uint32_t addr) override
	{
		const QVector<uint32_t> addrs{addr};
		QVector<RegisterResponse<uint32_t>> results = co_await readRangeAsync(addrs);
		co_return results.first().response;
	}
	QCoro::Task<QVector<RegisterResponse<uint32_t>>> readRangeAsync(QVector<uint32_t> addrs) override
	{
		FakeRegisters *regs = m_regs;
		regs->reads.append(addrs);
		if(regs->deleteDuringRead) {
			regs->deleteDuringRead->deleteLater();
		}
		if(regs->delay.count()) {
			co_await QCoro::sleepFor(regs->delay);
		}
		QVector<RegisterResponse<uint32_t>> results;
		for(uint32_t addr : std::as_const(addrs)) {
			results.append(RegisterResponse<uint32_t>{addr, answer(regs, addr)});
		}
		co_return results;
	}

private:
	FakeRegisters *m_regs;
};

class FakeWriter : public RegisterWriter
{
public:
	explicit FakeWriter(FakeRegisters *regs)
		: m_regs(regs)
	{}
	QCoro::Task<CommandResponse<void>> writeAsync(uint32_t addr, uint32_t value) override
	{
		const QVector<QPair<uint32_t, uint32_t>> values{{addr, value}};
		QVector<RegisterResponse<void>> results = co_await writeRangeAsync(values);
		co_return results.first().response;
	}
	QCoro::Task<QVector<RegisterResponse<void>>> writeRangeAsync(QVector<QPair<uint32_t, uint32_t>> values) override
	{
		QVector<uint32_t> addrs;
		QVector<RegisterResponse<void>> results;
		for(const auto &[addr, value] : std::as_const(values)) {
			addrs.append(addr);
			if(m_regs->failing.contains(addr)) {
				results.append(RegisterResponse<void>{
					addr, CommandResponse<void>(QUuid(), Unexpected{Error{-EIO, "bad address"}})});
			} else {
				m_regs->values.insert(addr, value);
				results.append(RegisterResponse<void>{addr, CommandResponse<void>(QUuid())});
			}
		}
		m_regs->writes.append(addrs);
		co_return results;
	}

private:
	FakeRegisters *m_regs;
};

QString readText(const QString &path)
{
	QFile file(path);
	if(!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
		return {};
	}
	return QString::fromUtf8(file.readAll());
}
} // namespace

class TstRegisterMapValues : public QObject
{
	Q_OBJECT
private Q_SLOTS:
	void rangeRefreshesOnce();
	void errorIsStored();
	void pendingRegisterIsSkipped();
	void writeIsReadBack();
	void failedWriteRestores();
	void partialWriteFromFile();
	void writeFromFileKeepsEveryLine();
	void writeOnlyHasNoReadBack();
	void dumpWritesOkEntries();
	void dumpReplacesTheFile();
	void noReaderOrWriter();
	void fileLeaves();
	void addressSpaceGoesToTheDeviceOnly();
	void valuesDeletedWhileReading();
	void errorText();
};

void TstRegisterMapValues::rangeRefreshesOnce()
{
	FakeRegisters regs;
	FakeReader reader(&regs);
	FakeWriter writer(&regs);
	RegisterMapValues values({&reader, &writer}, "dev");

	QStringList events;
	connect(&values, &RegisterMapValues::dataChanged, this,
		[&events](QList<uint32_t> a) { events.append(QString("data %1").arg(a.size())); });
	connect(&values, &RegisterMapValues::pendingChanged, this,
		[&events](QList<uint32_t> a, bool p) { events.append(QString("pending %1 %2").arg(a.size()).arg(p)); });

	const QVector<RegisterData> results = QCoro::waitFor(values.readRange(0x0, 0xff));
	QCOMPARE(results.size(), 256);
	// one range call, one refresh, the value before the buttons
	QCOMPARE(regs.reads.size(), 1);
	QCOMPARE(events, (QStringList{"pending 256 1", "data 256", "pending 256 0"}));
}

void TstRegisterMapValues::errorIsStored()
{
	FakeRegisters regs;
	regs.values.insert(0x1, 0x11);
	regs.failing.insert(0x2);
	FakeReader reader(&regs);
	RegisterMapValues values({&reader, nullptr}, "dev");

	QCoro::waitFor(values.readRange(0x1, 0x3));
	const RegisterData *ok = values.get(0x1);
	QVERIFY(ok && ok->isOk());
	QCOMPARE(*ok->value, 0x11u);
	const RegisterData *err = values.get(0x2);
	QVERIFY(err && err->isError());
	QVERIFY(!err->value);
	QCOMPARE(err->error->code, -EIO);
	QVERIFY(!values.isPending(0x2));
}

void TstRegisterMapValues::pendingRegisterIsSkipped()
{
	FakeRegisters regs;
	regs.values.insert(0x1, 0x11);
	regs.delay = std::chrono::milliseconds(50);
	FakeReader reader(&regs);
	RegisterMapValues values({&reader, nullptr}, "dev");

	// QCoro tasks start right away: the first read is running
	QCoro::Task<RegisterData> running = values.read(0x1);
	QVERIFY(values.isPending(0x1));
	// a pending entry with no earlier value has no value
	QVERIFY(!values.get(0x1)->value);

	const RegisterData skipped = QCoro::waitFor(values.read(0x1));
	QVERIFY(skipped.isError());
	QCOMPARE(skipped.error->code, -EBUSY);
	// the JS path waits for it, then runs
	const RegisterData waited = QCoro::waitFor(values.readWhenIdle(0x1));
	QVERIFY(waited.isOk());
	QVERIFY(QCoro::waitFor(running).isOk());
	QCOMPARE(regs.reads.size(), 2);
	QVERIFY(!values.isPending(0x1));
}

void TstRegisterMapValues::writeIsReadBack()
{
	FakeRegisters regs;
	FakeReader reader(&regs);
	FakeWriter writer(&regs);
	RegisterMapValues values({&reader, &writer}, "dev");

	const RegisterData w = QCoro::waitFor(values.writeThenRead(0x5, 0x33));
	QVERIFY(w.isOk());
	QCOMPARE(regs.reads.size(), 1);
	QCOMPARE(*values.get(0x5)->value, 0x33u);
	QVERIFY(!values.isPending(0x5));
}

void TstRegisterMapValues::failedWriteRestores()
{
	FakeRegisters regs;
	regs.values.insert(0x9, 0x1);
	FakeReader reader(&regs);
	FakeWriter writer(&regs);
	RegisterMapValues values({&reader, &writer}, "dev");
	QCoro::waitFor(values.read(0x9));

	regs.failing.insert(0x9);
	QSignalSpy data(&values, &RegisterMapValues::dataChanged);
	const RegisterData w = QCoro::waitFor(values.writeThenRead(0x9, 0x2));
	QVERIFY(w.isError());
	// no read-back, the entry is as before
	QCOMPARE(data.count(), 0);
	QCOMPARE(regs.reads.size(), 1);
	const RegisterData *entry = values.get(0x9);
	QVERIFY(entry->isOk());
	QCOMPARE(*entry->value, 0x1u);
	QVERIFY(!values.isPending(0x9));
}

void TstRegisterMapValues::partialWriteFromFile()
{
	QTemporaryDir dir;
	const QString path = dir.filePath("values.csv");
	QFile file(path);
	QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
	file.write("0x5,0xc\n0x2,0xb\n0x1,0xa\n");
	file.close();

	FakeRegisters regs;
	regs.failing.insert(0x2);
	FakeReader reader(&regs);
	FakeWriter writer(&regs);
	RegisterMapValues values({&reader, &writer}, "dev");
	QSignalSpy data(&values, &RegisterMapValues::dataChanged);

	QCoro::waitFor(values.writeFromFile(path));
	// one read-back, of the registers written Ok, in file order
	QCOMPARE(regs.reads, (QList<QVector<uint32_t>>{{0x5, 0x1}}));
	QCOMPARE(data.count(), 1);
	QCOMPARE(*values.get(0x5)->value, 0xcu);
	QCOMPARE(*values.get(0x1)->value, 0xau);
	// the failed write goes back to never read
	QVERIFY(!values.get(0x2));
	QVERIFY(!values.isAnyPending({0x1, 0x2, 0x5}));
}

void TstRegisterMapValues::writeFromFileKeepsEveryLine()
{
	QTemporaryDir dir;
	const QString path = dir.filePath("values.csv");
	QFile file(path);
	QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
	// both line formats, and an address written twice
	file.write("3,1\n0x4,0x2\n3,5\n");
	file.close();

	FakeRegisters regs;
	FakeReader reader(&regs);
	FakeWriter writer(&regs);
	RegisterMapValues values({&reader, &writer}, "dev");

	QCoro::waitFor(values.writeFromFile(path));
	// every line is written, in file order: the last value of 0x3 is on the device
	QCOMPARE(regs.values.value(0x3), 0x5u);
	QCOMPARE(regs.values.value(0x4), 0x2u);
	QCOMPARE(*values.get(0x3)->value, 0x5u);
}

void TstRegisterMapValues::writeOnlyHasNoReadBack()
{
	FakeRegisters regs;
	FakeWriter writer(&regs);
	RegisterMapValues values({nullptr, &writer}, "dev");

	const RegisterData w = QCoro::waitFor(values.writeThenRead(0x5, 0x33));
	QVERIFY(w.isOk());
	QCOMPARE(regs.values.value(0x5), 0x33u);
	QCOMPARE(regs.reads.size(), 0);
	// nothing was read, so nothing is stored
	QVERIFY(!values.get(0x5));
	QVERIFY(!values.isPending(0x5));
}

void TstRegisterMapValues::dumpWritesOkEntries()
{
	FakeRegisters regs;
	regs.values.insert(0x1, 0xab);
	regs.values.insert(0x10, 0x5);
	regs.failing.insert(0x2);
	FakeReader reader(&regs);
	RegisterMapValues values({&reader, nullptr}, "dev");
	QCoro::waitFor(values.read(0x10));

	QTemporaryDir dir;
	const QString path = dir.filePath("dump.csv");
	QCoro::waitFor(values.dump(path, qMakePair(0x1u, 0x2u)));
	// the Ok values in address order, "<address>,<value>" in hex with no prefix or padding
	QCOMPARE(readText(path), QString("1,ab\n10,5\n"));
}

void TstRegisterMapValues::dumpReplacesTheFile()
{
	FakeRegisters regs;
	regs.values.insert(0x7, 0x1);
	FakeReader reader(&regs);
	RegisterMapValues values({&reader, nullptr}, "dev");
	QCoro::waitFor(values.read(0x7));

	QTemporaryDir dir;
	const QString path = dir.filePath("dump.csv");
	QFile old(path);
	QVERIFY(old.open(QIODevice::WriteOnly | QIODevice::Text));
	old.write("0x007,0xff\n0x009,0x01\n");
	old.close();

	QCoro::waitFor(values.dump(path));
	QCOMPARE(readText(path), QString("7,1\n"));
}

void TstRegisterMapValues::noReaderOrWriter()
{
	RegisterMapValues values({nullptr, nullptr}, "dev");
	const RegisterData r = QCoro::waitFor(values.read(0x1));
	QVERIFY(r.isError());
	QCOMPARE(r.error->code, -ENOTSUP);
	const RegisterData w = QCoro::waitFor(values.writeThenRead(0x1, 0x1));
	QCOMPARE(w.error->code, -ENOTSUP);
	QVERIFY(!values.get(0x1));
}

void TstRegisterMapValues::fileLeaves()
{
	// a device whose registers live in a file (Access::File): the real file pair, no fake
	QTemporaryDir dir;
	const QString path = dir.filePath("values.csv");
	QFile file(path);
	QVERIFY(file.open(QIODevice::WriteOnly));
	file.write("1,11\n");
	file.close();

	file::FileRegisterReader reader(path);
	file::FileRegisterWriter writer(path);
	RegisterMapValues values({&reader, &writer}, "file");

	const RegisterData inFile = QCoro::waitFor(values.read(0x1));
	QVERIFY(inFile.isOk());
	QCOMPARE(*inFile.value, 0x11u);

	// an address with no line in the file
	const RegisterData missing = QCoro::waitFor(values.read(0x2));
	QVERIFY(missing.isError());
	QCOMPARE(missing.error->code, -ENOENT);

	// a write goes to the file and is read back from it
	const RegisterData written = QCoro::waitFor(values.writeThenRead(0x2, 0x22));
	QVERIFY(written.isOk());
	QCOMPARE(*values.get(0x2)->value, 0x22u);
	QCOMPARE(readText(path), QString("1,11\n2,22\n"));
}

void TstRegisterMapValues::addressSpaceGoesToTheDeviceOnly()
{
	constexpr uint32_t AXI = 0x80000000;
	FakeRegisters regs;
	regs.values.insert(AXI | 0x4, 0x44);
	regs.values.insert(AXI | 0x5, 0x55);
	FakeReader reader(&regs);
	FakeWriter writer(&regs);
	RegisterMapValues values({&reader, &writer, AXI}, "dev");

	// a single read and a range: the device sees the space, the values keep the template address
	const RegisterData one = QCoro::waitFor(values.read(0x4));
	QCOMPARE(one.address, 0x4u);
	QCOMPARE(*one.value, 0x44u);
	const QVector<RegisterData> range = QCoro::waitFor(values.readRange(0x4, 0x5));
	QCOMPARE(range.size(), 2);
	QCOMPARE(range[1].address, 0x5u);
	QCOMPARE(*range[1].value, 0x55u);
	QVERIFY(values.get(0x5));
	QVERIFY(!values.get(AXI | 0x5));

	// a write and its read-back
	const RegisterData w = QCoro::waitFor(values.writeThenRead(0x8, 0x1));
	QCOMPARE(w.address, 0x8u);
	QVERIFY(w.isOk());
	QCOMPARE(*w.value, 0x1u);
	QCOMPARE(regs.values.value(AXI | 0x8), 0x1u);
	QCOMPARE(*values.get(0x8)->value, 0x1u);

	QCOMPARE(regs.reads, (QList<QVector<uint32_t>>{{AXI | 0x4}, {AXI | 0x4, AXI | 0x5}, {AXI | 0x8}}));
	QCOMPARE(regs.writes, (QList<QVector<uint32_t>>{{AXI | 0x8}}));
}

void TstRegisterMapValues::valuesDeletedWhileReading()
{
	FakeRegisters regs;
	regs.values.insert(0x1, 0x11);
	regs.delay = std::chrono::milliseconds(10);
	FakeReader reader(&regs);
	QPointer<RegisterMapValues> values = new RegisterMapValues({&reader, nullptr}, "dev");
	regs.deleteDuringRead = values.data();

	// the call still answers, and nothing is stored on the deleted values
	const RegisterData r = QCoro::waitFor(values->read(0x1));
	QVERIFY(!values);
	QVERIFY(r.isOk());
	QCOMPARE(*r.value, 0x11u);
}

void TstRegisterMapValues::errorText()
{
	// the text of the tooltip, the status bar and the JS API
	QCOMPARE(RegisterMapValues::errorText(Error{-ENOENT, "no value for address 0x7"}),
		 QString("no value for address 0x7 (2)"));
	// no message: the errno text, no code added
	const Error noMessage{-EIO, ""};
	QCOMPARE(RegisterMapValues::errorText(noMessage), noMessage.errorString());
}

QTEST_MAIN(TstRegisterMapValues)
#include "tst_registermapvalues.moc"
