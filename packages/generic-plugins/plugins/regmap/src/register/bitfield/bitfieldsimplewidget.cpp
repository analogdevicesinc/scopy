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

#include "bitfieldsimplewidget.hpp"

#include "dynamicWidget.h"

#include <QBoxLayout>
#include <QStyle>
#include <QVariant>
#include <qlabel.h>

#include "elidedlabel.hpp"

#include <pluginbase/preferences.h>
#include <regmapstylehelper.hpp>
#include <src/utils.hpp>
#include <utils.h>

using namespace scopy;
using namespace regmap;

BitFieldSimpleWidget::BitFieldSimpleWidget(QString name, std::optional<uint32_t> defaultValue, QString description,
					   int width, QString notes, int regOffset, int streach, QWidget *parent)
	: width(width)
	, name(name)
	, description(description)
	, streach(streach)
	, QFrame{parent}
{
	mainFrame = new QFrame;

	setMinimumWidth(60);
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
	layout = new QHBoxLayout();

	QVBoxLayout *rightLayout = new QVBoxLayout();
	rightLayout->setAlignment(Qt::AlignRight);

	value = new QLabel("N/R");
	value->setAlignment(Qt::AlignRight);
	value->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
	value->setMinimumWidth(25);
	bitfieldWidth = new QLabel(QString::number(regOffset + width - 1) + ":" + QString::number(regOffset));
	bitfieldWidth->setAlignment(Qt::AlignRight);
	rightLayout->addWidget(bitfieldWidth);
	rightLayout->addWidget(value);

	QVBoxLayout *leftLayout = new QVBoxLayout();
	// a long name ends in "…" in the room the tile has; the tooltip has all of it
	descriptionLabel = new ElidedLabel(name);
	leftLayout->addWidget(descriptionLabel);

	// the name takes what the bit range and the value leave
	layout->addLayout(leftLayout, 1);
	layout->addLayout(rightLayout, 0);

	QString toolTip = "Name : " + name + "\n" + QString::number(regOffset + width - 1) + ":" +
		QString::number(regOffset) + "\n" + "Description : " + description + "\n" + "Notes : " + notes + "\n" +
		"Default Value : " + Utils::defaultValueText(defaultValue, width);

	setToolTip(toolTip);

	mainFrame->setLayout(layout);
	QVBoxLayout *mainFrameLayout = new QVBoxLayout();
	mainFrameLayout->setContentsMargins(0, 0, 0, 0);
	mainFrameLayout->setSpacing(0);
	mainFrameLayout->addWidget(mainFrame);
	setLayout(mainFrameLayout);

	Preferences *p = Preferences::GetInstance();
	QObject::connect(p, &Preferences::preferenceChanged, this, [this](QString id, QVariant var) {
		if(id.contains("regmap")) {
			applyStyle();
		}
	});
}

BitFieldSimpleWidget::~BitFieldSimpleWidget()
{
	delete value;
	delete layout;
}

void BitFieldSimpleWidget::updateValue(QString newValue)
{
	value->setText(newValue);
	RegmapStyleHelper::applyBitfieldValueColorPreferences(this);
}

int BitFieldSimpleWidget::getWidth() const { return width; }

QString BitFieldSimpleWidget::getDescription() const { return description; }

int BitFieldSimpleWidget::getStreach() const { return streach; }

void BitFieldSimpleWidget::applyStyle()
{
	RegmapStyleHelper::toggleSelectedRegister(mainFrame, m_selected);
	if(!m_selected) {
		RegmapStyleHelper::BitFieldSimpleWidgetStyle(this);
	}
}

void BitFieldSimpleWidget::setSelected(bool selected)
{
	m_selected = selected;
	applyStyle();
}
QString BitFieldSimpleWidget::getName() const { return name; }
