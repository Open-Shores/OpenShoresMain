//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|
// $Id: aulocatormap.cpp,v 1.32 2022/04/13 15:19:15 daveh Exp $
// Copyright (c) 2022 Hazeron Freehold LLC
// Portions copyright (c) 2026 OpenShores
// All rights reserved.
//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|

#include <algorithm>
#include <QHash>
#include "aulocatormap.h"
//
#include "aubeamoptions.h"
#include "aubeamvehicleoptions.h"
#include "auapp.h"
#include "auclientglobal.h"
#include "auframe.h"
#include "auterraininfo.h"
#include "augeolandform.h"
#include "auview.h"
#include "daatomlist.h"
#include "dabd.h"
#include "daperson.h"
#include "dasolarsystem.h"
#include "davehicle.h"
#include "daworldglobe.h"
#include "daworldringsection.h"
#include "dbcommodity.h"
#include "dgdata.h"
#include <QComboBox>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QRunnable>
#include <QSplitter>
#include <QTableWidget>
#include <QThread>
#include <QThreadPool>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <cstring>
#include <thread>
#include <vector>

void AuLocatorWorldMapDock::UpdateTitleShortcut()
{
	AuFrame* frame = auApp->Frame();
	QString control = frame->ControlBinding(AuFrame::CI_ToggleLocatorWorldMapUI);
	if(control.isEmpty())
		SetTitle(OriginalTitle());
	else
		SetTitle(OriginalTitle() + " (" + control + ")");
}

struct AuMapHeights
{
	AuId								worldId;
	int									kind;
	int									width;
	int									height;
	double								radius;
	float								minAlt;
	float								maxAlt;
	bool								valid;
	QVector<float>						alt;
	QVector<AuGlobeLLF>					wonders;
	QVector<quint16>						res;
	QAtomicInt							rows;
	QAtomicInt							done;
	QAtomicInt							cancel;
};

namespace
{
const quint32 c_HeightMapMagic = 0x57484d31;
const quint8 c_HeightMapVer = 4;

QString HeightMapFile(const AuId& id, int kind)
{
	return QDir(g_Au.CacheGame()).absoluteFilePath(QString(kind ? "WRM%1" : "WHM%1").arg(id.GetID()));
}

bool LoadHeights(AuMapHeights& hm, const QDateTime& modified)
{
	QFile f(HeightMapFile(hm.worldId, hm.kind));
	if(!f.open(QIODevice::ReadOnly))
		return false;
	QDataStream ds(&f);
	ds.setVersion(QDataStream::Qt_5_6);
	ds.setFloatingPointPrecision(QDataStream::SinglePrecision);
	quint32 magic = 0;
	quint8 ver = 0;
	QDateTime stored;
	qint32 w = 0, h = 0;
	ds >> magic >> ver >> stored >> w >> h;
	if(magic != c_HeightMapMagic || ver != c_HeightMapVer || stored != modified || w != hm.width || h != hm.height)
		return false;
	double radius = 0;
	float mn = 0, mx = 0;
	quint32 count = 0;
	ds >> radius >> mn >> mx >> count;
	QVector<AuGlobeLLF> wonders;
	for(quint32 i=0; i<count && i<64; i++)
	{
		float lon = 0, lat = 0;
		ds >> lon >> lat;
		wonders.append(AuGlobeLLF(lon, lat));
	}
	QByteArray data;
	ds >> data;
	data = qUncompress(data);
	if(ds.status() != QDataStream::Ok || data.size() != w*h*(hm.kind ? (int)sizeof(quint16) : (int)sizeof(float)))
		return false;
	hm.radius = radius;
	hm.minAlt = mn;
	hm.maxAlt = mx;
	hm.wonders = wonders;
	memcpy(hm.kind ? (void*)hm.res.data() : (void*)hm.alt.data(), data.constData(), data.size());
	return true;
}

void SaveHeights(const AuMapHeights& hm, const QDateTime& modified)
{
	if(!g_Au.CreateCacheGame())
		return;
	QFile f(HeightMapFile(hm.worldId, hm.kind));
	if(!f.open(QIODevice::WriteOnly))
		return;
	QDataStream ds(&f);
	ds.setVersion(QDataStream::Qt_5_6);
	ds.setFloatingPointPrecision(QDataStream::SinglePrecision);
	ds << c_HeightMapMagic << c_HeightMapVer << modified << (qint32)hm.width << (qint32)hm.height << hm.radius << hm.minAlt
			<< hm.maxAlt << (quint32)hm.wonders.count();
	for(int i=0; i<hm.wonders.count(); i++)
		ds << hm.wonders[i].Longitude() << hm.wonders[i].Latitude();
	if(hm.kind)
		ds << qCompress(QByteArray::fromRawData((const char*)hm.res.constData(), hm.res.size()*(int)sizeof(quint16)), 6);
	else
		ds << qCompress(QByteArray::fromRawData((const char*)hm.alt.constData(), hm.alt.size()*(int)sizeof(float)), 3);
}

const DaWorldLL* MapWorld(const DaAtom* atom)
{
	const DaWorldLL* world = dynamic_cast<const DaWorldLL*>(atom);
	if(dynamic_cast<const DaWorldGlobe*>(world) || dynamic_cast<const DaWorldRingSection*>(world))
		return world;
	return 0;
}

void SurveyRows(AuMapHeights* map, QAtomicInt* next, const DaWorldLL* llworld, const DaWorldGlobe* globe,
		const DaWorldRingSection* ring)
{
	AuMapHeights& hm = *map;
	for(;;)
	{
		int y = next->fetchAndAddRelaxed(1);
		if(y >= hm.height || hm.cancel.loadAcquire())
			break;
		double lat = PI/2 - PI*(y + .5)/hm.height;
		for(int x=0; x<hm.width; x++)
		{
			AuGlobeLL ll(PI*2*(x + .5)/hm.width - PI, lat);
			if(hm.kind)
				hm.res[y*hm.width + x] = (quint16)(ring ? ring->RockTypeAt(ll) : globe->LikelyDepositAt(ll));
			else
				hm.alt[y*hm.width + x] = (float)llworld->UndevelopedVirginTerrainAltitudeMSL(ll);
		}
		hm.rows.fetchAndAddRelaxed(1);
	}
}

class AuMapHeightJob : public QRunnable
{
public:
	QSharedPointer<AuMapHeights>		m_Map;

	AuMapHeightJob(const QSharedPointer<AuMapHeights>& map) : m_Map(map)
	{
	}

	virtual void run()
	{
		try
		{
			RunHeights();
		}
		catch(const std::bad_alloc&)
		{
			qWarning("warning: map height job out of memory");
			m_Map->done.storeRelease(1);
		}
	}

	void RunHeights()
	{
		AuMapHeights& hm = *m_Map;
		QDateTime modified;
		bool found = false;
		{
			const AuEther& etherium = g_Au.LockEtheriumDelete();
			const DaWorldLL* live = MapWorld(etherium.FindNormalAtom(hm.worldId));
			if(live)
			{
				found = true;
				modified = live->ModifyTime().UTC();
			}
			g_Au.UnlockEtheriumDelete();
		}
		if(found && LoadHeights(hm, modified))
		{
			hm.valid = true;
			hm.done.storeRelease(1);
			return;
		}
		DaWorldLL* world = 0;
		if(found)
		{
			const AuEther& etherium = g_Au.LockEtheriumDelete();
			const DaWorldLL* live = MapWorld(etherium.FindNormalAtom(hm.worldId));
			if(live)
				world = (DaWorldLL*)live->Clone();
			g_Au.UnlockEtheriumDelete();
		}
		if(!world)
		{
			hm.done.storeRelease(1);
			return;
		}

		const DaWorldGlobe* globe = dynamic_cast<const DaWorldGlobe*>(world);
		const DaWorldRingSection* ring = dynamic_cast<const DaWorldRingSection*>(world);
		hm.radius = ring ? ring->TerrainXSize()/(PI*2) : globe->SeaLevelRadius();
		QAtomicInt next(0);
		std::vector<std::thread> pool;
		int threads = MAX(QThread::idealThreadCount() - 1, 1);
		const DaWorldLL* llworld = world;
		for(int t=0; t<threads; t++)
			pool.emplace_back(SurveyRows, &hm, &next, llworld, globe, ring);
		for(size_t t=0; t<pool.size(); t++)
			pool[t].join();

		if(!hm.cancel.loadAcquire())
		{
			const AuGeologicalFeatures& geof = world->LockGeologicalFeatures();
			for(AuGeologicalFeatures::const_iterator gi = geof.cbegin(); gi != geof.cend(); gi++)
			{
				const AuGeoLandform* landform = dynamic_cast<const AuGeoLandform*>(*gi);
				if(landform && landform->IsWonder() && !hm.kind)
					hm.wonders.append(landform->LL());
			}
			world->UnlockGeologicalFeatures();
			float mn = 1e30f, mx = -1e30f;
			for(int i=0; i<hm.alt.size(); i++)
			{
				mn = MIN(mn, hm.alt[i]);
				mx = MAX(hm.alt[i], mx);
			}
			hm.minAlt = mn;
			hm.maxAlt = mx;
			hm.valid = true;
			SaveHeights(hm, modified);
		}
		delete world;
		hm.done.storeRelease(1);
	}
};

QRgb RampColor(const float stops[][4], int count, float t)
{
	t = MAX(MIN(1.f, t), 0.f);
	int i = 1;
	while(i < count - 1 && t > stops[i][0])
		i++;
	const float* a = stops[i - 1];
	const float* b = stops[i];
	float f = b[0] > a[0] ? MAX(MIN(1.f, (t - a[0])/(b[0] - a[0])), 0.f) : 0.f;
	return qRgb((int)((a[1] + (b[1] - a[1])*f)*255.f), (int)((a[2] + (b[2] - a[2])*f)*255.f),
			(int)((a[3] + (b[3] - a[3])*f)*255.f));
}

QRgb Shaded(QRgb c, float s)
{
	return qRgb(MIN(255, (int)(qRed(c)*s)), MIN(255, (int)(qGreen(c)*s)), MIN(255, (int)(qBlue(c)*s)));
}

bool RareResource(int cid)
{
	return cid != CID_Invalid && cid != CID_Stone && cid != CID_Ice;
}

bool SpreadResource(int cid)
{
	switch(cid)
	{
	case CID_Ore:
	case CID_Minerals:
	case CID_Coal:
	case CID_CrudeOil:
	case CID_GoldOre:
	case CID_Gems:
	case CID_Crystals:
	case CID_Radioactives:
		return true;
	default:
		return false;
	}
}

QRgb ResourceColor(int cid)
{
	switch(cid)
	{
	case CID_Invalid:				return qRgb(84, 84, 90);
	case CID_Stone:					return qRgb(128, 126, 120);
	case CID_Ice:					return qRgb(214, 232, 246);
	case CID_Ore:					return qRgb(184, 64, 36);
	case CID_Minerals:				return qRgb(232, 214, 150);
	case CID_Coal:					return qRgb(14, 14, 14);
	case CID_CrudeOil:				return qRgb(96, 44, 20);
	case CID_GoldOre:				return qRgb(250, 196, 0);
	case CID_Gems:					return qRgb(0, 150, 90);
	case CID_Crystals:				return qRgb(40, 200, 230);
	case CID_Radioactives:			return qRgb(160, 235, 30);
	case CID_Bolite:				return qRgb(255, 0, 204);
	case CID_Eludium:				return qRgb(85, 119, 255);
	case CID_Lumenite:				return qRgb(255, 170, 170);
	case CID_Phlogiston:			return qRgb(68, 85, 0);
	case CID_Polytaride:			return qRgb(136, 0, 136);
	case CID_Vulcanite:				return qRgb(0, 255, 204);
	case CID_Adamantite:			return qRgb(255, 119, 0);
	case CID_Viathol:				return qRgb(153, 102, 0);
	case CID_Xenocarbide:			return qRgb(187, 153, 204);
	case CID_Zerotrium:				return qRgb(136, 153, 17);
	case CID_Kryomethane:			return qRgb(0, 119, 119);
	case CID_Nebulex:				return qRgb(170, 102, 119);
	case CID_Neutronium:			return qRgb(0, 34, 255);
	case CID_TachyonPrecipitate:	return qRgb(119, 102, 153);
	default:
		break;
	}
	QColor c;
	c.setHsvF(fmod(cid*.6180339887, 1.), .7, .9);
	return c.rgb();
}

QRgb Mixed(QRgb a, QRgb b, float f)
{
	return qRgb((int)(qRed(a) + (qRed(b) - qRed(a))*f), (int)(qGreen(a) + (qGreen(b) - qGreen(a))*f),
			(int)(qBlue(a) + (qBlue(b) - qBlue(a))*f));
}

QRgb HeatRamp(float t)
{
	static const QRgb stops[] = { qRgb(20, 20, 90), qRgb(110, 20, 140), qRgb(210, 40, 20), qRgb(250, 150, 20),
			qRgb(255, 250, 200) };
	float s = MAX(MIN(1.f, t), 0.f)*4;
	int i = MIN(3, (int)s);
	return Mixed(stops[i], stops[i + 1], s - i);
}

bool ByArea(const QPair<int, int>& a, const QPair<int, int>& b)
{
	return a.second > b.second;
}

int PlainRank(int cid)
{
	return cid == CID_Stone ? 0 : cid == CID_Ice ? 1 : 2;
}

bool ByPlainRank(const QPair<int, int>& a, const QPair<int, int>& b)
{
	return PlainRank(a.first) < PlainRank(b.first);
}

float AltAt(const float* a, int W, int H, int x, int y)
{
	x = (x + W) % W;
	y = MAX(MIN(H - 1, y), 0);
	return a[y*W + x];
}

float HeightAt(const AuMapHeights& hm, int x, int y)
{
	x = (x + hm.width) % hm.width;
	y = MAX(MIN(hm.height - 1, y), 0);
	return hm.alt[y*hm.width + x];
}

float HeatCell(const QVector<float>& grid, int GW, int GH, int gx, int gy)
{
	gx = (gx % GW + GW) % GW;
	gy = MAX(MIN(GH - 1, gy), 0);
	return grid[gy*GW + gx];
}

float HeatAt(const QVector<float>& grid, int GW, int GH, float fx, float fy)
{
	int x0 = (int)floor(fx), y0 = (int)floor(fy);
	float tx = fx - x0, ty = fy - y0;
	return (HeatCell(grid, GW, GH, x0, y0)*(1 - tx) + HeatCell(grid, GW, GH, x0 + 1, y0)*tx)*(1 - ty) +
			(HeatCell(grid, GW, GH, x0, y0 + 1)*(1 - tx) + HeatCell(grid, GW, GH, x0 + 1, y0 + 1)*tx)*ty;
}

QRectF ScaledRect(const QRect& r, double k)
{
	return QRectF(r.x()*k, r.y()*k, r.width()*k, r.height()*k);
}
}

