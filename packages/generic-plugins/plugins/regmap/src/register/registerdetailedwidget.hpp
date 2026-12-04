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

#ifndef REGISTERDETAILEDWIDGET_HPP
#define REGISTERDETAILEDWIDGET_HPP

#include <QWidget>

class QLabel;
namespace scopy::regmap {
class RegisterModel;
class BitFieldModel;
class BitFieldDetailedWidget;

class RegisterDetailedWidget : public QWidget
{
	Q_OBJECT
public:
	// readOnly: the bitfields are shown, not edited, and never change the register value
	explicit RegisterDetailedWidget(RegisterModel *regModel, bool readOnly = false, QWidget *parent = nullptr);

	void updateBitFieldsValue(uint32_t value);
	// the latest read failed: no read value on any bitfield
	void clearBitFieldsValue();
	QString getBitFieldsValue();

private:
	QVector<BitFieldDetailedWidget *> *bitFieldList;
	int regWidth;

Q_SIGNALS:
	void bitFieldValueChanged(QString value);
};
} // namespace scopy::regmap

#endif // REGISTERDETAILEDWIDGET_HPP
