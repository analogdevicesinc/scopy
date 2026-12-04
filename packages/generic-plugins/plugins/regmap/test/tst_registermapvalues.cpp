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

#include <component/backends/file/regmap/fileregisterreadstrategy.h>
#include <component/backends/file/regmap/fileregisterwritestrategy.h>

#include <QFile>
#include <QHash>
#include <QSet>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <qcoro/qcorotask.h>
#include <qcoro/qcorotimer.h>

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
	QList<QVector<uint32_t>> reads; // the addresses of every read call
};

RegisterData answer(FakeRegisters *regs, uint32_t address)
{
	if(regs->failing.contains(address)) {
		return RegisterData::failed(address, Error{-EIO, "bad address"});
	}
	return RegisterData::ok(address, regs->values.value(address));
}

class FakeReadStrategy : public IRegisterReadStrategy
{
public:
	explicit FakeReadStrategy(FakeRegisters *regs)
		: m_regs(regs)
	{}
	QCoro::Task<RegisterData> read(RegisterData data) override
	{
		const QVector<RegisterData> input{data};
		QVector<RegisterData> results = co_await readRange(input);
		co_return results.first();
	}
	QCoro::Task<QVector<RegisterData>> readRange(QVector<RegisterData> data) override
	{
		FakeRegisters *regs = m_regs;
		QVector<uint32_t> addresses;
		for(const RegisterData &d : data) {
			addresses.append(d.address);
		}
		regs->reads.append(addresses);
		if(regs->delay.count()) {
			co_await QCoro::sleepFor(regs->delay);
		}
		QVector<RegisterData> results;
		for(uint32_t address : addresses) {
			results.append(answer(regs, address));
		}
		co_return results;
	}

private:
	FakeRegisters *m_regs;
};

class FakeWriteStrategy : public IRegisterWriteStrategy
{
public:
	explicit FakeWriteStrategy(FakeRegisters *regs)
		: m_regs(regs)
	{}
	QCoro::Task<RegisterData> write(RegisterData data) override
	{
		const QVector<RegisterData> input{data};
		QVector<RegisterData> results = co_await writeRange(input);
		co_return results.first();
	}
	QCoro::Task<QVector<RegisterData>> writeRange(QVector<RegisterData> data) override
	{
		QVector<RegisterData> results;
		for(const RegisterData &d : data) {
			if(m_regs->failing.contains(d.address)) {
				results.append(RegisterData::failed(d.address, Error{-EIO, "bad address"}));
			} else {
				m_regs->values.insert(d.address, *d.value);
				results.append(RegisterData::ok(d.address, *d.value));
			}
		}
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
	void noStrategy();
	void fileStrategies();
	void errorText();
};

void TstRegisterMapValues::rangeRefreshesOnce()
{
	FakeRegisters regs;
	FakeReadStrategy reader(&regs);
	FakeWriteStrategy writer(&regs);
	RegisterMapValues values(&reader, &writer, "dev");

	QStringList events;
	connect(&values, &RegisterMapValues::dataChanged, this,
		[&events](QList<uint32_t> a) { events.append(QString("data %1").arg(a.size())); });
	connect(&values, &RegisterMapValues::pendingChanged, this,
		[&events](QList<uint32_t> a, bool p) { events.append(QString("pending %1 %2").arg(a.size()).arg(p)); });

	const QVector<RegisterData> results = QCoro::waitFor(values.readRange(0x0, 0xff));
	QCOMPARE(results.size(), 256);
	// one strategy call, one refresh, the value before the buttons
	QCOMPARE(regs.reads.size(), 1);
	QCOMPARE(events, (QStringList{"pending 256 1", "data 256", "pending 256 0"}));
}

void TstRegisterMapValues::errorIsStored()
{
	FakeRegisters regs;
	regs.values.insert(0x1, 0x11);
	regs.failing.insert(0x2);
	FakeReadStrategy reader(&regs);
	RegisterMapValues values(&reader, nullptr, "dev");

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
	FakeReadStrategy reader(&regs);
	RegisterMapValues values(&reader, nullptr, "dev");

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
	FakeReadStrategy reader(&regs);
	FakeWriteStrategy writer(&regs);
	RegisterMapValues values(&reader, &writer, "dev");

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
	FakeReadStrategy reader(&regs);
	FakeWriteStrategy writer(&regs);
	RegisterMapValues values(&reader, &writer, "dev");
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
	FakeReadStrategy reader(&regs);
	FakeWriteStrategy writer(&regs);
	RegisterMapValues values(&reader, &writer, "dev");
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
	FakeReadStrategy reader(&regs);
	FakeWriteStrategy writer(&regs);
	RegisterMapValues values(&reader, &writer, "dev");

	QCoro::waitFor(values.writeFromFile(path));
	// every line is written, in file order: the last value of 0x3 is on the device
	QCOMPARE(regs.values.value(0x3), 0x5u);
	QCOMPARE(regs.values.value(0x4), 0x2u);
	QCOMPARE(*values.get(0x3)->value, 0x5u);
}

void TstRegisterMapValues::writeOnlyHasNoReadBack()
{
	FakeRegisters regs;
	FakeWriteStrategy writer(&regs);
	RegisterMapValues values(nullptr, &writer, "dev");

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
	FakeReadStrategy reader(&regs);
	RegisterMapValues values(&reader, nullptr, "dev");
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
	FakeReadStrategy reader(&regs);
	RegisterMapValues values(&reader, nullptr, "dev");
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

void TstRegisterMapValues::noStrategy()
{
	RegisterMapValues values(nullptr, nullptr, "dev");
	const RegisterData r = QCoro::waitFor(values.read(0x1));
	QVERIFY(r.isError());
	QCOMPARE(r.error->code, -ENOTSUP);
	const RegisterData w = QCoro::waitFor(values.writeThenRead(0x1, 0x1));
	QCOMPARE(w.error->code, -ENOTSUP);
	QVERIFY(!values.get(0x1));
}

void TstRegisterMapValues::fileStrategies()
{
	// a device whose registers live in a file (Access::File): the real file pair, no fake
	QTemporaryDir dir;
	const QString path = dir.filePath("values.csv");
	QFile file(path);
	QVERIFY(file.open(QIODevice::WriteOnly));
	file.write("1,11\n");
	file.close();

	file::FileRegisterReadStrategy reader(path);
	file::FileRegisterWriteStrategy writer(path);
	RegisterMapValues values(&reader, &writer, "file");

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