void AuLocatorMapWidget::BuildModeImage()
{
	m_ModeImage = QImage();
	m_ModeImageMode = m_MapMode;
	if(m_MapMode == 3)
	{
		BuildResourceImage();
		return;
	}
	if(m_MapMode == 4)
	{
		BuildHeatImage();
		return;
	}
	if(!m_Heights || !m_Heights->valid || m_MapMode == 0)
		return;
	const AuMapHeights& hm = *m_Heights;
	int W = hm.width, Hh = hm.height;
	const float* a = hm.alt.constData();
	static const float land[][4] =
	{
		{ 0.f, .23f, .45f, .25f }, { .2f, .5f, .66f, .33f }, { .42f, .82f, .76f, .45f }, { .62f, .62f, .44f, .27f },
		{ .82f, .55f, .52f, .5f }, { 1.f, .96f, .96f, .96f }
	};
	static const float sea[][4] = { { 0.f, .62f, .82f, .93f }, { .35f, .3f, .55f, .78f }, { 1.f, .06f, .18f, .38f } };
	static const float paper[][4] = { { 0.f, .9f, .93f, .82f }, { .5f, .94f, .9f, .78f }, { 1.f, .97f, .95f, .92f } };
	bool topo = m_MapMode == 2;
	float landRange = MAX(hm.maxAlt, 1.f);
	float seaRange = MAX(-hm.minAlt, 1.f);
	static const float steps[] = { 1, 2, 5, 10, 20, 25, 50, 100, 200, 250, 500, 1000, 2000, 5000 };
	float rawStep = MAX(seaRange, landRange)/FeetPerMeter()/12.f;
	float stepM = steps[sizeof(steps)/sizeof(steps[0]) - 1];
	for(size_t i=0; i<sizeof(steps)/sizeof(steps[0]); i++)
		if(steps[i] >= rawStep)
		{
			stepM = steps[i];
			break;
		}
	float interval = stepM*FeetPerMeter();
	double dy = m_IsRingSection ? PI*2*hm.radius/W : PI*hm.radius/Hh;
	double lx = -.5, ly = .5, lz = .7071;
	double ll = sqrt(lx*lx + ly*ly + lz*lz);
	double exaggerate = 1.5;

	m_ModeImage = QImage(W, Hh, QImage::Format_RGB32);
	for(int y=0; y<Hh; y++)
	{
		double lat = PI/2 - PI*(y + .5)/Hh;
		double dx = (m_IsRingSection ? 1. : MAX(cos(lat), .05))*PI*2*hm.radius/W;
		QRgb* line = (QRgb*)m_ModeImage.scanLine(y);
		for(int x=0; x<W; x++)
		{
			float h = AltAt(a, W, Hh, x, y);
			double gx = (AltAt(a, W, Hh, x + 1, y) - AltAt(a, W, Hh, x - 1, y))/(2*dx)*exaggerate;
			double gy = (AltAt(a, W, Hh, x, y - 1) - AltAt(a, W, Hh, x, y + 1))/(2*dy)*exaggerate;
			double nl = sqrt(gx*gx + gy*gy + 1);
			float shade = (float)MAX(MIN(1.6, (-gx*lx - gy*ly + lz)/nl/ll/(lz/ll)), 0.);
			QRgb c;
			if(!topo)
			{
				c = h >= 0 ? RampColor(land, 6, h/landRange) : RampColor(sea, 3, sqrt(-h/seaRange));
				c = Shaded(c, h >= 0 ? .45f + .55f*shade : .88f + .12f*shade);
			}
			else
			{
				if(h >= 0)
					c = Shaded(RampColor(paper, 3, h/landRange), .82f + .18f*MIN(shade, 1.2f));
				else
					c = Mixed(qRgb(214, 234, 244), qRgb(150, 196, 226), MIN(1.f, sqrt(-h/seaRange)));
				float hr = AltAt(a, W, Hh, x + 1, y), hd = AltAt(a, W, Hh, x, y + 1);
				if((h >= 0) != (hr >= 0) || (h >= 0) != (hd >= 0))
					c = qRgb(40, 100, 150);
				else
				{
					int b = (int)floor(h/interval), br = (int)floor(hr/interval), bd = (int)floor(hd/interval);
					if(b != br || b != bd)
					{
						int edge = MAX(MAX(bd, br), b);
						bool index = edge % 5 == 0;
						if(h >= 0)
							c = Mixed(c, index ? qRgb(110, 62, 24) : qRgb(160, 108, 60), index ? .85f : .45f);
						else if(index)
							c = Mixed(c, qRgb(70, 130, 175), .45f);
					}
				}
			}
			line[x] = c;
		}
	}
	if(topo && !hm.wonders.isEmpty())
	{
		QPainter p(&m_ModeImage);
		p.setRenderHint(QPainter::Antialiasing, true);
		for(int i=0; i<hm.wonders.count(); i++)
		{
			QPointF pt((hm.wonders[i].Longitude() + PI)/(PI*2)*W, (PI/2 - hm.wonders[i].Latitude())/PI*Hh);
			p.setPen(QPen(QColor(90, 30, 20), 2));
			p.setBrush(Qt::NoBrush);
			p.drawEllipse(pt, 7, 7);
			p.setBrush(QColor(90, 30, 20));
			p.drawEllipse(pt, 2, 2);
		}
	}
}

void AuLocatorMapWidget::BuildResourceImage()
{
	if(!m_Resources || !m_Resources->valid)
		return;
	const AuMapHeights& rm = *m_Resources;
	bool heights = m_Heights && m_Heights->valid && m_Heights->worldId == rm.worldId;
	m_ModeImage = QImage(rm.width, rm.height, QImage::Format_RGB32);
	QHash<int, int> legendCount;
	for(int y=0; y<rm.height; y++)
	{
		QRgb* line = (QRgb*)m_ModeImage.scanLine(y);
		for(int x=0; x<rm.width; x++)
		{
			int cid = rm.res[y*rm.width + x];
			legendCount[cid]++;
			bool mineral = RareResource(cid);
			QRgb c = ResourceColor(cid);
			if(heights)
			{
				const AuMapHeights& hm = *m_Heights;
				int hx = x*hm.width/rm.width, hy = y*hm.height/rm.height;
				float h = HeightAt(hm, hx, hy);
				if(h < 0)
					c = Mixed(c, qRgb(12, 28, 60), mineral ? .4f : .65f);
				else
				{
					double lat = PI/2 - PI*(hy + .5)/hm.height;
					double dx = (m_IsRingSection ? 1. : MAX(cos(lat), .05))*PI*2*hm.radius/hm.width;
					double dy = m_IsRingSection ? PI*2*hm.radius/hm.width : PI*hm.radius/hm.height;
					double gx = (HeightAt(hm, hx + 1, hy) - HeightAt(hm, hx - 1, hy))/(2*dx)*1.5;
					double gy = (HeightAt(hm, hx, hy - 1) - HeightAt(hm, hx, hy + 1))/(2*dy)*1.5;
					double shade = MAX(MIN(1.4, (gx*.5 - gy*.5 + .7071)/sqrt(gx*gx + gy*gy + 1)/.7071), 0.);
					c = Shaded(c, mineral ? (float)(.85 + .15*MIN(1., shade)) : (float)(.6 + .4*shade));
				}
			}
			line[x] = c;
		}
	}
	m_ResLegend.clear();
	QVector<QPair<int, int> > deposits, exotics, plain;
	for(QHash<int, int>::const_iterator li = legendCount.cbegin(); li != legendCount.cend(); li++)
	{
		if(SpreadResource(li.key()))
			deposits.append(qMakePair(li.key(), li.value()));
		else if(RareResource(li.key()))
			exotics.append(qMakePair(li.key(), li.value()));
		else
			plain.append(qMakePair(li.key(), li.value()));
	}
	std::sort(deposits.begin(), deposits.end(), ByArea);
	std::sort(exotics.begin(), exotics.end(), ByArea);
	std::sort(plain.begin(), plain.end(), ByPlainRank);
	m_ResLegend << deposits << exotics << plain;
	int r = 3;
	QImage base = m_ModeImage.copy();
	for(int y=0; y<rm.height; y++)
		for(int x=0; x<rm.width; x++)
		{
			if(!SpreadResource(rm.res[y*rm.width + x]))
				continue;
			QRgb c = base.pixel(x, y);
			for(int dy=-r; dy<=r; dy++)
				for(int dx=-r; dx<=r; dx++)
				{
					int d = dx*dx + dy*dy;
					int yy = y + dy;
					if(d > r*r || yy < 0 || yy >= rm.height)
						continue;
					int xx = (x + dx + rm.width) % rm.width;
					if(RareResource(rm.res[yy*rm.width + xx]))
						continue;
					m_ModeImage.setPixel(xx, yy, d >= (r - 1)*(r - 1) + 1 ? Shaded(c, .75f) : c);
				}
		}
}

