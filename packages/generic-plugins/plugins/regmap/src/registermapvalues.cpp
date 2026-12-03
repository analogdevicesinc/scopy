/*
 * Copyright (c) 2024 Analog Devices Inc.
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

#include "logging_categories.h"

#include <QFile>
#include <QSet>
#include <QStringList>

#include <component/backends/file/regmap/fileregisterwritestrategy.h>
#include <component/backends/file/regmap/registervaluesfile.h>
#include <pluginbase/statusbarmanager.h>
#include <qcoro/qcorotimer.h>

#include <cerrno>
#include <chrono>

using namespace scopy;
using namespace scopy::component;
using namespace scopy::regmap;

namespace {
constexpr std::chrono::milliseconds BUSY_POLL_INTERVAL{10};

QString hex(uint32_t address) { return QString("0x%1").arg(address, 0, 16); }

QVector<uint32_t> addressesOf(const QVector<RegisterData> &data)
{
	QVector<uint32_t> addresses;
	addresses.reserve(data.size());
	for(const RegisterData &d : data) {
		addresses.append(d.address);
	}
	return addresses;
}

QVector<RegisterData> toData(const QVector<uint32_t> &addresses)
{
	QVector<RegisterData> data;
	data.reserve(addresses.size());
	for(uint32_t address : addresses) {
		data.append(RegisterData{address});
	}
	return data;
}

QVector<RegisterData> failAll(const QVector<uint32_t> &addresses, const Error &error)
{
	QVector<RegisterData> results;
	results.reserve(addresses.size());
	for(uint32_t address : addresses) {
		results.append(RegisterData::failed(address, error));
	}
	return results;
}

// a range can name a register twice; the signals name it once
QList<uint32_t> unique(const QVector<uint32_t> &addresses)
{
	QList<uint32_t> out;
	QSet<uint32_t> seen;
	for(uint32_t address : addresses) {
		if(!seen.contains(address)) {
			seen.insert(address);
			out.append(address);
		}
	}
	return out;
}
} // namespace

RegisterMapValues::RegisterMapValues(IRegisterReadStrategy *reader, IRegisterWriteStrategy *writer,
				     const QString &deviceName, QObject *parent)
	: QObject(parent)
	, m_reader(reader)
	, m_writer(writer)
	, m_deviceName(deviceName)
{}

const RegisterData *RegisterMapValues::get(uint32_t address) const
{
	auto it = m_data.constFind(address);
	return it == m_data.constEnd() ? nullptr : &it.value();
}

QList<uint32_t> RegisterMapValues::addresses() const { return m_data.keys(); }

bool RegisterMapValues::isPending(uint32_t address) const { return m_before.contains(address); }

bool RegisterMapValues::isAnyPending(const QVector<uint32_t> &addresses) const
{
	for(uint32_t address : addresses) {
		if(m_before.contains(address)) {
			return true;
		}
	}
	return false;
}

bool RegisterMapValues::setPending(const QVector<uint32_t> &addresses)
{
	if(isAnyPending(addresses)) {
		return false;
	}
	const QList<uint32_t> pending = unique(addresses);
	for(uint32_t address : pending) {
		auto it = m_data.find(address);
		if(it == m_data.end()) {
			m_before.insert(address, std::nullopt);
			m_data.insert(address, RegisterData{address});
		} else {
			m_before.insert(address, it.value());
			it.value().status = RegisterAccessStatus::Pending;
		}
	}
	if(!pending.isEmpty()) {
		Q_EMIT pendingChanged(pending, true);
	}
	return true;
}

void RegisterMapValues::store(const QVector<RegisterData> &results)
{
	QVector<uint32_t> stored;
	for(const RegisterData &result : results) {
		if(result.status == RegisterAccessStatus::Pending) {
			continue;
		}
		// in place: the node keeps its address in memory
		m_data[result.address] = result;
		stored.append(result.address);
	}
	if(stored.isEmpty()) {
		return;
	}
	const QList<uint32_t> changed = unique(stored);
	QList<uint32_t> ended;
	for(uint32_t address : changed) {
		if(m_before.remove(address)) {
			ended.append(address);
		}
	}
	// the new value first, then the buttons
	Q_EMIT dataChanged(changed);
	if(!ended.isEmpty()) {
		Q_EMIT pendingChanged(ended, false);
	}
}

void RegisterMapValues::restore(const QVector<uint32_t> &addresses)
{
	QList<uint32_t> ended;
	for(uint32_t address : unique(addresses)) {
		auto before = m_before.find(address);
		if(before == m_before.end()) {
			continue;
		}
		if(before.value()) {
			m_data[address] = *before.value();
		} else {
			m_data.remove(address);
		}
		m_before.erase(before);
		ended.append(address);
	}
	if(!ended.isEmpty()) {
		Q_EMIT pendingChanged(ended, false);
	}
}

QString RegisterMapValues::errorText(const Error &error)
{
	QString text = error.errorString();
	// the positive code, as errorString() gives it when there is no message
	if(!error.message.isEmpty() && error.errorCode() != 0) {
		text += QString(" (%1)").arg(error.errorCode());
	}
	return text;
}

QCoro::Task<RegisterData> RegisterMapValues::read(uint32_t address)
{
	const QVector<uint32_t> addresses{address};
	QVector<RegisterData> results = co_await readAll(addresses, false);
	co_return results.first();
}

QCoro::Task<RegisterData> RegisterMapValues::readWhenIdle(uint32_t address)
{
	const QVector<uint32_t> addresses{address};
	QVector<RegisterData> results = co_await readAll(addresses, true);
	co_return results.first();
}

QCoro::Task<QVector<RegisterData>> RegisterMapValues::readRange(uint32_t start, uint32_t end, bool waitWhenBusy)
{
	if(end < start) {
		qWarning(CAT_REGMAP) << m_deviceName << "read range" << hex(start) << "-" << hex(end) << "is empty";
		co_return QVector<RegisterData>();
	}
	QVector<uint32_t> addresses;
	for(uint64_t address = start; address <= end; address++) {
		addresses.append(static_cast<uint32_t>(address));
	}
	co_return co_await readAll(addresses, waitWhenBusy);
}

QCoro::Task<QVector<RegisterData>> RegisterMapValues::readAll(QVector<uint32_t> addresses, bool waitWhenBusy)
{
	// the register map can be deleted while a call runs (disconnect, reconfigure)
	QPointer<RegisterMapValues> self(this);
	// A running call always ends and frees its registers. The wait polls instead of awaiting pendingChanged: a
	// signal await resumes queued, so another call could take the register in between, and it never resumes if
	// the values are deleted.
	while(waitWhenBusy && self && isAnyPending(addresses)) {
		co_await QCoro::sleepFor(BUSY_POLL_INTERVAL);
	}
	if(!self) {
		co_return failAll(addresses, Error{-ECANCELED, "register map deleted"});
	}

	// from here to the strategy call there is no suspension, so the registers are still free
	QPointer<IRegisterReadStrategy> reader = m_reader;
	if(!reader) {
		QVector<RegisterData> results = failAll(addresses, Error{-ENOTSUP, "no read strategy"});
		reportErrors("read", results);
		co_return results;
	}
	if(!setPending(addresses)) {
		qInfo(CAT_REGMAP) << m_deviceName << "register busy, read skipped:" << addresses;
		co_return failAll(addresses, Error{-EBUSY, "register busy"});
	}

	const QVector<RegisterData> request = toData(addresses);
	QVector<RegisterData> results;
	if(request.size() == 1) {
		results.append(co_await reader->read(request.first()));
	} else {
		results = co_await reader->readRange(request);
	}
	if(!self) {
		co_return results;
	}
	store(results);
	// no register stays pending, even if the strategy answered for fewer than it was asked
	restore(addresses);
	reportErrors("read", results);
	co_return results;
}

QCoro::Task<RegisterData> RegisterMapValues::writeThenRead(uint32_t address, uint32_t value)
{
	const QVector<RegisterData> values{RegisterData{address, value}};
	QVector<RegisterData> results = co_await writeAll(values, false);
	co_return results.first();
}

QCoro::Task<RegisterData> RegisterMapValues::writeThenReadWhenIdle(uint32_t address, uint32_t value)
{
	const QVector<RegisterData> values{RegisterData{address, value}};
	QVector<RegisterData> results = co_await writeAll(values, true);
	co_return results.first();
}

QCoro::Task<QVector<RegisterData>> RegisterMapValues::writeAll(QVector<RegisterData> values, bool waitWhenBusy)
{
	QPointer<RegisterMapValues> self(this);
	const QVector<uint32_t> addresses = addressesOf(values);
	while(waitWhenBusy && self && isAnyPending(addresses)) {
		co_await QCoro::sleepFor(BUSY_POLL_INTERVAL);
	}
	if(!self) {
		co_return failAll(addresses, Error{-ECANCELED, "register map deleted"});
	}

	QPointer<IRegisterWriteStrategy> writer = m_writer;
	QPointer<IRegisterReadStrategy> reader = m_reader;
	if(!writer) {
		QVector<RegisterData> results = failAll(addresses, Error{-ENOTSUP, "no write strategy"});
		reportErrors("write", results);
		co_return results;
	}
	// the registers stay pending until the read-back is stored
	if(!setPending(addresses)) {
		qInfo(CAT_REGMAP) << m_deviceName << "register busy, write skipped:" << addresses;
		co_return failAll(addresses, Error{-EBUSY, "register busy"});
	}

	QVector<RegisterData> written;
	if(values.size() == 1) {
		written.append(co_await writer->write(values.first()));
	} else {
		written = co_await writer->writeRange(values);
	}
	if(!self) {
		co_return written;
	}

	// a write isn't stored: each register written Ok is read back, when there is a read strategy
	QVector<uint32_t> writtenOk;
	for(const RegisterData &w : std::as_const(written)) {
		if(w.isOk()) {
			writtenOk.append(w.address);
		}
	}
	if(reader && !writtenOk.isEmpty()) {
		const QVector<RegisterData> request = toData(writtenOk);
		QVector<RegisterData> readResults;
		if(request.size() == 1) {
			readResults.append(co_await reader->read(request.first()));
		} else {
			readResults = co_await reader->readRange(request);
		}
		if(!self) {
			co_return written;
		}
		store(readResults);
		reportErrors("read", readResults);
	}
	// what wasn't read back goes back to what it was: the failed writes, or all of them with no read strategy
	restore(addresses);
	reportErrors("write", written);
	co_return written;
}

QCoro::Task<void> RegisterMapValues::writeFromFile(QString path, bool waitWhenBusy)
{
	const auto entries = file::RegisterValuesFile(path).readAll();
	if(!entries) {
		StatusBarManager::pushMessage("Register map " + m_deviceName + ": " + errorText(entries.error()));
		co_return;
	}
	// every line, in file order, which can matter on a device; the addresses don't have to be contiguous
	QVector<RegisterData> values;
	for(const auto &entry : entries.value()) {
		values.append(RegisterData{entry.first, entry.second});
	}
	if(values.isEmpty()) {
		co_return;
	}
	co_await writeAll(values, waitWhenBusy);
}

QCoro::Task<void> RegisterMapValues::dump(QString path, std::optional<QPair<uint32_t, uint32_t>> readFirst)
{
	QPointer<RegisterMapValues> self(this);
	if(readFirst) {
		// the file gets the values just read, not the ones from before
		co_await readRange(readFirst->first, readFirst->second);
		if(!self) {
			co_return;
		}
	}

	// the Ok values only, in address order: an error or a register never read has no value to dump
	QVector<RegisterData> entries;
	for(uint32_t address : addresses()) {
		const RegisterData *entry = get(address);
		if(entry && entry->value && entry->status != RegisterAccessStatus::Error) {
			entries.append(RegisterData{address, *entry->value});
		}
	}

	// a new file each time; the file write strategy then appends every value as a new line
	QFile file(path);
	if(!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		StatusBarManager::pushMessage("Can't open file!", 3000);
		co_return;
	}
	file.close();
	if(entries.isEmpty()) {
		co_return;
	}
	file::FileRegisterWriteStrategy writer(path);
	const QVector<RegisterData> results = co_await writer.writeRange(entries);
	if(!self) {
		co_return;
	}
	reportErrors("dump", results);
}

void RegisterMapValues::reportErrors(const QString &operation, const QVector<RegisterData> &results)
{
	QStringList failed;
	const RegisterData *firstFailed = nullptr;
	for(const RegisterData &r : results) {
		if(r.isError()) {
			failed.append(hex(r.address));
			if(!firstFailed) {
				firstFailed = &r;
			}
		}
	}
	if(!firstFailed) {
		return;
	}
	QString message;
	if(results.size() == 1) {
		message = QString("Register map %1 %2: %3")
				  .arg(m_deviceName, hex(firstFailed->address),
				       errorText(firstFailed->error.value_or(Error{})));
	} else {
		message = QString("Register map %1: the %2 failed for the following registers: %3")
				  .arg(m_deviceName, operation, failed.join(", "));
	}
	qWarning(CAT_REGMAP) << message;
	StatusBarManager::pushMessage(message);
}
