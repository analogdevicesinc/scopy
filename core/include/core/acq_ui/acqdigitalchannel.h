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

#ifndef ACQDIGITALCHANNEL_H
#define ACQDIGITALCHANNEL_H

#include "scopy-core_export.h"

#include "acqchannel.h"

#include <QPointer>
#include <QVector>

namespace scopy {
class PlotAxis;
class PlotAxisHandle;
class PlotWidget;

namespace acq {
class DigitalCurveItem;
}

namespace adc {
class SCOPY_CORE_EXPORT AcqDigitalChannel : public AcqChannel
{
	Q_OBJECT
public:
	explicit AcqDigitalChannel(const Args &args);
	~AcqDigitalChannel() override;

	QString kindName() const override { return QStringLiteral("DIGITAL"); }

	void reset() override;

	void setTriggerHeadroom(bool on);

	PlotAxisHandle *handle() const;

	void setTraceHeight(int px);
	int traceHeight() const { return m_heightPx; }

	void setShowSamples(bool on);

protected:
	void attachTo(AcqPlot *plot) override;
	void detachFrom() override;
	void readData(scopy::acq::DataStore *store, int plotSize) override;
	DepthNeed depthNeeded(int plotSize) const override;

	void onEnabledChanged(bool en) override;
	void onColorChanged(const QColor &c) override;
	void onXTransformChanged() override;
	void onNameChanged(const QString &n) override;

	bool wantsPooledYAxis() const override { return false; }
	scopy::PlotAxis *ownYAxis(AcqPlot *plot) override;

private:
	QPointer<PlotWidget> m_plot;

	scopy::acq::DigitalCurveItem *m_item{nullptr};
	QPointer<PlotAxisHandle> m_handle;

	bool m_triggerHeadroom{true};
	int m_heightPx{24};
	bool m_showSamples{false};
};
} // namespace adc
} // namespace scopy

#endif // ACQDIGITALCHANNEL_H