void AuLocatorMapWidget::BuildHeatImage()
{
	double heatAspect = (double)m_PlanetImage.height()/MAX(m_PlanetImage.width(), 1);
	int GW = 256, GH = m_IsRingSection ? MAX(qRound(GW*heatAspect), 4) : 128, R = 5;
	float sigma = 1.6f;
	QVector<float> grid(GW*GH, 0.f);
	for(int i=0; i + 2 < m_Heat.size(); i += 3)
	{
		float gx = (m_Heat[i] + PIf)/(PIf*2)*GW - .5f;
		float gy = (1.f - (m_Heat[i + 1] + PIf/2)/PIf)*GH - .5f;
		float vol = m_Heat[i + 2];
		int cx = qRound(gx), cy = qRound(gy);
		for(int dy=-R; dy<=R; dy++)
		{
			int yy = cy + dy;
			if(yy < 0 || yy >= GH)
				continue;
			for(int dx=-R; dx<=R; dx++)
			{
				float ex = cx + dx - gx, ey = cy + dy - gy;
				int xx = ((cx + dx) % GW + GW) % GW;
				grid[yy*GW + xx] += vol*exp(-(ex*ex + ey*ey)/(2*sigma*sigma));
			}
		}
	}
	float peak = 0;
	for(int i=0; i<grid.size(); i++)
		peak = MAX(grid[i], peak);
	float ref = 2000.f;
	float norm = log1p(MAX(100000.f, peak)/ref);
	bool heights = m_Heights && m_Heights->valid && m_Heights->worldId == m_PlanetId;
	int W = 1024, H = m_IsRingSection ? MAX(qRound(W*heatAspect), 8) : 512;
	m_ModeImage = QImage(W, H, QImage::Format_RGB32);
	for(int y=0; y<H; y++)
	{
		QRgb* line = (QRgb*)m_ModeImage.scanLine(y);
		for(int x=0; x<W; x++)
		{
			int gray = 60;
			if(heights)
			{
				const AuMapHeights& hm = *m_Heights;
				int hx = x*hm.width/W, hy = y*hm.height/H;
				if(HeightAt(hm, hx, hy) < 0)
					gray = 35;
				else
				{
					double lat = PI/2 - PI*(hy + .5)/hm.height;
					double dx = (m_IsRingSection ? 1. : MAX(cos(lat), .05))*PI*2*hm.radius/hm.width;
					double dy = m_IsRingSection ? PI*2*hm.radius/hm.width : PI*hm.radius/hm.height;
					double gx = (HeightAt(hm, hx + 1, hy) - HeightAt(hm, hx - 1, hy))/(2*dx)*1.5;
					double gy = (HeightAt(hm, hx, hy - 1) - HeightAt(hm, hx, hy + 1))/(2*dy)*1.5;
					double shade = MAX(MIN(1.4, (gx*.5 - gy*.5 + .7071)/sqrt(gx*gx + gy*gy + 1)/.7071), 0.);
					gray = (int)(55 + 50*shade);
				}
			}
			float h = HeatAt(grid, GW, GH, (x + .5f)*GW/W - .5f, (y + .5f)*GH/H - .5f);
			float t = h > 0 ? log1p(h/ref)/norm : 0.f;
			line[x] = Mixed(qRgb(gray, gray, gray), HeatRamp(t), MIN(1.f, t*2.5f));
		}
	}
}

bool AuLocatorMapWidget::HeatReady()
{
	if(m_HeatAskWorld != m_PlanetId || !m_HeatAsked.isValid() || m_HeatAsked.elapsed()/d_MSecPerSec > 60)
	{
		m_HeatAskWorld = m_PlanetId;
		m_HeatAsked.restart();
		auApp->RequestStructureHeat(m_PlanetId);
	}
	return m_HeatWorld == m_PlanetId;
}

void AuLocatorMapWidget::StructureHeatReceived(AuId worldId, QByteArray heat)
{
	QDataStream in(heat);
	in.setVersion(QDataStream::Qt_4_1);
	m_Heat.clear();
	in >> m_Heat;
	m_HeatWorld = worldId;
	if(m_MapMode == 4)
		m_ModeImage = QImage();
	update();
}

bool AuLocatorMapWidget::SurveyReady(QSharedPointer<AuMapHeights>& map, int kind, int width, int height)
{
	if(!map || map->worldId != m_PlanetId)
	{
		if(map)
			map->cancel.storeRelease(1);
		map = QSharedPointer<AuMapHeights>(new AuMapHeights);
		map->worldId = m_PlanetId;
		map->kind = kind;
		map->width = width;
		map->height = height;
		map->radius = 0;
		map->minAlt = 0;
		map->maxAlt = 0;
		map->valid = false;
		if(kind)
			map->res.resize(width*height);
		else
			map->alt.resize(width*height);
		m_ModeImage = QImage();
		QThreadPool::globalInstance()->start(new AuMapHeightJob(map));
	}
	return map->done.loadAcquire() != 0;
}

void AuLocatorMapWidget::leaveEvent(QEvent* e)
{
	QWidget::leaveEvent(e);
	m_HoverPos = QPoint(-1, -1);
}

void AuLocatorMapWidget::SetMapMode(int mode)
{
	m_MapMode = MAX(MIN(4, mode), 0);
	update();
}

//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|

AuLocatorMapWidget::AuLocatorMapWidget(QWidget* parent) : QWidget(parent), m_Cursor(QPixmap(":data/CrossHairCursor.png"), 32,32)
{
	m_CanBeamOver = false;
	m_CanBeamVehicle = false;
	m_CenterLat = 0;
	m_CenterLong = 0;
	m_CompassLoc = QPoint(-1,-1);
	m_CompassSize = 0;
	m_FollowPerson = true;
	m_IsCrew = false;
	m_IsNewbieEmperor = false;
	m_IsRingSection = false;
	m_LeftButtonMode = 0;
	m_MagnifierScale = 1;
	m_HoverPos = QPoint(-1, -1);
	m_MapMode = 0;
	m_ModeImageMode = 0;
	m_PlanetLatDivs = 0;
	m_PlanetLonDivs = 0;
	m_Scale = 1;
	m_SunlightEnable = g_Au.Settings().readBoolEntry("Widget/LocatorMap/ShowSunlight", true);
	m_timer = 0;
	connect(auApp, SIGNAL(StructureHeatReceived(AuId, QByteArray)), SLOT(StructureHeatReceived(AuId, QByteArray)));

	setAttribute(Qt::WA_OpaquePaintEvent, true);
	setCursor(m_Cursor);
	setMouseTracking(true);
}

AuLocatorMapWidget::~AuLocatorMapWidget()
{
	if(m_Heights)
		m_Heights->cancel.storeRelease(1);
	if(m_Resources)
		m_Resources->cancel.storeRelease(1);
}

void AuLocatorMapWidget::showEvent(QShowEvent* event)
{
	QWidget::showEvent(event);

	// Create a timer to keep this page updated.
	if(!m_timer)
	{
		m_timer = new QTimer(this);
		connect(m_timer, SIGNAL(timeout()), SLOT(UpdateContents()));
	}
	if(!m_timer->isActive())
		m_timer->start(500);
}

QSize AuLocatorMapWidget::sizeHint() const
{
	return QSize(800,400);
}

void AuLocatorMapWidget::UpdateContents()
{
	if(!isVisible())
	{
		// Kill the timer. It will be restarted during the next showEvent.
		if(m_timer && m_timer->isActive())
			m_timer->stop();
		return;
	}
	update();
}

