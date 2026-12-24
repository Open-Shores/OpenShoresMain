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

#elif defined(Q_OS_LINUX)

#include <QAtomicInt>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEvent>
#include <QGuiApplication>
#include <QHash>
#include <QSocketNotifier>
#include <X11/Xlib.h>
#include <X11/extensions/XInput2.h>
#include <dlfcn.h>
#include <string.h>

static QAtomicInt s_RawX(0);
static QAtomicInt s_RawY(0);
static QAtomicInt s_RawActive(0);

namespace
{
struct RawX11
{
	void*								m_LibX11 = 0;
	void*								m_LibXi = 0;
	Display*							m_Display = 0;
	int									m_Opcode = 0;
	QSocketNotifier*					m_Notifier = 0;
	QHash<int, bool>					m_Relative;
	QElapsedTimer						m_LastRelative;
	double								m_RemX = 0;
	double								m_RemY = 0;
	Display* (*m_OpenDisplay)(const char*) = 0;
	int (*m_CloseDisplay)(Display*) = 0;
	Bool (*m_QueryExtension)(Display*, const char*, int*, int*, int*) = 0;
	int (*m_Pending)(Display*) = 0;
	int (*m_NextEvent)(Display*, XEvent*) = 0;
	Bool (*m_GetEventData)(Display*, XGenericEventCookie*) = 0;
	void (*m_FreeEventData)(Display*, XGenericEventCookie*) = 0;
	int (*m_Flush)(Display*) = 0;
	int (*m_ConnectionNumber)(Display*) = 0;
	Window (*m_DefaultRootWindow)(Display*) = 0;
	Status (*m_XIQueryVersion)(Display*, int*, int*) = 0;
	int (*m_XISelectEvents)(Display*, Window, XIEventMask*, int) = 0;
	XIDeviceInfo* (*m_XIQueryDevice)(Display*, int, int*) = 0;
	void (*m_XIFreeDeviceInfo)(XIDeviceInfo*) = 0;
};

RawX11* s_Raw = 0;

void DrainRaw();

class RawNotifier : public QSocketNotifier
{
public:
	RawNotifier(int fd) : QSocketNotifier(fd, QSocketNotifier::Read)
	{
	}

protected:
	virtual bool event(QEvent* e)
	{
		if(e->type() == QEvent::SockAct)
		{
			DrainRaw();
			return true;
		}
		return QSocketNotifier::event(e);
	}
};

template<typename T>
bool Resolve(void* lib, const char* name, T& fn)
{
	fn = (T)dlsym(lib, name);
	return fn != 0;
}

bool IsRelativeSource(RawX11& x, int sourceId)
{
	QHash<int, bool>::const_iterator ri = x.m_Relative.constFind(sourceId);
	if(ri != x.m_Relative.constEnd())
		return *ri;
	bool relative = false;
	int count = 0;
	XIDeviceInfo* info = x.m_XIQueryDevice(x.m_Display, sourceId, &count);
	if(info)
	{
		for(int d = 0; d < count; d++)
			for(int c = 0; c < info[d].num_classes; c++)
			{
				const XIAnyClassInfo* any = info[d].classes[c];
				if(any->type != XIValuatorClass)
					continue;
				const XIValuatorClassInfo* v = (const XIValuatorClassInfo*)any;
				if(v->number == 0)
					relative = v->mode == XIModeRelative;
			}
		x.m_XIFreeDeviceInfo(info);
	}
	x.m_Relative.insert(sourceId, relative);
	return relative;
}

void HandleRaw(RawX11& x, const XIRawEvent* raw)
{
	double v[2] = {0, 0};
	int k = 0;
	for(int a = 0; a < 2 && a < raw->valuators.mask_len * 8; a++)
		if(XIMaskIsSet(raw->valuators.mask, a))
			v[a] = raw->raw_values[k++];
	if(!IsRelativeSource(x, raw->sourceid))
	{
		if(!x.m_LastRelative.isValid() || x.m_LastRelative.elapsed() > 250)
			s_RawActive.storeRelease(0);
		return;
	}
	x.m_LastRelative.start();
	if(QGuiApplication::applicationState() != Qt::ApplicationActive)
	{
		x.m_RemX = 0;
		x.m_RemY = 0;
		return;
	}
	x.m_RemX += v[0];
	x.m_RemY += v[1];
	int ix = (int)x.m_RemX;
	int iy = (int)x.m_RemY;
	x.m_RemX -= ix;
	x.m_RemY -= iy;
	if(ix)
		s_RawX.fetchAndAddOrdered(ix);
	if(iy)
		s_RawY.fetchAndAddOrdered(iy);
	s_RawActive.storeRelease(1);
}

void DrainRaw()
{
	RawX11* x = s_Raw;
	if(!x || !x->m_Display)
		return;
	while(x->m_Pending(x->m_Display) > 0)
	{
		XEvent e;
		x->m_NextEvent(x->m_Display, &e);
		if(e.xcookie.type != GenericEvent || e.xcookie.extension != x->m_Opcode)
			continue;
		if(!x->m_GetEventData(x->m_Display, &e.xcookie))
			continue;
		if(e.xcookie.evtype == XI_RawMotion)
			HandleRaw(*x, (const XIRawEvent*)e.xcookie.data);
		else if(e.xcookie.evtype == XI_HierarchyChanged)
			x->m_Relative.clear();
		x->m_FreeEventData(x->m_Display, &e.xcookie);
	}
}

void CloseRaw(RawX11* x)
{
	if(!x)
		return;
	delete x->m_Notifier;
	if(x->m_Display)
		x->m_CloseDisplay(x->m_Display);
	if(x->m_LibXi)
		dlclose(x->m_LibXi);
	if(x->m_LibX11)
		dlclose(x->m_LibX11);
	delete x;
}

void RemoveRawMouse()
{
	CloseRaw(s_Raw);
	s_Raw = 0;
	s_RawActive.storeRelease(0);
	s_RawX.fetchAndStoreOrdered(0);
	s_RawY.fetchAndStoreOrdered(0);
}
}

