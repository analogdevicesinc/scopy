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

#include "scopy-regmap_export.h"

#include <QString>

#include <component/regmap/registerstrategies.h>

class QObject;

namespace scopy::regmap::file {

// Strategies on a register values file ("<address>,<value>" lines), one pair per path, created once and then
// reused. There is no Device for a file: they are children of owner and live until it goes.
SCOPY_REGMAP_EXPORT component::RegisterStrategies fileRegisterStrategies(const QString &path, QObject *owner);

} // namespace scopy::regmap::file
