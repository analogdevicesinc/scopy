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

// Avoid compiling this file if option not enabled
#ifdef USE_KDDOCKWIDGETS

#include "docking/dockwrapperkdab.h"

#include <QHBoxLayout>
#include <kddockwidgets/Config.h>
#include <kddockwidgets/KDDockWidgets.h>
#include <kddockwidgets/qtwidgets/views/DockWidget.h>
#include <kddockwidgets/core/Group.h>
#include <kddockwidgets/core/TitleBar.h>
#include <kddockwidgets/core/TabBar.h>
#include <kddockwidgets/core/MainWindow.h>
#include <QEvent>
#include <QTimer>

using namespace scopy::kdab;

int DockWrapper::s_dockWrapperId{0};

DockWrapper::DockWrapper(QString name, QWidget *parent)
	: KDDockWidgets::QtWidgets::DockWidget(name + QString::number(s_dockWrapperId++),
					       KDDockWidgets::DockWidgetOption_NotClosable)
{
	this->setTitle(" " + name); // Not unique name. Starts with space to ensure the title is shown
	// HACKISH: This connect is required as the DockWrapper cannot be closed (hidden) until it is
	// added to a layout (and gets a parent). So any call to setActivated has not effect. This is
	// just to propagate the effect set before the layouting.
	m_isActive = true;
	connect(this, &DockWrapper::isFloatingChanged, this, [this]() { setActivated(m_isActive); });
}

void DockWrapper::setInnerWidget(QWidget *innerWidget)
{
	m_innerWidget = innerWidget;
	KDDockWidgets::QtWidgets::DockWidget::setWidget(m_innerWidget);
}

QWidget *DockWrapper::innerWidget() const { return m_innerWidget; }

void DockWrapper::setTitle(const QString &title) { KDDockWidgets::QtWidgets::DockWidget::setTitle(" " + title); }

void DockWrapper::setActivated(bool isActivated)
{
	m_isActive = isActivated;
	if(isActivated) {
		// No re-layout: the dock comes back where and as large as it was, and the rest of
		// the user's arrangement is left alone. Unless it never had a usable size: a dock
		// closed before the first layout comes back as a strip.
		KDDockWidgets::QtWidgets::DockWidget::open();
		if(m_fitHeight) {
			m_fittedHeight = -1;
			QTimer::singleShot(0, this, &DockWrapper::fitContentsHeight);
		} else {
			QTimer::singleShot(0, this, &DockWrapper::layoutIfCollapsed);
		}
	} else {
		KDDockWidgets::QtWidgets::DockWidget::close();
	}
}

void DockWrapper::setFitContentsHeight(bool fit)
{
	m_fitHeight = fit;
	m_fittedHeight = -1;
	// The layout learns a smaller minimum only a few events late, which would block the shrink
	m_innerWidget->setMinimumHeight(fit ? 1 : 0);
	if(fit) {
		m_innerWidget->installEventFilter(this);
		QTimer::singleShot(0, this, &DockWrapper::fitContentsHeight);
	} else {
		m_innerWidget->removeEventFilter(this);
	}
}

bool DockWrapper::eventFilter(QObject *watched, QEvent *event)
{
	if(m_fitHeight && watched == m_innerWidget && event->type() == QEvent::LayoutRequest) {
		QTimer::singleShot(0, this, &DockWrapper::fitContentsHeight);
	}
	return KDDockWidgets::QtWidgets::DockWidget::eventFilter(watched, event);
}

void DockWrapper::layoutIfCollapsed()
{
	const QSize min = minimumSizeHint();
	if(!dockWidget()->isOpen() || (width() >= min.width() && height() >= min.height())) {
		return;
	}
	KDDockWidgets::Core::MainWindow *mainWindow = asDockWidgetController()->mainWindow();
	if(mainWindow) {
		mainWindow->layoutEqually();
	}
}

// Only when the contents' height changes, so a height the user dragged to is kept until then
void DockWrapper::fitContentsHeight()
{
	const int h = m_innerWidget->sizeHint().height();
	if(!m_fitHeight || !dockWidget()->isOpen() || h == m_fittedHeight) {
		return;
	}
	m_fittedHeight = h;
	dockWidget()->resizeInLayout(0, h - m_innerWidget->height(), 0, 0);
}

#endif // USE_KDDOCKWIDGETS
