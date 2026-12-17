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

#include "logicwidgets.h"

#include "m2ktriggermath.h"

#include <gui/widgets/menucombo.h>
#include <gui/widgets/menuspinbox.h>

#include <QList>
#include <QPair>

using namespace scopy;

namespace {
const QList<QPair<QString, int>> kConditions = {
	{QStringLiteral("-"), scopy::adalm2000::trigger::DIGITAL_CONDITION_NONE},
	{QStringLiteral("Rising edge"), 0},
	{QStringLiteral("Falling edge"), 1},
	{QStringLiteral("Low"), 2},
	{QStringLiteral("High"), 3},
	{QStringLiteral("Any edge"), 4},
};
} // namespace

namespace scopy::adalm2000::logicui {

QString rateValue(double hz) { return QString::number(hz + 1, 'g', 12); }

int conditionCount() { return kConditions.size(); }

int conditionValue(int index) { return kConditions.at(index).second; }

MenuCombo *conditionCombo(const QString &label, QWidget *parent)
{
	auto *combo = new MenuCombo(label, parent);
	for(const auto &c : kConditions) {
		combo->combo()->addItem(c.first, c.second);
	}
	return combo;
}

gui::MenuSpinbox *traceHeightSpin(int value, QWidget *parent)
{
	auto *s = new gui::MenuSpinbox(QObject::tr("Trace height"), value, QStringLiteral("px"), kMinTracePx,
				       kMaxTracePx, true, false, true, parent);
	s->setIncrementMode(gui::MenuSpinbox::IS_FIXED);
	s->setScaleRange(1, 1);
	return s;
}

} // namespace scopy::adalm2000::logicui