void AuLocatorMapWidget::paintEvent(QPaintEvent* pe)
{
	QPainter p(this);

	// Fill background with a dark color.
	QBrush brBack(QColor(0,0,0));
	p.fillRect(0,0, width(),height(), brBack);

	QString slonglat, scity, sdev, shipname, shipinfo, secDesc, secName, sysNameDesc, oat, wx, wind;
	QString sysPos, secPos, galPos, galName;
	AuView* pView = auApp->Frame()->View();
	INDUSTRYID iid;
	SPACECRAFT_STRUCTURE shipStruct;
	BODY_TYPE bodyType;
	double rheading = pView->GetLocationInfo(m_PlanetName, bodyType, slonglat, scity, sdev, iid, shipname, shipinfo, shipStruct,
			sysNameDesc, secDesc, secName, oat, wx, wind, sysPos, secPos, galPos, galName);

	// Draw planet map, if we have one.
	// Lock the root and find the scene atom.
	bool isExplored = false;
	int resourceZone = -1;
	int rotdir = 0;
	QString latZone;
	QString terType;
	QString devType;
	QColor devColor;
	m_PlanetLatDivs = 0;	// Unless we find a planet.
	m_PlanetLonDivs = 0;	// Unless we find a planet.
	bool isPlanetoid = false;
	DaPerson* person;
	pView->LockSceneAtom(&person);
	if(person)
	{
		m_IsCrew = !person->SpawnShip().IsNull();
		m_IsNewbieEmperor = person->IsNewbieEmperor();
		const DaWorldLL* llworld = person->FindParentWorldInEnv();
		if(llworld)
		{
			isPlanetoid = llworld->IsPlanetoidSize();
			if(llworld->SurfaceImage())
				m_PlanetImage = *llworld->SurfaceImage();
			if(!m_PlanetImage.isNull())
			{
				// Globe world with a surface image.
				rotdir = llworld->DirectionOfRotation();
				if(!llworld->Is(m_PlanetId))
				{
					m_FollowPerson = true;							// Planet changed so resume following person.
					m_FogOfWarImg = QImage();
					m_SunlightMap = QImage();						// Sunlight map is no longer valid.
				}
				m_PlanetId = llworld->Id();
				if(dynamic_cast<const DaWorldRingSection*>(llworld))
					m_IsRingSection = true;
				else
					m_IsRingSection = false;
				m_SystemId = llworld->FindParentSolarSystem()->Id();

				// Determine if the person can request advanced beam-over options on the voice channel.
				m_CanBeamOver = false;
				m_CanBeamVehicle = false;
				if(person->InVehicleTransporter() != SPOT_Invalid)
				{
					// Person is aboard a ship in a transporter room.
					DaCapsule* ship = person->FindParentCapsuleInEnv();
					if(ship)
						m_CanBeamVehicle = true;
				}
				else if(person->InTransporterRoom())
				{
					// Person is aboard a ship in a transporter room.
					DaCapsule* ship = person->FindParentCapsuleInEnv();
					if(ship)
						m_CanBeamOver = true;
				}

				// Determine the person's location on the map, in map pixel coordinates.
				AuGlobeLLF personLL = person->GlobeLL();
				if(m_FollowPerson)
				{
					m_CenterLong = personLL.Longitude();
					m_CenterLat = personLL.Latitude();
				}

				// On globe type worlds, we will store the pixel dimensions of the surface image.
				m_PlanetLonDivs = m_PlanetImage.width();
				m_PlanetLatDivs = m_PlanetImage.height();

				// Draw night/day into a bitmap that corresponds to the surface image of the planet.
				if(m_SunlightEnable)
				{
					bool updateSunlight = false;
					if(m_SunlightMap.isNull() || m_SunlightMap.size() != m_PlanetImage.size())
					{
						m_SunlightMap = QImage(m_PlanetImage.size(), QImage::Format_ARGB32);
						updateSunlight = true;
					}
					else if(!m_SunlightTime.isValid() || m_SunlightTime.elapsed()/d_MSecPerSec > 60)
						updateSunlight = true;

					if(updateSunlight)
					{
						//qDebug() << "AuLocatorMapWidget::paintEvent updateSunlight" << llworld->Id() << m_SunlightMap.size();
						m_SunlightMap.fill(qRgba(0,0,0,0));
						for(int ix=0; ix<m_SunlightMap.width(); ix++)
						{
							// Determine longitude of the pixel at (ix,iy).
							float lon = PIf*2.f * (float)ix / (float)m_PlanetLonDivs - PIf;

							for(int iy=0; iy<m_SunlightMap.height(); iy++)
							{
								// Determine latitude of the pixel at (ix,iy).
								float lat = PIf/2.f - PIf * ((float)iy / (float)m_PlanetLatDivs);

								// Calculate light level at the location.
								AuPoint surfLoc = llworld->LocOfLL(AuGlobeLLF(lon, lat));
								float sunlight = llworld->QuerySunlight(surfLoc);

								// Calculate darkness factor for sunlight overlay.
								quint8 darkness;
								if(sunlight >= 1.f)
									darkness = 0;
								else
									darkness = (255 - (quint8)(sunlight * 255.f)) * 9 / 10;

								m_SunlightMap.setPixel(QPoint(ix,iy), qRgba(0,0,0,darkness));
							}
						}
						m_SunlightTime.restart();
					}
				}

				int sxpos = (personLL.Longitude() + PIf) / (PIf*2) * m_PlanetLonDivs;	// map pixel location of person
				int sypos = (1.f - (personLL.Latitude() + PIf/2) / PIf) * m_PlanetLatDivs;		// map pixel location of person

				// Center point of map display.
				AuGlobeLL mapLL(m_CenterLong, m_CenterLat);
				slonglat = mapLL.ToString();
				int mxpos = (mapLL.Longitude() + PIf) / (PIf*2) * m_PlanetLonDivs;	// map pixel location of center point
				int mypos = (1.f - (mapLL.Latitude() + PIf/2) / PIf) * m_PlanetLatDivs;	// map pixel location of center point

				const QImage* mapImage = &m_PlanetImage;
				QString survey;
				if(m_MapMode && (m_IsRingSection || dynamic_cast<const DaWorldGlobe*>(llworld)))
				{
					int heightW = 2048, heightH = 1024, resW = 1024, resH = 512;
					if(m_IsRingSection)
					{
						double aspect = (double)m_PlanetImage.width()/m_PlanetImage.height();
						heightW = MAX(MIN(8192, (int)sqrt(2097152.*aspect)), 256);
						heightH = MAX(qRound(heightW/aspect), 8);
						resW = MAX(MIN(4096, (int)sqrt(524288.*aspect)), 128);
						resH = MAX(qRound(resW/aspect), 4);
					}
					bool heightsDone = SurveyReady(m_Heights, 0, heightW, heightH);
					bool resDone = m_MapMode != 3 || SurveyReady(m_Resources, 1, resW, resH);
					bool heatDone = m_MapMode != 4 || HeatReady();
					if(heightsDone && resDone && heatDone)
					{
						if(m_ModeImage.isNull() || m_ModeImageMode != m_MapMode)
							BuildModeImage();
						if(!m_ModeImage.isNull())
							mapImage = &m_ModeImage;
					}
					else if(!heightsDone)
						survey = tr("Surveying terrain %1%").arg(m_Heights->rows.loadAcquire()*100/m_Heights->height);
					else if(!resDone)
						survey = tr("Surveying resources %1%").arg(m_Resources->rows.loadAcquire()*100/m_Resources->height);
					else
						survey = tr("Scanning structures");
				}
				double k = mapImage == &m_PlanetImage ? 1. : (double)mapImage->width()/m_PlanetImage.width();

				// Draw the map.
				int szx = round(m_PlanetLonDivs * m_Scale);
				int szy = round(m_PlanetLatDivs * m_Scale);
				int mapx = width()/2 - szx/2;										// Centered in display area.
				int mapy = height()/2 - round(mypos * m_Scale);						// Center of display area.
				QRect rcmap(mapx,mapy, szx,szy);		// Destination rectangle for the map.
				int dispwid = m_PlanetImage.width();
				QImage img(qRound(dispwid*k), qRound(m_PlanetImage.height()*k), QImage::Format_ARGB32);
				QPainter p2(&img);
				p2.scale(k, k);
				if(!m_IsRingSection && mxpos < dispwid/2)
				{
					// The xpos is far enough left in the map strip that we must draw it in two pieces.
					int endWid = dispwid/2 - mxpos;
					int begWid = dispwid - endWid;
					QRect rcsrc1(0,0, begWid,m_PlanetImage.height());
					QRect rcsrc2(m_PlanetImage.width() - endWid,0, endWid,m_PlanetImage.height());

					// Draw the two pieces into a single image that we will stretch into the zoom rectangle.
					p2.drawImage(QRect(0,0,endWid,rcsrc2.height()), *mapImage, ScaledRect(rcsrc2, k));
					p2.drawImage(QRect(endWid,0,begWid,rcsrc1.height()), *mapImage, ScaledRect(rcsrc1, k));

					if(!m_FogOfWarImg.isNull())
					{
						// Overlay fog of war.
						p2.drawImage(QRect(0,0,endWid,rcsrc2.height()), m_FogOfWarImg, rcsrc2);
						p2.drawImage(QRect(endWid,0,begWid,rcsrc1.height()), m_FogOfWarImg, rcsrc1);
					}

					if(m_SunlightEnable)
					{
						// Overlay pieces of the sunlight image into a single image that we will stretch into the zoom rectangle.
						p2.drawImage(QRect(0,0,endWid,rcsrc2.height()), m_SunlightMap, rcsrc2);
						p2.drawImage(QRect(endWid,0,begWid,rcsrc1.height()), m_SunlightMap, rcsrc1);
					}
				}
				else if(!m_IsRingSection && mxpos > m_PlanetImage.width() - dispwid)
				{
					// The xpos is far enough right in the map strip that we must draw it in two pieces.
					int begWid = mxpos - (m_PlanetImage.width() - dispwid/2);
					int endWid = dispwid - begWid; 
					QRect rcsrc1(0,0, begWid,m_PlanetImage.height());
					QRect rcsrc2(m_PlanetImage.width() - endWid,0, endWid,m_PlanetImage.height());
					
					// Draw the two pieces into a single image that we will stretch into the zoom rectangle.
					p2.drawImage(QRect(0,0,endWid,rcsrc2.height()), *mapImage, ScaledRect(rcsrc2, k));
					p2.drawImage(QRect(endWid,0,begWid,rcsrc1.height()), *mapImage, ScaledRect(rcsrc1, k));

					if(!m_FogOfWarImg.isNull())
					{
						// Overlay fog of war.
						p2.drawImage(QRect(0,0,endWid,rcsrc2.height()), m_FogOfWarImg, rcsrc2);
						p2.drawImage(QRect(endWid,0,begWid,rcsrc1.height()), m_FogOfWarImg, rcsrc1);
					}

					if(m_SunlightEnable)
					{
						// Overlay pieces of the sunlight image into a single image that we will stretch into the zoom rectangle.
						p2.drawImage(QRect(0,0,endWid,rcsrc2.height()), m_SunlightMap, rcsrc2);
						p2.drawImage(QRect(endWid,0,begWid,rcsrc1.height()), m_SunlightMap, rcsrc1);
					}
				}
				else
				{
					// The xpos is centered in the map strip enough that we can just grab the chunk we need.
					QRect rcsrc(mxpos - dispwid/2,0, dispwid,m_PlanetImage.height());
					p2.drawImage(QRect(0,0,dispwid,m_PlanetImage.height()), *mapImage, ScaledRect(rcsrc, k));

					if(!m_FogOfWarImg.isNull())
					{
						// Overlay fog of war.
						p2.drawImage(QRect(0,0,dispwid,m_FogOfWarImg.height()), m_FogOfWarImg, rcsrc);
					}

					if(m_SunlightEnable)
					{
						// Overlay the sunlight image.
						p2.drawImage(QRect(0,0,dispwid,m_PlanetImage.height()), m_SunlightMap, rcsrc);
					}
				}

				p2.end();
				p.drawImage(rcmap, img);
				if(!survey.isEmpty())
				{
					p.setPen(QColor(255, 255, 255));
					p.drawText(QRect(0, 6, width(), 20), Qt::AlignHCenter | Qt::AlignTop, survey);
				}

				// Calculate person's current location, which could be outside the visible map area on a ringworld.
				int scx = round((float)mapx + (dispwid/2+(sxpos-mxpos)) * m_Scale + m_Scale/2);
				int mapWidth = round(m_PlanetImage.width() * m_Scale);
				if(scx < mapx)
					scx += mapWidth;
				if(scx >= mapx + szx)
					scx -= mapWidth;	// On ringworld, could end up in nonvisible area, i.e. less than mapx.
				if(scx >= mapx)
				{
					// Draw a blip at the person's current location.
					int scy = round((float)mapy + (mypos+(sypos-mypos))*m_Scale + m_Scale/2);	// Scaled/centered in its map cell.

					// Select the appropriate image
					QImage img;
					if(person->IsInSpacecraft())
					{
						const DaVessel* ship = person->FindParentVesselInEnv();
						if(ship)
						{
							POLITICAL_STANCE stance = PoliticalStance(person->EmpireId(), ship->EmpireId());
							bool shields = ship->ShieldsWorkingAndUp();
							SPACECRAFT_STRUCTURE structure = ship->Structure();
							if(shields)
							{
								switch(structure)
								{
								case SC_Count:
								case SC_Deprecated:
									break;
								case SC_Hull:
									{
										const char* icons[] =
										{
											":data/BlipSpacecraftHullFriend.png",
											":data/BlipSpacecraftHullNeutral.png",
											":data/BlipSpacecraftHullEnemy.png",
											":data/BlipSpacecraftHullEmpire.png",
											":data/BlipSpacecraftHullEmpire.png",
										};
										img.load(icons[stance]);
									}
									break;
								case SC_Starship:
									{
										const char* icons[] =
										{
											":data/BlipStarshipFriendS.png",
											":data/BlipStarshipNeutralS.png",
											":data/BlipStarshipEnemyS.png",
											":data/BlipStarshipEmpireS.png",
											":data/BlipStarshipEmpireS.png",
										};
										img.load(icons[stance]);
									}
									break;
								case SC_Spaceship:
									{
										const char* icons[] =
										{
											":data/BlipSpaceshipFriendS.png",
											":data/BlipSpaceshipNeutralS.png",
											":data/BlipSpaceshipEnemyS.png",
											":data/BlipSpaceshipEmpireS.png",
											":data/BlipSpaceshipEmpireS.png",
										};
										img.load(icons[stance]);
									}
									break;
								case SC_Station:
									{
										const char* icons[] =
										{
											":data/BlipSpaceportFriendS.png",
											":data/BlipSpaceportNeutralS.png",
											":data/BlipSpaceportEnemyS.png",
											":data/BlipSpaceportEmpireS.png",
											":data/BlipSpaceportEmpireS.png",
										};
										img.load(icons[stance]);
									}
									break;
								}
							}
							else
							{
								switch(structure)
								{
								case SC_Count:
								case SC_Deprecated:
									break;
								case SC_Hull:
									{
										const char* icons[] =
										{
											":data/BlipSpacecraftHullFriend.png",
											":data/BlipSpacecraftHullNeutral.png",
											":data/BlipSpacecraftHullEnemy.png",
											":data/BlipSpacecraftHullEmpire.png",
											":data/BlipSpacecraftHullEmpire.png",
										};
										img.load(icons[stance]);
									}
									break;
								case SC_Starship:
									{
										const char* icons[] =
										{
											":data/BlipStarshipFriend.png",
											":data/BlipStarshipNeutral.png",
											":data/BlipStarshipEnemy.png",
											":data/BlipStarshipEmpire.png",
											":data/BlipStarshipEmpire.png",
										};
										img.load(icons[stance]);
									}
									break;
								case SC_Spaceship:
									{
										const char* icons[] =
										{
											":data/BlipSpaceshipFriend.png",
											":data/BlipSpaceshipNeutral.png",
											":data/BlipSpaceshipEnemy.png",
											":data/BlipSpaceshipEmpire.png",
											":data/BlipSpaceshipEmpire.png",
										};
										img.load(icons[stance]);
									}
									break;
								case SC_Station:
									{
										const char* icons[] =
										{
											":data/BlipSpaceportFriend.png",
											":data/BlipSpaceportNeutral.png",
											":data/BlipSpaceportEnemy.png",
											":data/BlipSpaceportEmpire.png",
											":data/BlipSpaceportEmpire.png",
										};
										img.load(icons[stance]);
									}
									break;
								}
							}
						}
					}
					else if(person->IsInBd())
					{
						const DaBd* bd = person->FindParentBdInEnv();
						if(bd)
						{
							POLITICAL_STANCE stance = PoliticalStance(person->EmpireId(), bd->EmpireId());
							const char* icons[] =
							{
								":data/BlipCityFriend.png",
								":data/BlipCityNeutral.png",
								":data/BlipCityEnemy.png",
								":data/BlipCityEmpire.png",
								":data/BlipCityEmpire.png",
							};
							img.load(icons[stance]);
						}
					}
					else if(person->IsInVehicle())
					{
						const DaVehicle* vehicle = dynamic_cast<const DaVehicle*>(person->Parent());
						if(vehicle)
						{
							POLITICAL_STANCE stance = PoliticalStance(person->EmpireId(), vehicle->EmpireId());
							switch(vehicle->CommodityId())
							{
							case CID_DirtBike:
							case CID_Bicycle:
							case CID_SUV:
							case CID_APC:
							case CID_FarmMachinery:
								{
									const char* icons[] =
									{
										":data/BlipVehicleFriend.png",
										":data/BlipVehicleNeutral.png",
										":data/BlipVehicleEnemy.png",
										":data/BlipVehicleEmpire.png",
										":data/BlipVehicleEmpire.png",
									};
									img.load(icons[stance]);
								}
								break;

							case CID_SailBoat:
							case CID_CommercialShip:
							case CID_Submarine:
								{
									const char* icons[] =
									{
										":data/BlipBoatFriend.png",
										":data/BlipBoatNeutral.png",
										":data/BlipBoatEnemy.png",
										":data/BlipBoatEmpire.png",
										":data/BlipBoatEmpire.png",
									};
									img.load(icons[stance]);
								}
								break;

							case CID_AdvSpaceFighter:
							case CID_SpaceFighter:
							case CID_SpaceTransport:
							case CID_SpaceRocket:
							case CID_Helicopter:
								{
									const char* icons[] =
									{
										":data/BlipAircraftFriend.png",
										":data/BlipAircraftNeutral.png",
										":data/BlipAircraftEnemy.png",
										":data/BlipAircraftEmpire.png",
										":data/BlipAircraftEmpire.png",
									};
									img.load(icons[stance]);
								}
								break;

							default:
								break;
							}
						}
					}
					else
					{
						// Just the person.
						const char* icons[] =
						{
							":data/BlipPersonEmpire.png",			// Not tied to a ship.
							":data/BlipCrewMateEmpire.png",
							":data/BlipCrewMateEmpire.png",
							":data/BlipCrewMateEmpire.png",
							":data/BlipCrewMateEmpire.png",
							":data/BlipCrewMateNeutral.png",		// Not valid for a person
							":data/BlipPassengerNeutral.png",		// Not valid for a person
							":data/BlipTroopEmpire.png",
							":data/BlipPassengerEmpire.png",
						};
						img.load(icons[person->SpawnShipBerthType()]);
					}

					if(img.isNull())
						img.load(":data/BlipPersonEmpire.png");

					if(AuTime::CurrentSecIsOdd())
					{
						int targSize = m_Scale * 8;
						QRect targ(scx - targSize/2, scy - targSize/2, targSize, targSize);
						QRect src(0,0,img.width(),img.height());

						// Draw lighted spot to help icon stand out.
						QImage imgSpot(":data/BrightSpot.png");
						QRect targSpot(scx - targSize*3/2, scy - targSize*3/2, targSize*3, targSize*3);
						QRect srcSpot(0,0,imgSpot.width(),imgSpot.height());
						p.drawImage(targSpot, imgSpot, srcSpot);

						// Draw icon.
						p.drawImage(targ, img, src);
					}
				}

				if(!m_FollowPerson)
				{
					// Draw crosshair at map center location when we're not following the person's location.
					int scx = round((float)mapx + dispwid/2 * m_Scale + m_Scale/2);
					int scy = round((float)mapy + mypos*m_Scale + m_Scale/2);	// Scaled and centered in its map cell.
					p.setPen(QPen(QColor(32,255,32,255), 0.f));
					p.drawLine(mapx,scy, scx-m_Scale,scy);
					p.drawLine(mapx+szx,scy, scx+m_Scale,scy);
					p.drawLine(scx,mapy, scx,scy-m_Scale);
					p.drawLine(scx,mapy+szy, scx,scy+m_Scale);
				}

				resourceZone = llworld->ResourceZone(m_CenterLong);
				isExplored = llworld->FogOfWarTest(person->Id(), person->EmpireId(), mapLL);

				AuTerrainInfo ter;
				llworld->QueryTerrain(ter, mapLL);
				if(ter.IsGasGiant())
				{
					// Determine terrain type.
					QString terTypes[TerrainTypes] =
					{
						QString("Crust"),						// HighlandForest
						QString("Crust"),						// HighlandSavanna
						QString("Crust"),						// HighlandDesert
						QString("Lithosphere"),					// LowlandForest
						QString("Lithosphere"),					// LowlandSavanna
						QString("Lithosphere"),					// LowlandDesert
						QString("Mantle"),						// SeaLevelForest
						QString("Mantle"),						// SeaLevelSavanna
						QString("Mantle"),						// SeaLevelDesert
						QString("Core"),						// Underwater
					};
					terType = terTypes[ter.TerrainType()];
				}
				else
				{
					// Determine if the terrain is polar.
					float iPolarLevel = llworld->PolarLatitude();
					if(iPolarLevel < PIf/2 && fabs(m_CenterLat) > iPolarLevel)
						latZone = tr("Polar");
					else
					{
						float iTropicLevel = llworld->TropicalLatitude();
						if(fabs(m_CenterLat) <= iTropicLevel)
							latZone = tr("Tropical");
						else
							latZone = tr("Temperate");
					}

					// Determine terrain type.
					QString terTypes[TerrainTypes] =
					{
						QString("Highland"),					// HighlandForest
						QString("Highland"),					// HighlandSavanna
						QString("Highland"),					// HighlandDesert
						QString("Lowland"),						// LowlandForest
						QString("Lowland"),						// LowlandSavanna
						QString("Lowland"),						// LowlandDesert
						QString("Sea Level"),					// SeaLevelForest
						QString("Sea Level"),					// SeaLevelSavanna
						QString("Sea Level"),					// SeaLevelDesert
						QString("Below Sea Level"),				// Underwater
					};
					terType = terTypes[ter.TerrainType()];
				}
				double alt = llworld->TerrainAltitudeMSL(mapLL) / FeetPerMeter();
				terType += QString(", %L1m MSL, Foliage %2")
					.arg(alt, 0,'f',2)
					.arg(ter.m_byFoliage);

				// Development present
				DaBd* bd = llworld->FindBdContaining(llworld->LocOfLL(mapLL), FIND_SkipLandscapers);
				if(bd)
				{
					// Start with city name and assigned name, if any.
					devType = bd->CityName();
					QString name = bd->AssignedName();

					// Empire name
					QString empName;
					const DgData& gd = g_Au.LockDataForRead();
					gd.EmpireName(bd->EmpireId(), empName);
					QString indName = gd.IndustryName(bd->IndustryId());
					g_Au.UnlockData();

					if(!devType.isEmpty() && !name.isEmpty())
						devType = QString("%1 %2, %3, %4")
							.arg(devType)	// city name
							.arg(indName)
							.arg(empName)
							.arg(name);
					else if(!devType.isEmpty())
						devType = QString("%1, %2, %3")
							.arg(devType)	// city name
							.arg(indName)
							.arg(empName);
					else if(!name.isEmpty())
						devType = QString("%1, %2, %3")
							.arg(indName)
							.arg(empName)
							.arg(name);
					else 
						devType = QString("%1, %2")
							.arg(indName)
							.arg(empName);
					devColor = bd->MapColor();
				}
			}
		}
		else
		{
			m_PlanetId = AuId(0);								// Not at a planet with a surface image. Could be gas giant or ring.
			m_SunlightMap = QImage();							// Sunlight map is no longer valid.
		}
	}
	else
	{
		m_IsCrew = false;
		m_IsNewbieEmperor = false;
	}
	pView->UnlockSceneAtom();

	// Draw compass image with a drop shadow.
	QImage imcompassshad(":data/CompassShadow.png");
	QImage imcompass(":data/Compass.png");
	imcompassshad = imcompassshad.scaledToWidth(m_CompassSize, Qt::SmoothTransformation);
	imcompass = imcompass.scaledToWidth(m_CompassSize, Qt::SmoothTransformation);
	int compx = m_CompassLoc.x();
	int compy = m_CompassLoc.y();
	if(compx < 0 || compy < 0)
	{
		compx = width() - imcompass.width()/2 - 4;
		compy = imcompass.height()/2 + 4;
	}
	p.translate(compx+5, compy+5);
	p.rotate(-rheading*RAD2DEG);
	p.drawImage(-imcompassshad.width()/2,-imcompassshad.height()/2, imcompassshad);
	p.setTransform(QTransform());	// Reset to identity matrix.
	p.translate(compx, compy);
	p.rotate(-rheading*RAD2DEG);
	p.drawImage(-imcompass.width()/2,-imcompass.height()/2, imcompass);
	p.setWorldMatrixEnabled(false);

	// Location name and optional long/lat coordinates.
	p.setFont(QFont(g_Au.TypefaceSans(),12));
	const int lineht = p.fontMetrics().height();
	int ypos = p.fontMetrics().ascent();
	QColor textColor;
	if(m_FollowPerson)
		textColor = QColor(255,255,0);
	else
		textColor = QColor(32,255,32);

	// System or Planet name
	p.setPen(QPen(Qt::black, 0.f));
	p.drawText(5,ypos+1, m_PlanetName);
	p.setPen(QPen(textColor, 0.f));
	p.drawText(4,ypos, m_PlanetName);

	// Planet location.
	if(!slonglat.isEmpty())
	{
		ypos += lineht;
		p.setPen(QPen(Qt::black, 0.f));
		p.drawText(5,ypos+1, slonglat);
		p.setPen(QPen(textColor, 0.f));
		p.drawText(4,ypos, slonglat);
	}

	// Start adding text lines up from the bottom.
	ypos = height() - 5;

	if(isExplored)
	{
		// City development
		devColor.setAlpha(255);
		if(!devType.isEmpty())
		{
			p.setPen(QPen(Qt::black, 0.f));
			p.drawText(5,ypos+1, devType);
			p.setPen(QPen(devColor, 0.f));
			p.drawText(4,ypos, devType);
			ypos -= lineht;
		}

		// Terrain Type
		if(!terType.isEmpty())
		{
			p.setPen(QPen(Qt::black, 0.f));
			p.drawText(5,ypos+1, terType);
			p.setPen(QPen(textColor, 0.f));
			p.drawText(4,ypos, terType);
			ypos -= lineht;
		}
	}
	else
	{
		// Unexplored terrain
		QString unex(tr("Unexplored"));

		p.setPen(QPen(Qt::black, 0.f));
		p.drawText(5,ypos+1, unex);
		p.setPen(QPen(textColor, 0.f));
		p.drawText(4,ypos, unex);
		ypos -= lineht;
	}

	if(m_MapMode == 3 && m_Resources && m_Resources->valid && m_Resources->worldId == m_PlanetId && rect().contains(m_HoverPos))
	{
		AuGlobeLLF hll = PlanetLongLat(m_HoverPos);
		const AuMapHeights& rm = *m_Resources;
		int rx = MAX(MIN(rm.width - 1, (int)((hll.Longitude() + PI)/(PI*2)*rm.width)), 0);
		int ry = MAX(MIN(rm.height - 1, (int)((PI/2 - hll.Latitude())/PI*rm.height)), 0);
		COMMODITYID cid = (COMMODITYID)rm.res[ry*rm.width + rx];
		if(!RareResource(cid))
		{
			int bestY = -1, bestX = -1;
			for(int dy=-3; dy<=3; dy++)
				for(int dx=-3; dx<=3; dx++)
				{
					int yy = ry + dy;
					if(dx*dx + dy*dy > 9 || yy < 0 || yy >= rm.height)
						continue;
					int xx = (rx + dx + rm.width) % rm.width;
					if(yy < bestY || (yy == bestY && xx < bestX))
						continue;
					int c2 = rm.res[yy*rm.width + xx];
					if(SpreadResource(c2))
					{
						bestY = yy;
						bestX = xx;
						cid = (COMMODITYID)c2;
					}
				}
		}
		QString rtext = cid == CID_Invalid ? tr("No minerals") : g_Au.CommodityName(cid);
		if(m_Heights && m_Heights->valid && m_Heights->worldId == m_PlanetId)
		{
			const AuMapHeights& hm = *m_Heights;
			if(hm.alt[(ry*hm.height/rm.height)*hm.width + rx*hm.width/rm.width] < 0)
				rtext = tr("%1, under water").arg(rtext);
		}
		p.setPen(QPen(Qt::black, 0.f));
		p.drawText(5,ypos+1, rtext);
		p.setPen(QPen(textColor, 0.f));
		p.drawText(4,ypos, rtext);
		ypos -= lineht;
	}

	// Resource zone
	if(resourceZone >= 0 && !latZone.isEmpty())
	{
		QString rzone = tr("Zone %1, %2").arg(resourceZone+1).arg(latZone);
		p.setPen(QPen(Qt::black, 0.f));
		p.drawText(5,ypos+1, rzone);
		p.setPen(QPen(textColor, 0.f));
		p.drawText(4,ypos, rzone);
		ypos -= lineht;
	}

	// Planet Rotation Direction
	if(!isPlanetoid)
	{
		p.setFont(QFont(g_Au.TypefaceSans(),8));
		QString rdir = tr("Direction of Rotation");
		QRect textrect = p.fontMetrics().boundingRect(0,0,1,1, Qt::TextSingleLine|Qt::TextDontClip, rdir);

		int cenx = width()/2;
		int xpos = cenx - textrect.width()/2;
		ypos = lineht;
		p.setPen(QPen(Qt::black, 0.f));
		p.drawText(xpos+1,ypos+1, rdir);
		p.setPen(QPen(QColor(32,255,32), 0.f));
		p.drawText(xpos,ypos, rdir);

		ypos += 1;	// drawImage wants top coord, not bottom like drawText.
		if(rotdir == 1)
		{
			QImage arrow(":data/LeftToRight.png");
			QRect arect(cenx - arrow.width()/4, ypos, arrow.width()/2, arrow.height()/2);
			p.drawImage(arect, arrow);
		}
		else
		{
			QImage arrow(":data/RightToLeft.png");
			QRect arect(cenx - arrow.width()/4, ypos, arrow.width()/2, arrow.height()/2);
			p.drawImage(arect, arrow);
		}
	}

	if(m_MapMode == 3 && m_ModeImageMode == 3 && !m_ResLegend.isEmpty() && m_Resources && m_Resources->valid &&
			m_Resources->worldId == m_PlanetId)
	{
		p.setFont(QFont(g_Au.TypefaceSans(), 8));
		QFontMetrics fm = p.fontMetrics();
		int rowH = MAX(11, fm.height()) + 2, sw = 10, pad = 5;
		int maxRows = MAX((height() - 120)/rowH, 1);
		int rows = MIN(m_ResLegend.size(), maxRows);
		int textW = 0;
		QStringList names;
		for(int i=0; i<rows; i++)
		{
			int cid = m_ResLegend[i].first;
			QString n = cid == CID_Invalid ? tr("No minerals") : g_Au.CommodityName((COMMODITYID)cid);
			if(i == rows - 1 && rows < m_ResLegend.size())
				n = tr("%1 more").arg(m_ResLegend.size() - rows + 1);
			names << n;
			textW = MAX(fm.boundingRect(n).width(), textW);
		}
		int boxW = pad*3 + sw + textW, boxH = pad*2 + rows*rowH;
		QRect box(width() - boxW - 6, height() - boxH - 6, boxW, boxH);
		p.setPen(QPen(QColor(120, 120, 120, 200), 1.f));
		p.setBrush(QColor(0, 0, 0, 170));
		p.drawRect(box);
		for(int i=0; i<rows; i++)
		{
			int y = box.top() + pad + i*rowH;
			bool more = i == rows - 1 && rows < m_ResLegend.size();
			if(!more)
			{
				p.setPen(QPen(QColor(220, 220, 220), 1.f));
				p.setBrush(QColor(ResourceColor(m_ResLegend[i].first)));
				p.drawRect(box.left() + pad, y + (rowH - sw)/2, sw, sw);
			}
			p.setPen(QPen(QColor(230, 230, 230), 0.f));
			p.drawText(box.left() + pad*2 + sw, y + (rowH + fm.ascent() - fm.descent())/2, names[i]);
		}
		p.setBrush(Qt::NoBrush);
	}

	// Magnification control
	QImage magnifier(":data/Magnifier.png");
	{
		// Pick up the dimensions of the magnifier button.
		m_Magnifier = QRect(0, height()/2-magnifier.height()/2, magnifier.width(), magnifier.height());
		p.drawImage(m_Magnifier, magnifier);
	}

	// Compass resizer control
	{
		// Pick up the dimensions of the magnifier button.
		QImage compass(":data/Compass.png");
		m_CompMagnifier = QRect(width()-magnifier.width(), height()/2-magnifier.height()/2, magnifier.width(), magnifier.height());
		p.drawImage(m_CompMagnifier, compass);
	}

	p.end();
	
	QWidget::paintEvent(pe);
}

