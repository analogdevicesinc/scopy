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

#include "bitfielddetailedwidget.hpp"

#include "dynamicWidget.h"
#include "utils.hpp"

#include <QtMath>
#include <qboxlayout.h>
#include <qcheckbox.h>
#include <qcombobox.h>
#include <qlabel.h>
#include <qlineedit.h>
#include <QtMath>
#include <utils.hpp>
#include <regmapstylehelper.hpp>
#include <stylehelper.h>

#include <regmapstylehelper.hpp>
#include <utils.hpp>

using namespace scopy;
using namespace regmap;

BitFieldDetailedWidget::BitFieldDetailedWidget(QString name, QString access, std::optional<uint32_t> defaultValue,
					       QString description, int width, QString notes, int regOffset,
					       QVector<BitFieldOption *> *options, QWidget *parent)
	: options(options)
	, width(width)
	, description(description)
	, regOffset(regOffset)
	, access(access)
{

	mainFrame = new QFrame();
	layout = new QVBoxLayout(this);
	layout->setSpacing(0);
	layout->setContentsMargins(4, 4, 4, 4);

	QHBoxLayout *firstLayout = new QHBoxLayout();
	nameLabel = new QLabel(name);
	nameLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
	firstLayout->addWidget(nameLabel);
	firstLayout->addWidget(new QLabel(QString::number(regOffset + width - 1) + ":" + QString::number(regOffset)));
	firstLayout->itemAt(1)->setAlignment(Qt::AlignRight);

	layout->addLayout(firstLayout);

	descriptionLabel = new QLabel(description);
	layout->addWidget(descriptionLabel);

	QHBoxLayout *secondLayout = new QHBoxLayout();

	lastReadValue = new QLabel("Current : N/R");
	secondLayout->addWidget(lastReadValue);

	const QString defaultValueString = Utils::defaultValueText(defaultValue, width);
	defaultValueLabel = new QLabel("Default : " + defaultValueString);
	secondLayout->addWidget(defaultValueLabel, Qt::AlignRight, Qt::AlignRight);

	layout->addLayout(secondLayout);

	toolTip = "Name : " + name + "\n" + QString::number(regOffset + width - 1) + ":" + QString::number(regOffset) +
		"\n" + "Description : " + description + "\n" + "Notes : " + notes + "\n" +
		"Default Value : " + defaultValueString;

	setToolTip(toolTip);

	mainFrame->setLayout(layout);

	QVBoxLayout *mainLayout = new QVBoxLayout();
	mainLayout->addWidget(mainFrame);
	mainLayout->setSpacing(0);
	mainLayout->setContentsMargins(0, 0, 0, 0);
	setLayout(mainLayout);

	if(description == "Reserved") {
		reserved = true;
	} else {
		reserved = false;
	}

	if(defaultValue) {
		updateValue(defaultValueString);
	} else {
		// the editors are still built, empty
		firstRead();
		isFirstRead = false;
	}
}

BitFieldDetailedWidget::~BitFieldDetailedWidget()
{
	delete defaultValueLabel;
	if(value)
		delete value;
	if(valueComboBox)
		delete valueComboBox;
	if(valueSwitch)
		delete valueSwitch;
	if(valueLineEdit)
		delete valueLineEdit;
	delete mainFrame;
}

QString BitFieldDetailedWidget::getToolTip() const { return toolTip; }

