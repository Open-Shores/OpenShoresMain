// Copyright (c) 2026 OpenShores

#include "aucustomworlds.h"
//
#include "austoryres.h"
#include "aumath.h"
#include <QDebug>
#include <QFile>
#include <QHash>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cmath>

namespace
{
const char* const c_LandformKinds[] =
{
	"CraterChain", "Basin", "Rille", "Scarp", "RayCrater", "CalderaLake", "ShieldVolcano", "LavaChannel", "CollapsePits", "Lake",
	"Atoll", "Fjord", "Delta", "Sinkholes", "Escarpment", "DuneField", "SaltFlat", "Buttes", "DryCanyon", "GlacialValley",
	"IceSheet", "Cryovolcano", "CrevasseField", "GreatCrater", "WorldRift", "TitanCaldera", "StoneForest", "ImpactTrain",
	"InlandSea", "RingMountains", "DuneSea", "GlacierThrone", "ShatteredPlateau", "SpiralMesa", "BullseyeDome", "ThousandLakes",
	"Fjordland", "ArchipelagoCrown", "SkySteps", "BlackGlassPlain", "TheScar", "TwinPeaks", "SunkenForest", "CraterGarden",
	"CinderConeField", "IceLabyrinth", "CanyonDelta", "ChasmPit", "MountainWall", "StairFallsGorge", "PetrifiedGrove",
	"StarfallField",
};
const int c_LandformKindCount = sizeof(c_LandformKinds)/sizeof(c_LandformKinds[0]);

int RomanDigit(QChar c)
{
	switch(c.unicode())
	{
	case 'I':
		return 1;
	case 'V':
		return 5;
	case 'X':
		return 10;
	case 'L':
		return 50;
	}
	return -1000;
}

int RomanValue(const QString& s)
{
	int total = 0, prev = 0;
	for(int i=s.length()-1; i>=0; i--)
	{
		int x = RomanDigit(s[i].toUpper());
		total += x < prev ? -x : x;
		prev = MAX(x, prev);
	}
	return total > 0 ? total : 0;
}

int ParseNumber(const QJsonValue& j)
{
	if(j.isDouble())
		return j.toInt();
	bool ok;
	int n = j.toString().trimmed().toInt(&ok);
	return ok ? n : RomanValue(j.toString().trimmed());
}

int ParseStar(const QJsonValue& j)
{
	if(j.isUndefined() || j.isNull())
		return 0;
	if(j.isDouble())
		return j.toInt();
	QString s = j.toString().trimmed().toLower();
	if(s == "beta")
		return 1;
	if(s == "gamma")
		return 2;
	return 0;
}

int ParseMoon(const QJsonValue& j)
{
	if(j.isUndefined() || j.isNull())
		return 0;
	if(j.isDouble())
		return j.toInt();
	QString s = j.toString().trimmed().toLower();
	if(s.isEmpty())
		return 0;
	return s[0].unicode() - 'a' + 1;
}

int FindName(const QString& name, const char* const* names, int count)
{
	for(int i=0; i<count; i++)
		if(name.compare(QLatin1String(names[i]), Qt::CaseInsensitive) == 0)
			return i;
	return -1;
}

QString WorldKey(const QString& system, int star, int planet, int moon)
{
	return QString("%1|%2|%3|%4").arg(system.trimmed().toLower()).arg(star).arg(planet).arg(moon);
}

struct Data
{
	QList<AuCustomWorld>				m_Worlds;
	QHash<QString, int>					m_ByKey;
	QHash<int, int>						m_ByTag;