void AuLocatorMapWidget::mousePressEvent(QMouseEvent* e)
{
	QWidget::mousePressEvent(e);
	m_LeftButtonMode = 0;
	m_MouseDownPt = e->pos();
	if(e->button() == Qt::LeftButton)
	{
		if(m_Magnifier.contains(e->pos()))
		{
			setCursor(QCursor(Qt::SizeVerCursor));
			m_LeftButtonMode = 2;
			m_MagnifierScale = m_Scale;							// Capture current scale before we start messing with it.
		}
		else if(m_CompMagnifier.contains(e->pos()))
		{
			setCursor(QCursor(Qt::SizeVerCursor));
			m_LeftButtonMode = 3;
		}
		else
		{
			setCursor(QCursor(Qt::ClosedHandCursor));
			m_LeftButtonMode = 1;
		}
	}
}

void AuLocatorMapWidget::mouseDoubleClickEvent(QMouseEvent* e)
{
	QWidget::mouseDoubleClickEvent(e);
	if(e->button() == Qt::LeftButton)
	{
		// Ignore double-click in the magnifier.
		if(m_Magnifier.contains(e->pos()))
			return;

		// Ignore double-click in the compass resizer.
		if(m_CompMagnifier.contains(e->pos()))
			return;

		if(IsAtPlanet())
		{
			// Stop following the person. We could change our mind on this.
			m_FollowPerson = false;

			// Calculate lat of mouse click location.
			double pxperlly = (double)m_PlanetLatDivs / PI;	// Surface image pixels per radian.
			double dy = ((m_MouseDownPt.y() - height()/2) / m_Scale) /pxperlly;
			if(fabs(dy) >= PIf/2)
				m_FollowPerson = true;
			else
				LookAt(m_MouseDownPt);
		}
	}
}