void BitFieldDetailedWidget::firstRead()
{
	if(description == "Reserved") {
		valueLineEdit = new QLineEdit(this);
		valueLineEdit->setText("0x0");
		valueLineEdit->setEnabled(false);
		layout->addWidget(valueLineEdit);
	} else if(access == "R") {
		value = new QLabel(this);
		layout->addWidget(value);
	} else if(options && !options->isEmpty()) {
		valueComboBox = new QComboBox(this);

		// check if there are enough options to cover all posible cases for the number of bits
		if(!(options->count() == qPow(2, width))) {
			valueComboBox->setEditable(true);
		}

		layout->addWidget(valueComboBox);

		for(int i = 0; i < options->length(); i++) {
			valueComboBox->insertItem(i, options->at(i)->getDescription());
		}
		// the first option stays selected only if a value selects it
		valueComboBox->setCurrentIndex(-1);

		QObject::connect(valueComboBox, &QComboBox::currentTextChanged, this, [this](QString val) {
			for(int i = 0; i < options->length(); i++) {
				if(options->at(i)->getDescription() == val) {
					Q_EMIT valueUpdated(Utils::convertToHexa(options->at(i)->getValue(), width));
					break;
				}
			}
		});

		// if is only one bit we will use a toggle button
	} else if(width == 1) {
		valueSwitch = new SmallOnOffSwitch(this);
		valueSwitch->setChecked(false);
		layout->addWidget(valueSwitch);
		layout->setAlignment(valueSwitch, Qt::AlignRight);

		QObject::connect(valueSwitch, &SmallOnOffSwitch::toggled, this, [this](bool toggled) {
			if(toggled) {
				Q_EMIT valueUpdated("0");
			} else {
				Q_EMIT valueUpdated("1");
			}
		});

	} else {
		valueLineEdit = new QLineEdit(this);
		layout->addWidget(valueLineEdit);
		QObject::connect(valueLineEdit, &QLineEdit::textChanged, this,
				 [this](QString val) { Q_EMIT valueUpdated(val); });
	}
}

void BitFieldDetailedWidget::updateValue(QString newValue)
{
	if(isFirstRead) {
		firstRead();
		isFirstRead = false;
	}

	// if bit is reserved or read only
	if(description == "Reserved") {
		Q_EMIT valueUpdated("0");

	} else if(access == "R") {
		value->setText(newValue);
		Q_EMIT valueUpdated(newValue);
	} else {
		if(valueLineEdit) {
			valueLineEdit->setText(newValue);

		} else if(valueSwitch) {
			if(newValue == "0x0" && valueSwitch->isChecked()) {
				valueSwitch->toggle();
			}
			if(newValue == "0x1" && !valueSwitch->isChecked()) {
				valueSwitch->toggle();
			}

		} else if(valueComboBox) {
			// newValue is hex ("0x0a"), the options hold numbers
			bool ok = false;
			const uint32_t number = newValue.trimmed().toUInt(&ok, 16);
			bool selected = false;
			for(int i = 0; ok && i < options->length(); i++) {
				if(options->at(i)->getValue() == number) {
					valueComboBox->setCurrentText(options->at(i)->getDescription());
					selected = true;
					break;
				}
			}
			// a value no option names: shown as it is, never as the option selected before
			if(!selected) {
				if(valueComboBox->isEditable()) {
					valueComboBox->setEditText(newValue);
				} else {
					valueComboBox->setCurrentIndex(-1);
				}
			}

		} else {
			value->setText(newValue);
		}

		Q_EMIT valueUpdated(newValue);
	}
}

void BitFieldDetailedWidget::clearReadValue() { lastReadValue->setText("N/R"); }

void BitFieldDetailedWidget::registerValueUpdated(QString newValue)
{
	lastReadValue->setText(newValue);
	updateValue(newValue);
}

QString BitFieldDetailedWidget::getValue()
{
	if(valueLineEdit) {
		return valueLineEdit->text();
	}
	if(valueSwitch) {
		if(valueSwitch->isChecked()) {
			return "1";
		} else {
			return "0";
		}
	}
	if(valueComboBox) {
		// hex, like the line edit and the label, so the register value is built the same way for all
		for(int i = 0; i < options->length(); i++) {
			if(options->at(i)->getDescription() == valueComboBox->currentText()) {
				return Utils::convertToHexa(options->at(i)->getValue(), width);
			}
		}
		// a value typed in, or a read value no option names
		return valueComboBox->currentText();
	}

	return value->text();
}

void BitFieldDetailedWidget::setReadOnly(bool readOnly)
{
	// Reserved stays disabled, a read-only (R) bitfield is a label: neither can be edited anyway
	if(valueComboBox) {
		valueComboBox->setEnabled(!readOnly);
	}
	if(valueSwitch) {
		valueSwitch->setEnabled(!readOnly);
	}
	if(valueLineEdit && !reserved) {
		valueLineEdit->setEnabled(!readOnly);
	}
}

int BitFieldDetailedWidget::getWidth() const { return width; }

int BitFieldDetailedWidget::getRegOffset() const { return regOffset; }
