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

#ifndef REGISTERMAPVALUES_HPP
#define REGISTERMAPVALUES_HPP

#include "registeraccess.hpp"
#include "registerdata.hpp"
#include "scopy-regmap_export.h"

#include <QHash>
#include <QList>
#include <QMap>
#include <QObject>
#include <QPair>
#include <QPointer>
#include <QString>
#include <QVector>

#include <qcoro/qcorotask.h>

#include <optional>

namespace scopy::regmap {

// The register values of one device and every call that changes them: one call per register at a time, the
// write read back, ranges, write from file and the dump, with the errors in the status bar.
// The reader and writer belong to someone else: they are only held, and can be gone (a missing leaf fails the
// call). The address space is OR-ed into every device call; the values keep the template address.
// The values are the latest results, not the live ones: to get a fresh value, read the register.
class SCOPY_REGMAP_EXPORT RegisterMapValues : public QObject
{
	Q_OBJECT
public:
	RegisterMapValues(const RegisterAccess &access, const QString &deviceName, QObject *parent = nullptr);

	// nullptr if the register was never read and isn't pending. The entry is updated in place: use it, don't
	// keep it.
	const RegisterData *get(uint32_t address) const;
	// every address that has an entry, in address order
	QList<uint32_t> addresses() const;
	bool isPending(uint32_t address) const;
	bool isAnyPending(const QVector<uint32_t> &addresses) const;

	// A pending register gets no other call: these skip it (logged) and return Error -EBUSY.
	// The WhenIdle / waitWhenBusy variants (the JS API) wait until it is free, then run.
	QCoro::Task<RegisterData> read(uint32_t address);
	QCoro::Task<RegisterData> readWhenIdle(uint32_t address);
	// from start to end, in one range call
	QCoro::Task<QVector<RegisterData>> readRange(uint32_t start, uint32_t end, bool waitWhenBusy = false);
	// returns the write's results; only the read-back is stored
	QCoro::Task<RegisterData> writeThenRead(uint32_t address, uint32_t value);
	QCoro::Task<RegisterData> writeThenReadWhenIdle(uint32_t address, uint32_t value);
	// every "<address>,<value>" line of the file, in file order, in one range write
	QCoro::Task<void> writeFromFile(QString path, bool waitWhenBusy = false);
	// a new file with the Ok values, in address order; with readFirst, that range is read first
	QCoro::Task<void> dump(QString path, std::optional<QPair<uint32_t, uint32_t>> readFirst = std::nullopt);

	// "<message> (<code>)", as in the status bar
	static QString errorText(const scopy::Error &error);

Q_SIGNALS:
	// a read result (Ok or Error) was stored for these registers
	void dataChanged(QList<uint32_t> addresses);
	// these registers started (true) or stopped (false) waiting for a call
	void pendingChanged(QList<uint32_t> addresses, bool pending);

private:
	// false, and nothing changed, if any of them is already pending. The entries keep their value and error;
	// their status becomes Pending.
	bool setPending(const QVector<uint32_t> &addresses);
	// read results only (Ok or Error): dataChanged, then pendingChanged(false)
	void store(const QVector<RegisterData> &results);
	// a call that stored nothing (a failed write, no read-back): the pending entries go back to what they were
	void restore(const QVector<uint32_t> &addresses);

	QCoro::Task<QVector<RegisterData>> readAll(QVector<uint32_t> addresses, bool waitWhenBusy);
	QCoro::Task<QVector<RegisterData>> writeAll(QVector<QPair<uint32_t, uint32_t>> values, bool waitWhenBusy);
	void reportErrors(const QString &operation, const QVector<RegisterData> &results);

	QPointer<component::RegisterReader> m_reader;
	QPointer<component::RegisterWriter> m_writer;
	uint32_t m_addressSpace;
	QString m_deviceName;
	// QMap nodes don't move when other addresses are added, so get() stays valid
	QMap<uint32_t, RegisterData> m_data;
	// the entry each pending register had before its call; nullopt: it had none
	QHash<uint32_t, std::optional<RegisterData>> m_before;
};

} // namespace scopy::regmap

#endif // REGISTERMAPVALUES_HPP
