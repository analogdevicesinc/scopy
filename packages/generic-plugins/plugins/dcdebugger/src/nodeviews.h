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

#ifndef NODEVIEWS_H
#define NODEVIEWS_H

#include "scopy-dcdebugger_export.h"

#include <QList>
#include <QString>

class QObject;

namespace scopy {
class NodeViewFactory;
class NodeViewRegistry;
} // namespace scopy

namespace scopy::dcdebugger {

// The debugger's side of the node view registry (gui/nodeviewregistry.h): its own views and which
// views are turned on (preferences, on by default).

// The registry, with the debugger's own views registered on first use: Acquisition, Generator,
// Attributes, Ping, Monitor, Registers, Trigger, Info.
SCOPY_DCDEBUGGER_EXPORT NodeViewRegistry *nodeViewRegistry();
// Registers (again) the debugger's own views and initialises their preferences.
SCOPY_DCDEBUGGER_EXPORT void registerBuiltinNodeViews(NodeViewRegistry *registry);

// "dcdebugger_view_<id>"
SCOPY_DCDEBUGGER_EXPORT QString viewPreferenceKey(const QString &id);
SCOPY_DCDEBUGGER_EXPORT bool isViewEnabled(const QString &id);
// The enabled views that support the node (nullptr: a group), in panel order.
SCOPY_DCDEBUGGER_EXPORT QList<NodeViewFactory *> enabledViewsFor(QObject *node);

} // namespace scopy::dcdebugger

#endif // NODEVIEWS_H