void AuRawMouse::Install()
{
	if(s_Raw || !qobject_cast<QGuiApplication*>(QCoreApplication::instance()))
		return;
	if(QGuiApplication::platformName() != QLatin1String("xcb"))
		return;
	RawX11* x = new RawX11;
	x->m_LibX11 = dlopen("libX11.so.6", RTLD_NOW | RTLD_LOCAL);
	x->m_LibXi = dlopen("libXi.so.6", RTLD_NOW | RTLD_LOCAL);
	bool ok = x->m_LibX11 && x->m_LibXi &&
			Resolve(x->m_LibX11, "XOpenDisplay", x->m_OpenDisplay) &&
			Resolve(x->m_LibX11, "XCloseDisplay", x->m_CloseDisplay) &&
			Resolve(x->m_LibX11, "XQueryExtension", x->m_QueryExtension) &&
			Resolve(x->m_LibX11, "XPending", x->m_Pending) &&
			Resolve(x->m_LibX11, "XNextEvent", x->m_NextEvent) &&
			Resolve(x->m_LibX11, "XGetEventData", x->m_GetEventData) &&
			Resolve(x->m_LibX11, "XFreeEventData", x->m_FreeEventData) &&
			Resolve(x->m_LibX11, "XFlush", x->m_Flush) &&
			Resolve(x->m_LibX11, "XConnectionNumber", x->m_ConnectionNumber) &&
			Resolve(x->m_LibX11, "XDefaultRootWindow", x->m_DefaultRootWindow) &&
			Resolve(x->m_LibXi, "XIQueryVersion", x->m_XIQueryVersion) &&
			Resolve(x->m_LibXi, "XISelectEvents", x->m_XISelectEvents) &&
			Resolve(x->m_LibXi, "XIQueryDevice", x->m_XIQueryDevice) &&
			Resolve(x->m_LibXi, "XIFreeDeviceInfo", x->m_XIFreeDeviceInfo);
	if(ok)
	{
		x->m_Display = x->m_OpenDisplay(0);
		ok = x->m_Display != 0;
	}
	int event = 0;
	int error = 0;
	if(ok)
		ok = x->m_QueryExtension(x->m_Display, "XInputExtension", &x->m_Opcode, &event, &error);
	if(ok)
	{
		int major = 2;
		int minor = 0;
		ok = x->m_XIQueryVersion(x->m_Display, &major, &minor) == Success && major >= 2;
	}
	if(ok)
	{
		unsigned char rawMask[XIMaskLen(XI_RawMotion)];
		memset(rawMask, 0, sizeof(rawMask));
		XISetMask(rawMask, XI_RawMotion);
		unsigned char hierMask[XIMaskLen(XI_RawMotion)];
		memset(hierMask, 0, sizeof(hierMask));
		XISetMask(hierMask, XI_HierarchyChanged);
		XIEventMask em[2];
		em[0].deviceid = XIAllMasterDevices;
		em[0].mask_len = sizeof(rawMask);
		em[0].mask = rawMask;
		em[1].deviceid = XIAllDevices;
		em[1].mask_len = sizeof(hierMask);
		em[1].mask = hierMask;
		ok = x->m_XISelectEvents(x->m_Display, x->m_DefaultRootWindow(x->m_Display), em, 2) == Success;
		x->m_Flush(x->m_Display);
	}
	if(!ok)
	{
		CloseRaw(x);
		return;
	}
	s_Raw = x;
	x->m_Notifier = new RawNotifier(x->m_ConnectionNumber(x->m_Display));
	DrainRaw();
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

int AuRawMouse::MonitorRefreshHz(quintptr)
{
	return 0;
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
