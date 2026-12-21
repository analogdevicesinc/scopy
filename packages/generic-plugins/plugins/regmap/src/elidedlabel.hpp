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

#ifndef ELIDEDLABEL_HPP
#define ELIDEDLABEL_HPP

#include "scopy-regmap_export.h"

#include <QLabel>

namespace scopy::regmap {

// A label for a name in a fixed-size tile: the text wraps over as many lines as fit the label's height, and the
// last line ends in "…" when the rest does not fit. The label takes the space its layout gives it (it asks for
// none), so set a stretch on it. text() is what is shown; fullText() is the whole name.
class SCOPY_REGMAP_EXPORT ElidedLabel : public QLabel
{
	Q_OBJECT
public:
	explicit ElidedLabel(const QString &text, QWidget *parent = nullptr);

	QString fullText() const;
	void setFullText(const QString &text);

	// the shown text for this width and number of lines
	static QString elide(const QString &text, const QFont &font, int width, int maxLines);

	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;
	bool hasHeightForWidth() const override;

protected:
	void resizeEvent(QResizeEvent *event) override;
	void changeEvent(QEvent *event) override;

private:
	void updateShownText();

	QString m_fullText;
};

} // namespace scopy::regmap

#endif // ELIDEDLABEL_HPP