	Data()
	{
		static AuStoryRes s_Res;
		QFile f(":/worlds/custom_worlds.json");
		if(!f.open(QIODevice::ReadOnly))
			return;
		QJsonParseError err;
		const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
		if(doc.isNull())
		{
			qWarning() << "AuCustomWorlds bad JSON" << err.errorString() << err.offset;
			return;
		}
		static const char* const atm[] = { "Standard", "Tainted", "Exotic", "Corrosive", "Insidious" };
		static const char* const styles[] = { "Rolling", "Ridged", "Mesa", "Archipelago", "Continental", "Canyon" };
		const QJsonArray worlds = doc.object().value("worlds").toArray();
		for(QJsonArray::const_iterator wi = worlds.constBegin(); wi != worlds.constEnd(); wi++)
		{
			const QJsonObject o = (*wi).toObject();
			AuCustomWorld w;
			w.m_System = o.value("system").toString().trimmed();
			w.m_Star = ParseStar(o.value("star"));
			if(o.value("planet").toString().trimmed().compare("habitable", Qt::CaseInsensitive) == 0)
				w.m_Planet = AuCustomWorld::HabitablePlanet;
			else
				w.m_Planet = ParseNumber(o.value("planet"));
			w.m_Moon = ParseMoon(o.value("moon"));
			if(w.m_System.isEmpty() || (w.m_Planet <= 0 && w.m_Planet != AuCustomWorld::HabitablePlanet))
			{
				qWarning() << "AuCustomWorlds entry without system or planet";
				continue;
			}
			w.m_Key = WorldKey(w.m_System, w.m_Star, w.m_Planet, w.m_Moon);
			if(m_ByKey.contains(w.m_Key))
			{
				qWarning() << "AuCustomWorlds duplicate" << w.m_Key;
				continue;
			}
			w.m_Name = o.value("name").toString();
			w.m_Seed = (quint32)o.value("seed").toDouble(0);
			w.m_RadiusKm = o.value("radiusKm").toInt(0);
			const QJsonObject a = o.value("atmosphere").toObject();
			if(a.contains("density"))
				w.m_AtmDensity = MAX(MIN(100, a.value("density").toInt()), 0);
			if(a.contains("type"))
				w.m_AtmType = FindName(a.value("type").toString(), atm, 5);
			if(o.contains("water"))
				w.m_Water = MAX(MIN(100, o.value("water").toInt()), 0);
			if(o.contains("style"))
				w.m_Style = FindName(o.value("style").toString(), styles, 6);
			w.m_RandomFeatures = o.value("randomFeatures").toBool(true);
			const QJsonArray features = o.value("features").toArray();
			for(QJsonArray::const_iterator fi = features.constBegin(); fi != features.constEnd(); fi++)
			{
				const QJsonObject fo = (*fi).toObject();
				AuCustomWorld::Feature ft;
				ft.m_Type = fo.value("type").toString().trimmed().toLower();
				ft.m_Kind = fo.value("kind").toString().trimmed();
				ft.m_LatDeg = fo.value("lat").toDouble();
				ft.m_LonDeg = fo.value("lon").toDouble();
				ft.m_ToLatDeg = fo.value("toLat").toDouble(ft.m_LatDeg);
				ft.m_ToLonDeg = fo.value("toLon").toDouble(ft.m_LonDeg);
				ft.m_RadiusKm = fo.value("radiusKm").toDouble(10);
				ft.m_WidthKm = fo.value("widthKm").toDouble(5);
				ft.m_HeightM = fo.value("heightM").toDouble(500);
				ft.m_FloorM = fo.value("floorM").toDouble(0);
				ft.m_Scale = MAX(MIN(10., fo.value("scale").toDouble(1)), .1);
				ft.m_AngleDeg = fo.value("angleDeg").toDouble(-1);
				if(ft.m_Type == "landform" && AuCustomWorlds::LandformKind(ft.m_Kind) < 0)
				{
					qWarning() << "AuCustomWorlds" << w.m_Key << "unknown landform" << ft.m_Kind;
					continue;
				}
				w.m_Features.append(ft);
			}
			const QJsonObject h = o.value("heightmap").toObject();
			if(!h.isEmpty())
			{
				w.m_HeightmapFile = h.value("file").toString();
				w.m_LowM = h.value("lowM").toDouble(-600);
				w.m_HighM = h.value("highM").toDouble(500);
				w.m_Detail = MAX(MIN(1., h.value("detail").toDouble(.15)), 0.);
				QImage img(":/worlds/heightmaps/" + w.m_HeightmapFile);
				if(img.isNull())
					qWarning() << "AuCustomWorlds" << w.m_Key << "no heightmap" << w.m_HeightmapFile;
				else
				{
					img = img.convertToFormat(QImage::Format_Grayscale16);
					w.m_HmW = img.width();
					w.m_HmH = img.height();
					w.m_Hm.resize(w.m_HmW*w.m_HmH);
					for(int y=0; y<w.m_HmH; y++)
					{
						const quint16* line = (const quint16*)img.constScanLine(y);
						for(int x=0; x<w.m_HmW; x++)
							w.m_Hm[y*w.m_HmW + x] = line[x];
					}
				}
			}

			quint32 hv = 2166136261u;
			for(int ci=0; ci<w.m_Key.length(); ci++)
			{
				hv ^= w.m_Key.at(ci).unicode();
				hv *= 16777619u;
			}
			int tag = 2 + (int)(hv % 1000000u);
			while(m_ByTag.contains(tag))
				tag = 2 + (tag - 1) % 1000000;
			w.m_Tag = tag;
			m_ByTag.insert(tag, m_Worlds.count());
			m_ByKey.insert(w.m_Key, m_Worlds.count());
			m_Worlds.append(w);
		}
		if(!m_Worlds.isEmpty())
			qInfo() << "custom worlds:" << m_Worlds.count() << "loaded";
	}
};

const Data& TheData()
{
	static const Data s_Data;
	return s_Data;
}
}