// NOTE: We only get this event while a button is held down.
void AuLocatorMapWidget::mouseMoveEvent(QMouseEvent* e)
{
	QWidget::mouseMoveEvent(e);
	m_HoverPos = e->pos();
	if(m_MapMode == 3)
		update();
	if(m_LeftButtonMode == 1)
	{
		if(IsAtPlanet())
		{
			// Stop following the person.
			m_FollowPerson = false;

			// Calculate lat long of mouse click location.
			double posLong, posLat;
			double pxperllx = (double)m_PlanetLonDivs / (PI*2);	// Surface image pixels per radian.
			double pxperlly = (double)m_PlanetLatDivs / PI;		// Surface image pixels per radian.
			double dx = ((m_MouseDownPt.x() - e->pos().x()) / m_Scale) /pxperllx;
			double dy = ((m_MouseDownPt.y() - e->pos().y()) / m_Scale) /pxperlly;
			//qDebug() << "mouseMove" << dx << dy << (dx*RAD2DEG) << (dy*RAD2DEG)
				//<< "center" << (m_CenterLong*RAD2DEG) << (m_CenterLat*RAD2DEG) << "scale" << m_Scale
				//<< "pxperll" << pxperll;

			posLong = m_CenterLong + dx;
			if(posLong < -PI)
				posLong += PI*2;
			else if(posLong >= PI)
				posLong -= PI*2;

			posLat = m_CenterLat - dy;
			if(posLat >= PI/2)
				posLat = PI/2;
			else if(posLat < -PI/2)
				posLat = -PI/2;

			if(posLong != m_CenterLong || posLat != m_CenterLat)
			{
				m_CenterLong = posLong;
				m_CenterLat = posLat;
				update();
			}

			m_MouseDownPt = e->pos();
		}
	}
	else if(m_LeftButtonMode == 2)
	{
		float oldScale = m_Scale;

		int dy = m_MouseDownPt.y() - e->pos().y();
		//m_Scale += .01f * dy;
		if(dy > 0)
		{
			// Zooming in
			if(m_Scale <= 10)
			{
				// Max zoom is at top of widget.
				// Interpolate between current zoom at center and max at top.
				float sclRange = 10.f - m_MagnifierScale;
				float sclPerPixel = sclRange / m_MouseDownPt.y();
				m_Scale = m_MagnifierScale + sclPerPixel * dy;
			}
		}
		else
		{
			// Zooming out
			if(m_Scale >= .5f)
			{
				// Min zoom is at bottom of widget.
				// Interpolate between current zoom at center and min at bottom.
				float sclRange = m_MagnifierScale - .5f;
				float sclPerPixel = sclRange / (height() - m_MouseDownPt.y());
				m_Scale = m_MagnifierScale + sclPerPixel * dy;
			}
		}

		// Restrict range of scale.
		if(m_Scale > 10)
			m_Scale = 10;
		else if(m_Scale < .5f)
			m_Scale = .5f;
		
		if(m_Scale != oldScale)
			update();
	}
	else if(m_LeftButtonMode == 3)
	{
		int newSize = m_CompassSize;

		newSize += m_MouseDownPt.y() - e->pos().y();
		if(newSize < 0)
			newSize = 0;
		else if(newSize > 200)
			newSize = 200;
		
		if(m_CompassSize != newSize)
			CompassSizeChanged(newSize);
	}
}

