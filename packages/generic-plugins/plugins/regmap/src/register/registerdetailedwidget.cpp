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

#include "registerdetailedwidget.hpp"

#include "../verticalscrollarea.hpp"
#include "bitfield/bitfielddetailedwidget.hpp"
#include "bitfield/bitfielddetailedwidgetfactory.hpp"
#include "qdebug.h"
#include "registermodel.hpp"
#include "utils.hpp"

#include <QtMath>
#include <qboxlayout.h>
#include <qlabel.h>
#include <regmapstylehelper.hpp>
#include "registermodel.hpp"
#include "qdebug.h"
#include "utils.hpp"
#include <QtMath>
#include <menucollapsesection.h>
#include <style.h>
#include <style_properties.h>

using namespace scopy;
using namespace regmap;

RegisterDetailedWidget::RegisterDetailedWidget(RegisterModel *regModel, bool readOnly, QWidget *parent)
	: QWidget{parent}
{
	QVBoxLayout *layout = new QVBoxLayout(this);
	Utils::removeLayoutMargins(layout);
	setLayout(layout);
	layout->setSpacing(0);

	regWidth = regModel->getWidth();

	QWidget *nameDescriptionWidget = new QWidget(this);
	Style::setBackgroundColor(nameDescriptionWidget,
				  Style::getAttribute(json::theme::interactive_secondary_disabled));
	QHBoxLayout *nameDescriptionLayout = new QHBoxLayout(nameDescriptionWidget);
	nameDescriptionWidget->setLayout(nameDescriptionLayout);
	// nameDescriptionLayout->setContentsMargins(10, 10, 10, 10);

	QLabel *nameLabel = new QLabel("Name: " + regModel->getName(), this);
	QLabel *descriptionLabel = new QLabel("Description: " + regModel->getDescription(), this);
	nameDescriptionLayout->addWidget(nameLabel);
	nameDescriptionLayout->addWidget(descriptionLabel);
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);

	QGridLayout *bitFieldsWidgetLayout = new QGridLayout();
	bitFieldsWidgetLayout->setContentsMargins(0, 0, 0, 0);
	bitFieldsWidgetLayout->setSpacing(4);

	bitFieldList = new QVector<BitFieldDetailedWidget *>();
	BitFieldDetailedWidgetFactory bitFieldDetailedWidgetFactory;
	QWidget *bitFieldsWidget = new QWidget();
	bitFieldsWidget->setContentsMargins(0, 0, 2, 0);
	bitFieldsWidget->setLayout(bitFieldsWidgetLayout);
	VerticalScrollArea *scrollArea = new VerticalScrollArea();
	scrollArea->setWidget(bitFieldsWidget);

	// layout->addWidget(nameDescriptionWidget);
	layout->addWidget(scrollArea);

	bitFieldsWidgetLayout->addWidget(nameDescriptionWidget, 0, 0, 1, 3);
	int currentBitFieldCount = 0;
	int row = 1;
	int col = 0;
	for(int i = regModel->getBitFields()->size() - 1; i >= 0; --i) {
		BitFieldDetailedWidget *bitFieldDetailedWidget =
			bitFieldDetailedWidgetFactory.buildWidget(regModel->getBitFields()->at(i));
		bitFieldList->push_back(bitFieldDetailedWidget);
		bitFieldsWidgetLayout->addWidget(bitFieldDetailedWidget, row, col);
		bitFieldsWidgetLayout->setColumnStretch(col, 1);
		col++;
		currentBitFieldCount += bitFieldDetailedWidget->getWidth();

		if(col > (Utils::getBitsPerRowDetailed() - 1)) {
			row++;
			col = 0;
		}
		if(readOnly) {
			bitFieldDetailedWidget->setReadOnly(true);
		} else {
			QObject::connect(bitFieldDetailedWidget, &BitFieldDetailedWidget::valueUpdated, this,
					 [this]() { Q_EMIT bitFieldValueChanged(getBitFieldsValue()); });
		}
	}
	// add spacers to keep the shape of the detailed bitfileds when the number of bitfields didn't fill a row
	if(row == 1) {
		while(col <= (Utils::getBitsPerRowDetailed() - 1)) {
			BitFieldDetailedWidget *aux =
				new BitFieldDetailedWidget("", "", std::nullopt, "", 1, "", 0, nullptr);
			aux->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
			aux->sizePolicy().setRetainSizeWhenHidden(true);
			aux->hide();
			bitFieldsWidgetLayout->addWidget(aux, row, col);
			bitFieldsWidgetLayout->setColumnStretch(col, 1);
			col++;
		}
		bitFieldsWidgetLayout->addItem(new QSpacerItem(1, 1, QSizePolicy::Preferred, QSizePolicy::Expanding),
					       row + 1, col);
	}
}

void RegisterDetailedWidget::clearBitFieldsValue()
{
	for(BitFieldDetailedWidget *bitField : *bitFieldList) {
		bitField->clearReadValue();
	}
}

void RegisterDetailedWidget::updateBitFieldsValue(uint32_t value)
{
	// each bitfield takes its own bits, wherever it is in the list
	for(BitFieldDetailedWidget *bitField : std::as_const(*bitFieldList)) {
		bitField->blockSignals(true);

		const int width = bitField->getWidth();
		const int regOffset = bitField->getRegOffset();
		const uint32_t bfVal = (value & Utils::getBitMask(regOffset, width)) >> regOffset;
		bitField->registerValueUpdated(Utils::convertToHexa(bfVal, width));

		bitField->blockSignals(false);
	}
}

QString RegisterDetailedWidget::getBitFieldsValue()
{
	uint32_t result = 0;
	for(BitFieldDetailedWidget *bitField : std::as_const(*bitFieldList)) {
		const int regOffset = bitField->getRegOffset();
		// a value wider than its bitfield must not reach the bits of the next one
		const uint32_t aux = Utils::convertQStringToUint32(bitField->getValue()) << regOffset;
		result |= aux & Utils::getBitMask(regOffset, bitField->getWidth());
	}
	return Utils::convertToHexa(result, regWidth);
}
