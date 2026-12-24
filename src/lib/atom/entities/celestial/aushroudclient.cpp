// Copyright (c) 2026 OpenShores

#include "aushroudclient.h"
#include "auglobal.h"
#include "aushroud.h"
#include "dasector.h"
#include "dasolarsystem.h"
#include "daworldll.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QMutex>
#include <QSaveFile>
#include <QStringList>
#include <QTextStream>
#include <map>

typedef std::map<ShroudKey, std::pair<int, int> > ShroudSeenMap;

static QMutex s_ShroudClientMutex;
static QHash<quint32, int> s_ShroudSystems;
static ShroudSeenMap s_ShroudSeen;
static quint32 s_ShroudPerson = 0;

static QString ShroudClientFile(quint32 person)
{
	return QDir(g_Au.CacheGame()).absoluteFilePath(QString("Shroud-%1-%2")
			.arg(qHash(g_Au.SceneMasterName()), 8, 16, QChar('0')).arg(person));
}

static void ShroudClientLoad(quint32 person)
{
	s_ShroudSeen.clear();
	s_ShroudPerson = person;
	QFile file(ShroudClientFile(person));
	if(!file.open(QIODevice::ReadOnly | QIODevice::Text))
		return;
	QTextStream in(&file);
	if(in.readLine() != QString("OpenShores Shroud 1"))
		return;
	while(!in.atEnd())
	{
		QStringList v = in.readLine().split(' ');
		if(v.size() != 5)
			continue;
		int level = v[3].toInt();
		if(level < 0 || level > SHROUD_LEVEL_MAX)
			continue;
		s_ShroudSeen[ShroudKey(v[0].toInt(), v[1].toInt(), v[2].toInt())] = std::make_pair(level, v[4].toInt());
	}
}

static void ShroudClientSave()
{
	QDir().mkpath(g_Au.CacheGame());
	QSaveFile file(ShroudClientFile(s_ShroudPerson));
	if(!file.open(QIODevice::WriteOnly | QIODevice::Text))
	{
		qWarning("AuShroudClient::Save cannot write %s", qPrintable(file.fileName()));
		return;
	}
	QTextStream out(&file);
	out << "OpenShores Shroud 1\n";
	for(ShroudSeenMap::const_iterator si = s_ShroudSeen.begin(); si != s_ShroudSeen.end(); si++)
		out << si->first.x << ' ' << si->first.y << ' ' << si->first.z << ' ' << si->second.first << ' '
				<< si->second.second << '\n';
	out.flush();
	if(!file.commit())
		qWarning("AuShroudClient::Save commit failed %s", qPrintable(file.fileName()));
}

void AuShroudClient::NoteWire(quint32 systemId, quint8 wire)
{
	QMutexLocker lock(&s_ShroudClientMutex);
	if(wire & SHROUD_WIRE_PRESENT)
		s_ShroudSystems.insert(systemId, qMin((wire >> SHROUD_WIRE_SHIFT) & 0x07, SHROUD_LEVEL_MAX));
	else
		s_ShroudSystems.remove(systemId);
}

int AuShroudClient::LevelAt(const DaAtom* sceneAtom)
{
	if(!sceneAtom)
		return 0;
	const DaSolarSystem* system = sceneAtom->FindParentSolarSystem();
	if(!system)
		return 0;
	QMutexLocker lock(&s_ShroudClientMutex);
	quint32 person = sceneAtom->Id().GetID();
	if(person != s_ShroudPerson)
		ShroudClientLoad(person);
	QHash<quint32, int>::const_iterator li = s_ShroudSystems.constFind(system->Id().GetID());
	if(li == s_ShroudSystems.constEnd())
		return 0;
	int level = li.value();
	const DaSector* sector = system->FindParentSector();
	if(sector)
	{
		ShroudKey k = AuShroud::KeyOf(sector->Location());
		int today = (int)QDateTime::currentDateTimeUtc().date().toJulianDay();
		ShroudSeenMap::iterator si = s_ShroudSeen.find(k);
		if(si == s_ShroudSeen.end() || si->second.first != level || si->second.second != today)
		{
			s_ShroudSeen[k] = std::make_pair(level, today);
			ShroudClientSave();
		}
	}
	return level;
}

float AuShroudClient::FogFadeAt(const DaAtom* sceneAtom)
{
	if(!sceneAtom || sceneAtom->IsInAtmosphere())
		return 0.f;
	const DaWorldLL* world = sceneAtom->FindParentWorldInEnv();
	if(!world)
		return 1.f;
	AuPoint loc;
	if(!sceneAtom->GetLocationRelativeToParent(loc, world))
		return 1.f;
	double top = qMax(world->AtmosphereRadius(), world->GlobeRadius());
	if(!(top > 0.))
		return 1.f;
	return (float)qBound(0., (loc.Length() - top)/(top*2.), 1.);
}

void AuShroudClient::Seen(QList<AuShroudClientSeen>& out)
{
	QMutexLocker lock(&s_ShroudClientMutex);
	for(ShroudSeenMap::const_iterator si = s_ShroudSeen.begin(); si != s_ShroudSeen.end(); si++)
	{
		AuShroudClientSeen s;
		s.m_Loc = AuPoint(si->first.x * SHROUD_SECTOR_PC, si->first.y * SHROUD_SECTOR_PC, si->first.z * SHROUD_SECTOR_PC);
		s.m_Level = si->second.first;
		s.m_Day = si->second.second;
		out.append(s);
	}
}