void AuLocatorMapWidget::mouseReleaseEvent(QMouseEvent* e)
{
	setCursor(m_Cursor);
	m_LeftButtonMode = 0;
	QWidget::mouseReleaseEvent(e);

	if(e->button() == Qt::RightButton)
	{
		const DgData& gd = g_Au.LockDataForRead();
		bool isAgent = gd.ClientPlayerIsAgent();
		g_Au.UnlockData();

		QMenu menu(this);

		QAction* teleport;
		QAction* teleportWithRide;
		if(isAgent)
		{
			teleport = menu.addAction(QIcon(":data/MsgTransport.png"), tr("Teleport There"));
			teleportWithRide = menu.addAction(QIcon(":data/MsgTransport.png"), tr("Teleport There With My Ride"));
		}
		/*
		else if(m_IsNewbieEmperor)
		{
			teleport = 0;
			teleportWithRide = menu.addAction(QIcon(":data/MsgTransport.png"), tr("Teleport There"));
		}
		*/
		else
		{
			teleport = 0;
			teleportWithRide = 0;
		}

		QAction* followMe = menu.addAction(QIcon(":data/c_VacSuitHelmet.png"), tr("Track My Location"));

		QAction* lookAt = menu.addAction(QIcon(":data/MsgSpot.png"), tr("Look At"));

		QAction* moveCompass = menu.addAction(QIcon(":data/Locator.png"), tr("Move Compass"));

		QAction* toggleSunlight = menu.addAction(QIcon(":data/c_Sunlight.png"), tr("Toggle Sunlight"));

		QAction* hoverAt = 0;
		QAction* landAt = 0;
		QAction* orbitAt = 0;
		QAction* beamOver = 0;
		QHash<AuId, QAction*> landAtCities;
		AuMissionOrderGoToHoverSite hoverOrder;
		AuMissionOrderGoToLandingSite landOrder;
		AuMissionOrderGoToOrbitCoords orbitOrder;
		AuGlobeLLF globeLL;
		if(!auApp->IsSingleUserDesignerMode() && IsAtPlanet())
		{
			// Determine the longitude and latitude of the click point.
			globeLL = PlanetLongLat(e->pos());

			if(m_IsCrew)
			{
				// Travel to coordinates orders
				menu.addSeparator();

				orbitOrder = AuMissionOrderGoToOrbitCoords(m_PlanetId, m_PlanetName, globeLL);
				orbitAt = menu.addAction(QIcon(orbitOrder.ListNameIcon()), orbitOrder.ListDescription());
				//orbitAt->setToolTip(AuMissionOrder::ListToolTip(AuMissionOrder::GoToOrbitCoords));

				hoverOrder = AuMissionOrderGoToHoverSite(m_PlanetId, m_PlanetName, globeLL, 100);
				hoverAt = menu.addAction(QIcon(hoverOrder.ListNameIcon()), hoverOrder.ListDescription());
				//hoverAt->setToolTip(AuMissionOrder::ListToolTip(AuMissionOrder::GoToHoverSite));

				landOrder = AuMissionOrderGoToLandingSite(m_PlanetId, m_PlanetName, globeLL);
				landAt = menu.addAction(QIcon(landOrder.ListNameIcon()), landOrder.ListDescription());
				//landAt->setToolTip(AuMissionOrder::ListToolTip(AuMissionOrder::GoToLandingSite));
			}

			menu.addSeparator();

			// Look for cities.
			AuIdList cityIds;
			QStringList cityNames;
			QList<quint32> cityEmpires;
			g_AuClient.StarMapListCitiesAtPlanet(m_SystemId, m_PlanetId, cityIds, cityNames, cityEmpires);
			if(!cityIds.isEmpty())
			{
				AuMissionOrderGoToCityAnywhere goToCityAny;
				QMenu* landAtMenu = menu.addMenu(QIcon(goToCityAny.ListNameIcon()), goToCityAny.ListName());
				//landAtMenu->setToolTip(AuMissionOrder::ListToolTip(AuMissionOrder::GoToCityAnywhere));

				AuIdList::const_iterator ii = cityIds.constBegin();
				QStringList::const_iterator ni = cityNames.constBegin();
				QList<quint32>::const_iterator ei = cityEmpires.constBegin();
				while(ii != cityIds.constEnd())
				{
					// Get the city's empire data record, if it's available.
					DgEmpire cityEmpire;
					cityEmpire.m_id = *ei;
					const DgData& gd = g_Au.LockDataForRead();
					bool hasEmpire = gd.Empire(cityEmpire);
					g_Au.UnlockData();

					if(hasEmpire)
					{
						QString nameWithEmp = cityEmpire.Name() + " " + *ni;

						QPixmap empireFlag;
						empireFlag.convertFromImage(cityEmpire.m_flag);
						QIcon flagIcon(empireFlag);

						QAction* landAtCity = landAtMenu->addAction(flagIcon, nameWithEmp);
						landAtCities.insert(*ii, landAtCity);
					}
					else
					{
						QAction* landAtCity = landAtMenu->addAction(QIcon(":data/City.png"), *ni);
						landAtCities.insert(*ii, landAtCity);
					}

					ii++;
					ni++;
					ei++;
				}
			}

			if(m_CanBeamVehicle)
			{
				menu.addSeparator();

				beamOver = menu.addAction(QIcon(":data/MsgTransport.png"), tr("Vehicle Transporter Options..."));
			}
			else if(m_CanBeamOver)
			{
				menu.addSeparator();

				beamOver = menu.addAction(QIcon(":data/MsgTransport.png"), tr("Transporter Options..."));
			}
		}

		QAction* action = menu.exec(QCursor::pos());
		if(!action)
			return;

		if(action == teleport)
		{
			TeleportTo(globeLL, false);
		}
		else if(action == teleportWithRide)
		{
			TeleportTo(globeLL, true);
		}
		else if(action == followMe)
		{
			m_FollowPerson = true;
			update();
		}
		else if(action == lookAt)
		{
			LookAt(e->pos());
		}
		else if(action == moveCompass)
		{
			m_CompassLoc = e->pos();
			update();
		}
		else if(action == toggleSunlight)
		{
			m_SunlightEnable = !m_SunlightEnable;
			g_Au.Settings().writeEntry("Widget/LocatorMap/ShowSunlight", m_SunlightEnable);
			update();
		}
		else if(action == hoverAt)
		{
			auApp->MissionAppendOrder(hoverOrder);
		}
		else if(action == landAt)
		{
			auApp->MissionAppendOrder(landOrder);
		}
		else if(action == orbitAt)
		{
			auApp->MissionAppendOrder(orbitOrder);
		}
		else if(action == beamOver)
		{
			BeamOver(globeLL);
		}
		else
		{
			// Check cities
			for(QHash<AuId, QAction*>::const_iterator ci = landAtCities.constBegin(); ci != landAtCities.constEnd(); ci++)
			{
				if(action == *ci)
				{
					AuMissionOrderGoToCityAnywhere order(ci.key(), (*ci)->text());
					auApp->MissionAppendOrder(order);
					break;
				}
			}
		}
	}
}

void AuLocatorMapWidget::LookAtLL(const AuGlobeLLF& ll)
{
	QPoint pos = PlanetLongLatPos(ll);
	LookAt(pos);
}

void AuLocatorMapWidget::LookAt(const QPoint& pos)
{
	if(IsAtPlanet())
	{
		// Stop following the person. We could change our mind on this.
		m_FollowPerson = false;

		// Calculate lat long of mouse click location.
		double posLong, posLat;
		double pxperllx = (double)m_PlanetLonDivs / (PI*2);	// Surface image pixels per radian.
		double pxperlly = (double)m_PlanetLatDivs / PI;		// Surface image pixels per radian.
		double dx = ((pos.x() - width()/2) / m_Scale) /pxperllx;
		double dy = ((pos.y() - height()/2) / m_Scale) /pxperlly;

		posLong = m_CenterLong + dx;
		if(posLong < -PI)
			posLong += PI*2;
		else if(posLong >= PI)
			posLong -= PI*2;

		posLat = m_CenterLat - dy;
		if(posLat >= PI/2)
			posLat = PI/2;
		else if(posLat < -PI/2)
			posLat = -PI/2;

		if(posLong != m_CenterLong || posLat != m_CenterLat)
		{
			m_CenterLong = posLong;
			m_CenterLat = posLat;
			update();
		}
	}
}

// Calculate lat long of pos.
AuGlobeLLF AuLocatorMapWidget::PlanetLongLat(const QPoint& pos) const
{
	if(!IsAtPlanet())
		return AuGlobeLLF(0,0);

	float posLong, posLat;
	float pxperllx = (float)m_PlanetLonDivs / (PIf*2.f);	// Surface image pixels per radian.
	float pxperlly = (float)m_PlanetLatDivs / PIf;		// Surface image pixels per radian.
	float dx = ((pos.x() - width()/2.f) / m_Scale) /pxperllx;
	float dy = ((pos.y() - height()/2.f) / m_Scale) /pxperlly;

	posLong = m_CenterLong + dx;
	if(posLong < -PIf)
		posLong += PIf*2.f;
	else if(posLong >= PIf)
		posLong -= PIf*2.f;

	posLat = m_CenterLat - dy;
	if(posLat >= PIf/2.f)
		posLat = PIf/2.f;
	else if(posLat < -PIf/2.f)
		posLat = -PIf/2.f;

	//qDebug() << "AuLocatorMapWidget::PlanetLongLat" << "dxy" << dx << dy << "latlong" << posLat*RAD2DEGf << posLong*RAD2DEGf;
	return AuGlobeLLF(posLong, posLat);
}

// Calculate pos of lat long.
QPoint AuLocatorMapWidget::PlanetLongLatPos(const AuGlobeLLF& ll) const
{
	if(!IsAtPlanet())
		return QPoint(0,0);

	float dx = ll.Longitude() - m_CenterLong;
	float dy = m_CenterLat - ll.Latitude();
	float pxperllx = (float)m_PlanetLonDivs / (PIf*2.f);	// Surface image pixels per radian.
	float pxperlly = (float)m_PlanetLatDivs / PIf;		// Surface image pixels per radian.
	int px = round(dx * pxperllx * m_Scale + width()/2.f);
	int py = round(dy * pxperlly * m_Scale + height()/2.f);
	return QPoint(px,py);
}

void AuLocatorMapWidget::wheelEvent(QWheelEvent *e)
{
	float oldScale = m_Scale;
#if(QT_VERSION >= QT_VERSION_CHECK(5,14,0))
	if(e->angleDelta().y() > 0)
		m_Scale += .5f;
	else if(e->angleDelta().y() < 0)
		m_Scale -= .5f;
#else
	if(e->delta() > 0)
		m_Scale += .5f;
	else if(e->delta() < 0)
		m_Scale -= .5f;
#endif
	if(m_Scale > 10)
		m_Scale = 10;
	else if(m_Scale < .5f)
		m_Scale = .5f;

	QWidget::wheelEvent(e);
	
	if(m_Scale != oldScale)
		update();
}

void AuLocatorMapWidget::CompassSizeChanged(int size)
{
	if(isVisible())
	{
		SetCompassSize(size);
		update();
		g_Au.Settings().writeEntry("Widget/LocatorMap/CompassSize", m_CompassSize);
	}
}

void AuLocatorMapWidget::setVisible(bool visible)
{
	QWidget::setVisible(visible);
	if(visible)
	{
		SetCompassSize(g_Au.Settings().readNumEntry("Widget/LocatorMap/CompassSize", 64));
		emit CompassSizeRestored(m_CompassSize);
	}
}

