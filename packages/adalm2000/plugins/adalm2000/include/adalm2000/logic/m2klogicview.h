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

#include <core/acq_engine/datakey.h>

#include <QList>
#include <QMap>
#include <QObject>
#include <QPair>
#include <QPointer>
#include <QString>

class QLabel;
class QScrollBar;
class QWidget;

namespace scopy {
class InstrumentTemplate;
class PlotAxis;
class MenuCombo;
class MenuControlButton;
class MenuOnOffSwitch;
class MenuSectionCollapseWidget;
namespace decoder {
class DecoderPanel;
}
namespace gui {
class MenuSpinbox;
}
namespace adc {
class AcqAnnotationChannel;
class AcqDigitalChannel;
class AcqInstrument;
class AcqPlot;
} // namespace adc
} // namespace scopy

namespace scopy::adalm2000 {
class M2kSource;

// The logic analyzer pins and their decoders: the plot, the rail rows, the pages and the
// exports. The Logic Analyzer shows it as its whole plot; the Oscilloscope docks it under
// the time plot for the mixed signal view.
class M2kLogicView : public QObject
{
	Q_OBJECT
public:
	static constexpr int PINS = 16;

	// With a plot, the tracks are drawn in it, at its bottom, on its own time axis.
	M2kLogicView(M2kSource *source, scopy::adc::AcqInstrument *ui, const QString &title, QObject *parent = nullptr,
		     scopy::adc::AcqPlot *plot = nullptr);
	~M2kLogicView() override;

	QWidget *widget() const { return m_widget; }
	scopy::adc::AcqPlot *plot() const { return m_plot; }

	void setupPins(const QString &group);
	void setupDecoders(scopy::decoder::DecoderPanel *panel, const QString &group, int window);
	void addTriggerControls(scopy::MenuSectionCollapseWidget *section);
	scopy::MenuSectionCollapseWidget *createViewSection();
	QWidget *buildCursorsPage();

	bool isActive() const { return m_active; }
	void setActive(bool on);
	void setArmed(bool on);

	void setPinEnabled(int pin, bool on);
	bool isPinEnabled(int pin) const;
	void setPinName(int pin, const QString &name);
	QString pinName(int pin) const;
	static QString defaultPinName(int pin);
	void setPinColor(int pin, const QColor &color);
	QColor pinColor(int pin) const;
	void setTraceHeight(int pin, int px);
	int traceHeight(int pin) const;
	void setShowSamples(bool on);
	bool showSamples() const;
	void setCondition(int pin, int index);
	int condition(int pin) const;
	void setTriggerLogic(int logic);
	int triggerLogic() const;
	bool hasPins() const;
	bool rowSelected() const;

	void setTiming(double rate, int window, double offset);
	void setDepth(int window);
	scopy::PlotAxis *xAxis() const;
	void onStarted();
	void pull();
	void onStopped();
	void layoutTracks();
	int trackPosition(int pin) const;
	void setTrackPosition(int pin, int px);

	bool exportData(const QString &path) const;
	bool exportAnnotations(const QString &path) const;
	void exportDialog(QWidget *parent, const QString &title);

Q_SIGNALS:
	void changed();

private:
	bool eventFilter(QObject *watched, QEvent *event) override;
	QWidget *buildPinPage(int pin);
	void updatePin(int pin);
	void applyCondition(int pin);
	void updateWarning();
	void addDecode(const scopy::acq::DataKey &key);
	void removeDecodes(const QList<scopy::acq::DataKey> &keys);
	void addDecoderRow(const QString &uid);
	void removeDecoderRow(const QString &uid);
	QString decoderTitle(const QString &uid) const;
	void syncDecoderRates();
	int contentBottomPx() const;
	QPair<int, int> exportRange(int n) const;

	M2kSource *m_source;
	scopy::adc::AcqInstrument *m_ui;
	scopy::decoder::DecoderPanel *m_decoders{nullptr};
	QString m_pinGroup;
	QString m_decoderGroup;
	QWidget *m_widget{nullptr};
	scopy::adc::AcqPlot *m_plot{nullptr};
	QScrollBar *m_scroll{nullptr};
	scopy::adc::AcqDigitalChannel *m_dio[PINS]{};
	QList<scopy::adc::AcqAnnotationChannel *> m_decodes;
	QMap<QString, scopy::MenuControlButton *> m_decoderRows;
	scopy::MenuControlButton *m_addDecoderRow{nullptr};
	QList<int> m_decodeRowCounts;
	scopy::MenuControlButton *m_row[PINS]{};
	QPointer<scopy::MenuCombo> m_condition[PINS];
	QPointer<scopy::gui::MenuSpinbox> m_heightSpin[PINS];
	QPointer<scopy::MenuOnOffSwitch> m_samplesSwitch;
	QPointer<scopy::MenuCombo> m_logic;
	QPointer<QLabel> m_noCondition;
	bool m_pinOn[PINS]{};
	bool m_active{true};
	bool m_armed{true};
	int m_logicMode{0};
	int m_uid{0};
	bool m_embedded{false};
	double m_rate{1e6};
	int m_window{1000};
	double m_offset{0.0};
};

} // namespace scopy::adalm2000
