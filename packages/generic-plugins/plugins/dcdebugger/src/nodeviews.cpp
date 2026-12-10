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

#include "nodeviews.h"

#include <QVariant>

#include <gui/nodeviewregistry.h>
#include <pluginbase/preferences.h>

using namespace scopy;
using namespace scopy::dcdebugger;

NodeViewRegistry *scopy::dcdebugger::nodeViewRegistry()
{
	static NodeViewRegistry *registry = []() {
		NodeViewRegistry *r = NodeViewRegistry::instance();
		registerBuiltinNodeViews(r);
		return r;
	}();
	return registry;
}

QString scopy::dcdebugger::viewPreferenceKey(const QString &id) { return QStringLiteral("dcdebugger_view_") + id; }

bool scopy::dcdebugger::isViewEnabled(const QString &id)
{
	// Not initialised (e.g. a view registered after the preferences page was built): shown, like
	// the default.
	const QVariant v = Preferences::get(viewPreferenceKey(id));
	return !v.isValid() || v.toBool();
}

QList<NodeViewFactory *> scopy::dcdebugger::enabledViewsFor(QObject *node)
{
	QList<NodeViewFactory *> out;
	for(NodeViewFactory *f : nodeViewRegistry()->factoriesFor(node)) {
		if(isViewEnabled(f->id())) {
			out.append(f);
		}
	}
	return out;
}
