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

#pragma once

#include <QString>

class QWidget;

namespace scopy {
class MenuCombo;
namespace gui {
class MenuSpinbox;
}
} // namespace scopy

namespace scopy::adalm2000::logicui {

constexpr int kMinTracePx = 10;
constexpr int kMaxTracePx = 100;

// The sample_rate_in value for a rate: one above it, so libm2k never rounds down to the rate below.
QString rateValue(double hz);

int conditionCount();
int conditionValue(int index);

MenuCombo *conditionCombo(const QString &label, QWidget *parent);
gui::MenuSpinbox *traceHeightSpin(int value, QWidget *parent);

} // namespace scopy::adalm2000::logicui