void AuLocatorMapWidget::BeamOver(const AuGlobeLLF& ll)
{
	//qDebug() << "AuCommChannel::BeamOver" << ll.ToString();
	AuFrame* pFrame = auApp->Frame();
	if(!pFrame)
		return;
	AuView* view = pFrame->View();
	if(!view)
		return;

	// In a transporter room, the player may be eligible for advanced transporter destination options.
	bool inTransporterRoom = false;
	bool onVehicle = false;
	VEHICLE_SPOT_TYPE spotType = SPOT_Invalid;	// Vehicle parking spot type for vehicle transport.
	AuId opId;	// Id of AI crewman manning the transporter console in the room, if any. Can be null. Ship id for vehicle trans.
	DaPerson* person;
	view->LockSceneAtom(&person);
	if(person)
	{
		onVehicle = person->IsAboardVehicle();
		const DaCapsule* ship = person->FindParentCapsuleInEnv();
		if(ship)
		{
			if(onVehicle)
			{
				// Check for vehicle that can be transported.
				spotType = person->InVehicleTransporter();
				if(spotType != SPOT_Invalid)
				{
					// Person is in a vehicle that can be transported from the ship.
					opId = ship->Id();					// Ship handles vehicle beam down messages.
				}
			}
			else if(person->InTransporterRoom())
			{
				// Person is aboard a ship in a transporter room.
				inTransporterRoom = true;
				DaSentient* crew = ship->FindTransporterOperator(person->CapsuleRoomId());
				if(crew)
					opId = crew->Id();					// Need AI id to route message specifically to them, like an order.
			}
		}
	}
	view->UnlockSceneAtom();

	if(onVehicle && spotType != SPOT_Invalid)
	{
		// Offer vehicle transport options. It's ok if the opId is null; a human could process this command also.
		AuBeamVehicleOptions dlg(pFrame, ll);
		int result = auApp->Frame()->ExecDialog(dlg);
		if(result == QDialog::Accepted)
		{
			switch(dlg.BeamDestination())
			{
			case 0:	// Atom
				{
					AuCommBeamVehicleAtom msg(opId, spotType, 0, dlg.CityId(), dlg.CityName(), dlg.Target(),
							AuCommStdChannel::HailChannelName(),
							view->SceneAtomId(), view->SceneAtomName(), view->SceneSector(),
							view->SceneGalaxy(), AuCommStdChannel::Hail, AuCommStdChannel::Everyone);
					auApp->SendChatMessage(msg);
				}
				break;
			case 1:	// Coordinate
				{
					AuCommBeamVehicleCoordinate msg(opId, spotType, 0, dlg.CoordX(), dlg.CoordY(), dlg.CoordZ(),
							AuCommStdChannel::HailChannelName(),
							view->SceneAtomId(), view->SceneAtomName(), view->SceneSector(),
							view->SceneGalaxy(), AuCommStdChannel::Hail, AuCommStdChannel::Everyone);
					auApp->SendChatMessage(msg);
				}
				break;
			case 2:	// Planet
				{
					AuCommBeamVehiclePlanet msg(opId, spotType, 0, dlg.Longitude(), dlg.Latitude(),
							AuCommStdChannel::HailChannelName(),
							view->SceneAtomId(), view->SceneAtomName(), view->SceneSector(),
							view->SceneGalaxy(), AuCommStdChannel::Hail, AuCommStdChannel::Everyone);
					auApp->SendChatMessage(msg);
				}
				break;
			case 3:	// Ship
				{
					AuCommBeamVehicleShip msg(opId, spotType, 0, dlg.ShipId(), dlg.ShipName(),
							AuCommStdChannel::HailChannelName(),
							view->SceneAtomId(), view->SceneAtomName(), view->SceneSector(),
							view->SceneGalaxy(), AuCommStdChannel::Hail, AuCommStdChannel::Everyone);
					auApp->SendChatMessage(msg);
				}
				break;
			case 4:	// Transporter
				{
					AuCommBeamVehicleTransporter msg(opId, spotType, 0, dlg.TransporterId(),
							dlg.TransporterName(), dlg.TransporterWhich(),
							AuCommStdChannel::HailChannelName(),
							view->SceneAtomId(), view->SceneAtomName(), view->SceneSector(),
							view->SceneGalaxy(), AuCommStdChannel::Hail, AuCommStdChannel::Everyone);
					auApp->SendChatMessage(msg);
				}
				break;
			default:
				break;
			}
		}
	}
	else if(inTransporterRoom)
	{
		// Offer transport options. It's ok if the opId is null; a human could process this command also.
		AuBeamOptions dlg(pFrame, ll);
		int result = auApp->Frame()->ExecDialog(dlg);
		if(result == QDialog::Accepted)
		{
			switch(dlg.BeamDestination())
			{
			case 0:	// Atom
				{
					AuCommBeamAtom msg(opId, dlg.BeamCount(), dlg.BeamDirection(), dlg.CityId(), dlg.CityName(), dlg.Target(),
							AuCommStdChannel::VoiceChannelName(),
							view->SceneAtomId(), view->SceneAtomName(), view->SceneSector(),
							view->SceneGalaxy(), AuCommStdChannel::Close, AuCommStdChannel::Audible);
					auApp->SendChatMessage(msg);
				}
				break;
			case 1:	// Coordinate
				{
					AuCommBeamCoordinate msg(opId, dlg.BeamCount(), dlg.BeamDirection(), dlg.CoordX(), dlg.CoordY(), dlg.CoordZ(),
							AuCommStdChannel::VoiceChannelName(),
							view->SceneAtomId(), view->SceneAtomName(), view->SceneSector(),
							view->SceneGalaxy(), AuCommStdChannel::Close, AuCommStdChannel::Audible);
					auApp->SendChatMessage(msg);
				}
				break;
			case 2:	// Planet
				{
					AuCommBeamPlanet msg(opId, dlg.BeamCount(), dlg.BeamDirection(), dlg.Longitude(), dlg.Latitude(),
							AuCommStdChannel::VoiceChannelName(),
							view->SceneAtomId(), view->SceneAtomName(), view->SceneSector(),
							view->SceneGalaxy(), AuCommStdChannel::Close, AuCommStdChannel::Audible);
					auApp->SendChatMessage(msg);
				}
				break;
			case 3:	// Ship
				{
					AuCommBeamShip msg(opId, dlg.BeamCount(), dlg.BeamDirection(), dlg.ShipId(), dlg.ShipName(),
							AuCommStdChannel::VoiceChannelName(),
							view->SceneAtomId(), view->SceneAtomName(), view->SceneSector(),
							view->SceneGalaxy(), AuCommStdChannel::Close, AuCommStdChannel::Audible);
					auApp->SendChatMessage(msg);
				}
				break;
			case 4:	// Transporter
				{
					AuCommBeamTransporter msg(opId, dlg.BeamCount(), dlg.BeamDirection(), dlg.TransporterId(),
							dlg.TransporterName(), dlg.TransporterWhich(),
							AuCommStdChannel::VoiceChannelName(),
							view->SceneAtomId(), view->SceneAtomName(), view->SceneSector(),
							view->SceneGalaxy(), AuCommStdChannel::Close, AuCommStdChannel::Audible);
					auApp->SendChatMessage(msg);
				}
				break;
			default:
				break;
			}
		}
	}
}

void AuLocatorMapWidget::TeleportTo(const AuGlobeLLF& ll, bool rideAlso)
{
	auApp->AgentGoToLongLat(ll, rideAlso);
}

//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|

AuLocatorMap::AuLocatorMap(QWidget* parent) : QWidget(parent)
{
	m_Map = new AuLocatorMapWidget(this);

	m_Places = new QTableWidget(this);
	m_Places->setEditTriggers(QAbstractItemView::NoEditTriggers);
	m_Places->setSelectionBehavior(QAbstractItemView::SelectRows);
	m_Places->setSelectionMode(QAbstractItemView::SingleSelection);
	m_Places->setShowGrid(false);
	QStringList hls;
	hls << tr("Place") << tr("Location");
	m_Places->setColumnCount(hls.count());
	m_Places->setHorizontalHeaderLabels(hls);
	m_Places->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
	m_Places->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
	m_Places->setColumnWidth(0, 150);
	m_Places->setColumnWidth(2, 200);
	QHeaderView* vhdr = m_Places->verticalHeader();
	vhdr->hide();
	connect(m_Places, SIGNAL(itemSelectionChanged()), SLOT(PlaceSelectionChanged()));

	// Assemble the widgets into a splitter.
	m_Splitter = new QSplitter;
	m_Splitter->addWidget(m_Map);
	m_Splitter->addWidget(m_Places);
	m_Splitter->setSizePolicy(QSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding));
	connect(m_Splitter, SIGNAL(splitterMoved(int, int)), SLOT(SplitterMoved(int, int)));

	m_ModeBox = new QComboBox(this);
	m_ModeBox->addItem(tr("Surface"), 0);
	m_ModeBox->addItem(tr("Topographic"), 2);
	m_ModeBox->addItem(tr("Resources"), 3);
	m_ModeBox->addItem(tr("Structure heat"), 4);
	m_ModeBox->setToolTip(tr("<html><b>Map Type</b><br>Surface, topographic with contour lines, mineral resources, or "
			"structure heat (where buildings are, brighter for more building volume).</html>"));
	m_ModeBox->setCurrentIndex(MAX(m_ModeBox->findData((int)g_Au.Settings().readNumEntry("Widget/LocatorMap/Mode", 0)), 0));
	m_Map->SetMapMode(m_ModeBox->currentData().toInt());
	connect(m_ModeBox, SIGNAL(currentIndexChanged(int)), SLOT(MapModeChanged(int)));
	QHBoxLayout* bar = new QHBoxLayout;
	bar->addWidget(new QLabel(tr("Map")));
	bar->addWidget(m_ModeBox);
	bar->addStretch();

	QVBoxLayout* lay = new QVBoxLayout;
	lay->addLayout(bar);
	lay->addWidget(m_Splitter);
	lay->setSpacing(2);
	lay->setMargin(2);
	setLayout(lay);

	QByteArray splitterstate;
	g_Au.Settings().readEntry("Widget/LocatorMap/Splitter", splitterstate);
	m_Splitter->restoreState(splitterstate);
}

AuLocatorMap::~AuLocatorMap()
{
}

void AuLocatorMap::MapModeChanged(int index)
{
	int mode = m_ModeBox->itemData(index).toInt();
	m_Map->SetMapMode(mode);
	g_Au.Settings().writeEntry("Widget/LocatorMap/Mode", mode);
}

void AuLocatorMap::SplitterMoved(int /*pos*/, int /*index*/)
{
	g_Au.Settings().writeEntry("Widget/LocatorMap/Splitter", m_Splitter->saveState());
}

void AuLocatorMap::PlaceSelectionChanged()
{
	QItemSelectionModel* ism = m_Places->selectionModel();
	if(ism)
	{
		QModelIndexList sel = ism->selectedIndexes();
		for(QModelIndexList::const_iterator si = sel.cbegin(); si != sel.cend(); si++)
			if((*si).isValid())
			{
				QTableWidgetItem* item = m_Places->item((*si).row(), 0);
				if(item)
				{
					AuGlobeLLF ll = item->data(Qt::UserRole).value<AuGlobeLLF>();
					m_Map->LookAtLL(ll);
				}
				break;
			}
	}
}

void AuLocatorMap::showEvent(QShowEvent* e)
{
	QWidget::showEvent(e);
	// Update places list.
	m_Places->clearContents();
	AuView* pView = auApp->Frame()->View();
	DaPerson* person;
	pView->LockSceneAtom(&person);
	if(person)
	{
		const DaWorldLL* world = person->FindParentWorldInEnv();
		if(world)
		{
			m_Places->setSortingEnabled(false);
			// Add the world claim.
			if(world->ClaimedByEmpire())
			{
				QString claimE;
				const DgData& gd = g_Au.LockDataForRead();
				gd.EmpireName(world->ClaimedByEmpire(), claimE);
				g_Au.UnlockData();
				QString claim = tr("Claimed by %1").arg(claimE);
				AddPlace(TTIcon(TT_ClaimFlag), claim, world->ClaimedAtLL());
			}

			// Add cities and key buildings on the world.
			DaAtomList subs;
			world->ListNormalSubatoms(subs);
			for(DaAtomList::const_iterator it = subs.cbegin(); it != subs.cend(); it++)
			{
				const DaAtom* atom = *it;
				QString name;
				AuGlobeLLF ll;
				const DaBd* bd = dynamic_cast<const DaBd*>(atom);
				if(bd)
				{
					switch(bd->IndustryId())
					{
					case IID_AirportTerminal:
					case IID_BaseAirTerminal:
					case IID_BaseHeadquarters:
					case IID_Capitol:
						AddPlace(TTIcon(TT_Bd), bd->CommName(), bd->GlobeLL());
						break;
					default:
						continue;
					}
				}
			}

			// Add places of interest.
			const AuGeologicalFeatures& geof = world->LockGeologicalFeatures();
			for(AuGeologicalFeatures::const_iterator gi = geof.cbegin(); gi != geof.cend(); gi++)
			{
				if(!(*gi)->IsTransporterTarget())
					continue;
				AddPlace(TTIcon(TT_GeologicalFeatureFirst), (*gi)->TransporterName(world->HydrographicLiquid()), (*gi)->LL());
			}
			world->UnlockGeologicalFeatures();

			// Ringworld control center.
			const DaWorldRingSection* rw = dynamic_cast<const DaWorldRingSection*>(world);
			if(rw && rw->SectionIndex() == 0)
				AddPlace(TTIcon(TT_RingworldControlCenter), tr("Ringworld Control Center"), AuGlobeLLF(0,0));
			m_Places->setSortingEnabled(true);
		}
	}
	pView->UnlockSceneAtom();
}

void AuLocatorMap::AddPlace(const QString& iconName, const QString& placeName, const AuGlobeLLF& placeLL)
{
	m_Places->insertRow(0);

	int col=0;
	QTableWidgetItem* twi;
	twi = new QTableWidgetItem(QIcon(iconName), placeName);
	twi->setData(Qt::UserRole, QVariant::fromValue(placeLL));
	m_Places->setItem(0, col++, twi);

	twi = new QTableWidgetItem(placeLL.ToString());
	m_Places->setItem(0, col++, twi);
}
