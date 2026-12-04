// Copyright (c) 2026 OpenShores

#ifndef OldReportHtml_H
#define OldReportHtml_H

#include "oldship.h"
#include <QRegExp>
#include <QString>

namespace OldShip
{

const double FeetInMeter = 3.28083992;
const double CubicFeetInCubicMeter = 35.3146667;

inline QString Red(const QString& s)
{
	return QString("<span style=\"color: rgb(255, 32, 32);\">%1</span><br>").arg(s.toHtmlEscaped());
}

inline QString Yellow(const QString& s)
{
	return QString("<span style=\"color: rgb(255, 255, 32);\">%1</span><br>").arg(s.toHtmlEscaped());
}

inline QString Section(const QString& title)
{
	return QString("<hr><b>%1</b><br>").arg(title);
}

inline QString Line(const QString& s)
{
	return s.toHtmlEscaped() + "<br>";
}

inline QString Sub(const QString& html)
{
	return html.isEmpty() ? html : QString("<div style=\"margin-left: 10px;\">%1</div>").arg(html);
}

inline QString Cubic(quint32 meters)
{
	return QString("%L1m%2").arg(meters).arg(QChar(0x00B3));
}

inline QString Plain(QString html)
{
	html.replace(QRegExp("<[^>]*>"), QString());
	html.replace(QString("&nbsp;"), QString(" "));
	return html.trimmed();
}

inline int CountDetails(const Design& ship, int from, int to)
{
	int n = 0;
	for(size_t i = 0; i < ship.details.size(); i++)
		if(ship.details[i].type >= from && ship.details[i].type <= to)
			n++;
	return n;
}

}

#endif
