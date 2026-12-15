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

#ifndef ACQANNOTATIONCHANNEL_H
#define ACQANNOTATIONCHANNEL_H

#include "scopy-core_export.h"

#include "acqchannel.h"

#include <QPoint>
#include <QPointer>
#include <QTimer>

namespace scopy {
class AnnotationCurve;
class PlotAxis;
class PlotAxisHandle;
class PlotWidget;

namespace adc {
class SCOPY_CORE_EXPORT AcqAnnotationChannel : public AcqChannel
{
	Q_OBJECT
public:
	explicit AcqAnnotationChannel(const Args &args);
	~AcqAnnotationChannel() override;

	QString kindName() const override { return QStringLiteral("ANNOTATIONS"); }

	void reset() override;

	PlotAxisHandle *handle() const;
	int rowCount() const;

protected:
	void attachTo(AcqPlot *plot) override;
	void detachFrom() override;
	void readData(scopy::acq::DataStore *store, int plotSize) override;
	DepthNeed depthNeeded(int plotSize) const override;

	void onEnabledChanged(bool en) override;
	void onColorChanged(const QColor &c) override;
	void onNameChanged(const QString &n) override;
	void onXTransformChanged() override;

	bool wantsPooledYAxis() const override { return false; }
	scopy::PlotAxis *ownYAxis(AcqPlot *plot) override;

private:
	void onCanvasMouseMove(QPoint canvasPos, QPoint globalPos);
	void showPendingTooltip();
	void hideTip();

	QPointer<PlotWidget> m_plot;

	AnnotationCurve *m_item{nullptr};
	QPointer<PlotAxisHandle> m_handle;

	// Deferred: QToolTip::showText from inside the move handler leaks QTipLabels, because the tip
	// appearing synthesises another MouseMove on the canvas.
	QTimer m_hoverTimer;

	QPoint m_pendingCanvasPos;
	QPoint m_pendingGlobalPos;

	QString m_lastTip;
	QPoint m_lastTipGlobal;
};
} // namespace adc
} // namespace scopy

#endif // ACQANNOTATIONCHANNEL_H