AuCustomWorld::AuCustomWorld()
{
	m_Star = 0;
	m_Planet = 0;
	m_Moon = 0;
	m_Tag = 0;
	m_Seed = 0;
	m_RadiusKm = 0;
	m_AtmDensity = -1;
	m_AtmType = -1;
	m_Water = -1;
	m_Style = -1;
	m_RandomFeatures = true;
	m_LowM = -600;
	m_HighM = 500;
	m_Detail = .15;
	m_HmW = 0;
	m_HmH = 0;
}

double AuCustomWorld::HeightmapM(double lat, double lon) const
{
	double pi = 3.14159265358979323846;
	double u = (lon + pi)/(2.*pi)*m_HmW - .5;
	double v = (pi/2. - lat)/pi*m_HmH - .5;
	if(v < 0)
		v = 0;
	if(v > m_HmH - 1)
		v = m_HmH - 1;
	double fu = floor(u), fv = floor(v);
	double tu = u - fu, tv = v - fv;
	int x0 = (int)fu % m_HmW;
	if(x0 < 0)
		x0 += m_HmW;
	int x1 = (x0 + 1) % m_HmW;
	int y0 = (int)fv, y1 = MIN(y0 + 1, m_HmH - 1);
	double a = m_Hm[y0*m_HmW + x0], b = m_Hm[y0*m_HmW + x1], c = m_Hm[y1*m_HmW + x0], d = m_Hm[y1*m_HmW + x1];
	double t = ((a*(1. - tu) + b*tu)*(1. - tv) + (c*(1. - tu) + d*tu)*tv)/65535.;
	return m_LowM + (m_HighM - m_LowM)*t;
}

bool AuCustomWorlds::HasAny()
{
	return !TheData().m_Worlds.isEmpty();
}

const AuCustomWorld* AuCustomWorlds::Match(const QString& systemCatalogName, int star, int planet, int moon)
{
	const Data& d = TheData();
	if(d.m_Worlds.isEmpty())
		return 0;
	int i = d.m_ByKey.value(WorldKey(systemCatalogName, star, planet, moon), -1);
	return i < 0 ? 0 : &d.m_Worlds[i];
}

const AuCustomWorld* AuCustomWorlds::ByTag(int tag)
{
	const Data& d = TheData();
	int i = d.m_ByTag.value(tag, -1);
	return i < 0 ? 0 : &d.m_Worlds[i];
}

int AuCustomWorlds::LandformKind(const QString& name)
{
	return FindName(name, c_LandformKinds, c_LandformKindCount);
}
