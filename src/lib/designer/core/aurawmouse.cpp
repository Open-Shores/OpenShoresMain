// Copyright (c) 2026 OpenShores

#include "aurawmouse.h"

#if defined(Q_OS_WIN)

#include <QAbstractNativeEventFilter>
#include <QAtomicInt>
#include <QCoreApplication>
#include <windows.h>

static QAtomicInt s_RawX(0);
static QAtomicInt s_RawY(0);
static QAtomicInt s_RawActive(0);
static QAbstractNativeEventFilter* s_RawFilter = 0;

class AuRawMouseFilter : public QAbstractNativeEventFilter
{
public:
	virtual bool nativeEventFilter(const QByteArray&, void* message, long*)
	{
		const MSG* msg = (const MSG*)message;
		if(msg->message != WM_INPUT)
			return false;
		RAWINPUT raw;
		UINT size = sizeof(raw);
		if(GetRawInputData((HRAWINPUT)msg->lParam, RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER)) == (UINT)-1)
			return false;
		if(raw.header.dwType != RIM_TYPEMOUSE)
			return false;
		if(raw.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE)
		{
			s_RawActive.storeRelease(0);
			return false;
		}
		s_RawX.fetchAndAddOrdered(raw.data.mouse.lLastX);
		s_RawY.fetchAndAddOrdered(raw.data.mouse.lLastY);
		s_RawActive.storeRelease(1);
		return false;
	}
};

static void RemoveRawMouse()
{
	if(!s_RawFilter)
		return;
	if(QCoreApplication::instance())
		QCoreApplication::instance()->removeNativeEventFilter(s_RawFilter);
	delete s_RawFilter;
	s_RawFilter = 0;

	RAWINPUTDEVICE rid;
	rid.usUsagePage = 0x01;
	rid.usUsage = 0x02;
	rid.dwFlags = RIDEV_REMOVE;
	rid.hwndTarget = 0;
	RegisterRawInputDevices(&rid, 1, sizeof(rid));

	s_RawActive.storeRelease(0);
	s_RawX.fetchAndStoreOrdered(0);
	s_RawY.fetchAndStoreOrdered(0);
}

void AuRawMouse::Install()
{
	if(s_RawFilter || !QCoreApplication::instance())
		return;
	RAWINPUTDEVICE rid;
	rid.usUsagePage = 0x01;
	rid.usUsage = 0x02;
	rid.dwFlags = 0;
	rid.hwndTarget = 0;
	if(!RegisterRawInputDevices(&rid, 1, sizeof(rid)))
		return;
	s_RawFilter = new AuRawMouseFilter;
	QCoreApplication::instance()->installNativeEventFilter(s_RawFilter);
	qAddPostRoutine(RemoveRawMouse);
}

bool AuRawMouse::IsActive()
{
	return s_RawActive.loadAcquire() != 0;
}

QPoint AuRawMouse::Take()
{
	int x = s_RawX.fetchAndStoreOrdered(0);
	int y = s_RawY.fetchAndStoreOrdered(0);
	return QPoint(x, y);
}

int AuRawMouse::MonitorRefreshHz(quintptr winId)
{
	HMONITOR monitor = MonitorFromWindow((HWND)winId, MONITOR_DEFAULTTONEAREST);
	if(!monitor)
		return 0;
	MONITORINFOEXW info;
	info.cbSize = sizeof(info);
	if(!GetMonitorInfoW(monitor, &info))
		return 0;
	DEVMODEW mode;
	ZeroMemory(&mode, sizeof(mode));
	mode.dmSize = sizeof(mode);
	if(!EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode))
		return 0;
	return mode.dmDisplayFrequency > 1 ? (int)mode.dmDisplayFrequency : 0;
}

#else

void AuRawMouse::Install()
{
}

bool AuRawMouse::IsActive()
{
	return false;
}

QPoint AuRawMouse::Take()
{
	return QPoint(0, 0);
}

int AuRawMouse::MonitorRefreshHz(quintptr)
{
	return 0;
}

#endif
