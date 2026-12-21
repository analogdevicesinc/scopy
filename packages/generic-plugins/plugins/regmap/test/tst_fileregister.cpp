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

#include "file/fileregisteraccess.hpp"
#include "file/fileregisterreader.hpp"
#include "file/fileregisterwriter.hpp"

#include <QFile>
#include <QPointer>
#include <QTemporaryDir>
#include <QTest>
#include <qcoro/qcorotask.h>

#include <cerrno>

using namespace scopy;
using namespace scopy::component;
using namespace scopy::regmap;
using namespace scopy::regmap::file;

namespace {
void writeText(const QString &path, const QString &text)
{
	QFile file(path);
	QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate));
	file.write(text.toUtf8());
}

QString readText(const QString &path)
{
	QFile file(path);
	if(!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
		return {};
	}
	return QString::fromUtf8(file.readAll());
}
} // namespace

class TstFileRegister : public QObject
{
	Q_OBJECT
private Q_SLOTS:
	void readRangeFromFile();
	void singleRead();
	void writeRangeInOrder();
	void newLinesPlainFormat();
	void rewriteKeepsPlainFormat();
	void missingFile();
	void leavesPerPath();

private:
	QTemporaryDir m_dir;
};

void TstFileRegister::readRangeFromFile()
{
	const QString path = m_dir.filePath("read.csv");
	writeText(path, "# comment\n0x01,0x0A\n5,ff\n0x01,0x0B\n");
	FileRegisterReader reader(path);

	const QVector<uint32_t> addrs{0x5, 0x7, 0x1};
	const auto results = QCoro::waitFor(reader.readRangeAsync(addrs));
	QCOMPARE(results.size(), 3);
	QCOMPARE(results[0].address, 0x5u);
	QCOMPARE(results[0].response.value(), 0xffu);
	QCOMPARE(results[1].address, 0x7u);
	QVERIFY(!results[1].response);
	QCOMPARE(results[1].response.error().code, -ENOENT);
	// the first line of an address wins
	QCOMPARE(results[2].address, 0x1u);
	QCOMPARE(results[2].response.value(), 0xau);
	// no command runs for a file
	QVERIFY(results[0].response.commandId().isNull());
}

void TstFileRegister::singleRead()
{
	const QString path = m_dir.filePath("single.csv");
	writeText(path, "0x01,0x0A\n0x01,0x0B\n");
	FileRegisterReader reader(path);

	const auto r = QCoro::waitFor(reader.readAsync(0x1));
	QVERIFY(r);
	QCOMPARE(r.value(), 0xau);
	const auto missing = QCoro::waitFor(reader.readAsync(0x2));
	QCOMPARE(missing.error().code, -ENOENT);
}

void TstFileRegister::writeRangeInOrder()
{
	const QString path = m_dir.filePath("write.csv");
	writeText(path, "0x001,0x00000001\n");
	FileRegisterWriter writer(path);

	const QVector<QPair<uint32_t, uint32_t>> values{{0x1, 0x2}, {0x9, 0x3}, {0x1, 0x4}};
	const auto results = QCoro::waitFor(writer.writeRangeAsync(values));
	QCOMPARE(results.size(), 3);
	QCOMPARE(results[1].address, 0x9u);
	for(const auto &r : results) {
		QVERIFY(r.response);
	}
	// the replaced line keeps its format, a new line is "5,af"; the last write of an address wins
	QCOMPARE(readText(path), QString("0x001,0x00000004\n9,3\n"));
}

// a register dump: new lines in an empty file are "<address>,<value>" in hex, no prefix, no padding
void TstFileRegister::newLinesPlainFormat()
{
	const QString path = m_dir.filePath("dump.csv");
	writeText(path, "");
	FileRegisterWriter writer(path);

	const QVector<QPair<uint32_t, uint32_t>> values{{0x5, 0xaf}, {0x10, 0x1}};
	const auto results = QCoro::waitFor(writer.writeRangeAsync(values));
	QCOMPARE(results.size(), 2);
	QVERIFY(results[0].response && results[1].response);
	QCOMPARE(readText(path), QString("5,af\n10,1\n"));
}

void TstFileRegister::rewriteKeepsPlainFormat()
{
	const QString path = m_dir.filePath("plain.csv");
	writeText(path, "5,ff\n");
	FileRegisterWriter writer(path);

	QVERIFY(QCoro::waitFor(writer.writeAsync(0x5, 0x1)));
	QCOMPARE(readText(path), QString("5,1\n"));
}

void TstFileRegister::missingFile()
{
	const QString path = m_dir.filePath("missing.csv");
	FileRegisterReader reader(path);
	FileRegisterWriter writer(path);

	const QVector<uint32_t> addrs{0x1, 0x2};
	const auto r = QCoro::waitFor(reader.readRangeAsync(addrs));
	QCOMPARE(r.size(), 2);
	QVERIFY(!r[0].response && !r[1].response);
	QCOMPARE(r[0].response.error().code, -EIO);
	QCOMPARE(r[1].address, 0x2u);
	const auto w = QCoro::waitFor(writer.writeAsync(0x1, 0x1));
	QVERIFY(!w);
	QCOMPARE(w.error().code, -EIO);
}

void TstFileRegister::leavesPerPath()
{
	const QString a = m_dir.filePath("a.csv");
	const QString b = m_dir.filePath("b.csv");
	QObject owner;
	const RegisterAccess first = fileRegisterAccess(a, &owner);
	QVERIFY(first.reader && first.writer);
	QCOMPARE(first.addressSpace, 0u);
	const RegisterAccess again = fileRegisterAccess(a, &owner);
	QCOMPARE(again.reader.data(), first.reader.data());
	QCOMPARE(again.writer.data(), first.writer.data());
	const RegisterAccess other = fileRegisterAccess(b, &owner);
	QVERIFY(other.reader && other.reader != first.reader);
	QVERIFY(!fileRegisterAccess(QString(), &owner).reader);
	QVERIFY(!fileRegisterAccess(a, nullptr).reader);
	// the pair goes with its owner
	QPointer<RegisterReader> reader = first.reader;
	{
		QObject shortLived;
		reader = fileRegisterAccess(a, &shortLived).reader;
		QVERIFY(reader && reader != first.reader);
	}
	QVERIFY(!reader);
}

QTEST_MAIN(TstFileRegister)
#include "tst_fileregister.moc"
