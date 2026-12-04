// Copyright (c) 2026 OpenShores

#ifndef AuRawMouse_H
#define AuRawMouse_H

#include <QPoint>

class AuRawMouse
{
public:
	static void Install();
	static bool IsActive();
	static QPoint Take();
	static int MonitorRefreshHz(quintptr winId);
};

#endif
