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
 */

#ifndef DOCKWRAPPERINTERFACE_H
#define DOCKWRAPPERINTERFACE_H

#include "scopy-gui_export.h"
#include <QObject>

namespace scopy {
class SCOPY_GUI_EXPORT DockWrapperInterface
{
public:
	virtual void setInnerWidget(QWidget *) = 0;
	virtual QWidget *innerWidget() const = 0;

	virtual void setActivated(bool) = 0;
	virtual void setTitle(const QString &title) = 0;
	// The dock takes its contents' height instead of a share of the area, e.g. for readouts.
	virtual void setFitContentsHeight(bool fit) = 0;

protected:
	DockWrapperInterface() = default;
};
} // namespace scopy

Q_DECLARE_INTERFACE(scopy::DockWrapperInterface, "scopy::DockWrapperInterface")
#endif // DOCKWRAPPERINTERFACE_H
