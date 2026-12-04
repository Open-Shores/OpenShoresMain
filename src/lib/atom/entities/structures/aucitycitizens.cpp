// Copyright (c) 2026 OpenShores

#include "aucitycitizens.h"
#include "auglobal.h"
#include "aunaming.h"
#include "auweather.h"
#include "dabd.h"
#include "danpc.h"
#include "daatomlist.h"
#include "daworldll.h"
#include <QDateTime>
#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include <QSharedPointer>
#include <cmath>

const int s_MaxCitizens = 24;
const int s_ResidentsPerCitizen = 10;
const int s_MaxVisible = 12;
const int s_MaxDeparturesPerTick = 2;
const double s_AppearMeters = 400;
const double s_VanishMeters = 500;
const double s_ReachMeters = 4;
const double s_WalkMetersPerSec = 1.35;
const qint64 s_WalkerFreshMSecs = 60000;
const int s_RosterRefreshSecs = 600;
const int s_AwaySecsAfterKilled = 6*3600;

enum PHASE
{
	PH_Night,
	PH_Morning,
	PH_Day,
	PH_Evening,
};

struct Citizen
{
	AuId			m_Home;
	AuId			m_Work;
	QList<AuId>		m_Errands;
	QList<AuId>		m_Evening;
	float			m_LeaveHome = 0.2f;
	float			m_LeaveWork = 0.3f;
	int				m_DelaySecs = 0;
	bool			m_NightOwl = false;
	QString			m_Name;
	int				m_Chroma = -1;

	AuId			m_At;
	AuTime			m_AwayUntil;
	AuId			m_OutingBd;
	AuTime			m_OutingUntil;
	bool			m_EveningDecided = false;
	bool			m_NightDone = false;
	AuTime			m_PendingSince;

	bool			m_Walking = false;
	AuId			m_From;
	AuId			m_To;
	QList<AuPoint>	m_Points;
	double			m_Feet = 0;
	AuTime			m_Depart;

	AuId			m_Npc;
	int				m_Next = 0;
	AuPoint			m_LastPos;
	AuTime			m_LastProgress;
	AuTime			m_Since;
	AuTime			m_NudgeUntil;
	AuTime			m_FightUntil;
	int				m_Nudges = 0;
	bool			m_Fleeing = false;
	AuPoint			m_FleePoint;
	AuId			m_FleeBd;
};

struct CityState
{
	quint32			m_Signature = 0;
	AuTime			m_Checked;
	QList<Citizen>	m_Citizens;
	float			m_SunPrev = -1.f;
	float			m_SunPeak = 1.f;
	int				m_Trend = 0;
	int				m_FlatMinutes = 0;
	AuTime			m_SunSampled;
};

static QMutex s_Lock;
static QHash<quint32, QSharedPointer<CityState> > s_Cities;
static QHash<quint32, qint64> s_Walkers;

static quint32 Mix(quint32 x)
{
	x ^= x >> 16;
	x *= 0x7feb352dU;
	x ^= x >> 15;
	x *= 0x846ca68bU;
	x ^= x >> 16;
	return x;
}

struct CitizenRng
{
	quint32 m_State;
	CitizenRng(quint32 seed) : m_State(seed) {}
	quint32 Next()
	{
		m_State = Mix(m_State + 0x9e3779b9U);
		return m_State;
	}
	int Below(int n)
	{
		return n > 0 ? (int)(Next() % (quint32)n) : 0;
	}
	float Unit()
	{
		return (Next() & 0xFFFFFF) / 16777216.f;
	}
};

static void Register(quint32 npcId)
{
	qint64 ms = QDateTime::currentMSecsSinceEpoch();
	QMutexLocker lock(&s_Lock);
	s_Walkers.insert(npcId, ms);
}

static void Unregister(quint32 npcId)
{
	QMutexLocker lock(&s_Lock);
	s_Walkers.remove(npcId);
}

static QSharedPointer<CityState> CityFor(quint32 capitolId)
{
	QMutexLocker lock(&s_Lock);
	QSharedPointer<CityState>& city = s_Cities[capitolId];
	if(city.isNull())
		city = QSharedPointer<CityState>(new CityState);
	return city;
}

static bool IsWorkplace(int iid)
{
	if(iid >= IID_Farm && iid <= IID_NuclearFuelPlant)
		return iid != IID_AerialPlatform && iid != IID_SeaPlatform && iid != IID_GroundPlatform;
	switch(iid)
	{
	case IID_Warehouse:
	case IID_Bank:
	case IID_Broker:
	case IID_Casino:
	case IID_Grocery:
	case IID_RetailStore:
	case IID_Cantina:
	case IID_AirportRadar:
	case IID_AirportRepairShop:
	case IID_AirportTerminal:
	case IID_Arena:
	case IID_Zoo:
	case IID_Park:
	case IID_PoliceAcademy:
	case IID_Church:
	case IID_Hospital:
	case IID_FireDepartment:
	case IID_Capitol:
	case IID_PoliceDepartment:
	case IID_School:
	case IID_Observatory:
	case IID_Biodome:
	case IID_MassMedia:
	case IID_PaperMill:
		return true;
	default:
		break;
	}
	return false;
}

static bool IsErrandPlace(int iid)
{
	return iid == IID_Grocery || iid == IID_RetailStore || iid == IID_Park || iid == IID_Bank || iid == IID_Church;
}

static bool IsEveningPlace(int iid)
{
	return iid == IID_Cantina || iid == IID_Casino || iid == IID_RetailStore || iid == IID_Park || iid == IID_Church;
}

static bool IsNightPlace(int iid)
{
	return iid == IID_Cantina || iid == IID_Casino;
}

static AuPoint RoutePoint(const QList<AuPoint>& points, double traveled, int& nextPoint)
{
	for(int ip=1; ip<points.size(); ip++)
	{
		double leg = points[ip-1].Distance(points[ip]);
		if(leg > 0 && traveled <= leg)
		{
			nextPoint = ip;
			return points[ip-1] + (points[ip] - points[ip-1]) * (traveled / leg);
		}
		traveled -= leg;
	}
	nextPoint = points.size() - 1;
	return points.last();
}

static double RouteFeet(const QList<AuPoint>& points)
{
	double feet = 0;
	for(int ip=1; ip<points.size(); ip++)
		feet += points[ip-1].Distance(points[ip]);
	return feet;
}

static double Nearest(const QList<AuPoint>& players, const AuPoint& at)
{
	double best = -1;
	for(int ip=0; ip<players.size(); ip++)
	{
		double d = at.Distance(players[ip]);
		if(best < 0 || d < best)
			best = d;
	}
	return best;
}

static DaBd* FindBd(DaWorldLL* world, const AuId& id)
{
	return id.IsNull() ? 0 : dynamic_cast<DaBd*>(world->FindIdRecursive(id));
}

static bool DoorPoint(DaWorldLL* world, DaBd* bd, const AuPoint& toward, AuPoint& out)
{
	int door = -1;
	int hole = -1;
	AuPoint local = bd->Transform().UnProject(toward);
	AuPoint entrance = bd->EntranceLocation(local, door, hole, true, true);
	if(door < 0 && hole < 0)
		return false;
	AuPoint at = bd->Transform().Project(entrance);
	AuPoint up = -world->GravityDir(at);
	AuPoint away = at - bd->Location();
	away = away - up * away.Dot(up);
	if(away.Length() > 0.01)
	{
		away.Unit();
		at = at + away * (2 * FeetPerMeter());
	}
	out = at;
	return true;
}

static void KillWalker(DaWorldLL* world, Citizen& c)
{
	if(c.m_Npc.IsNull())
		return;
	Unregister(c.m_Npc.GetID());
	DaNpc* npc = dynamic_cast<DaNpc*>(world->FindIdRecursive(c.m_Npc));
	if(npc && !npc->IsBodyDyingOrDead())
		npc->Kill();
	c.m_Npc = AuId();
	c.m_Fleeing = false;
}

static void Arrive(DaWorldLL* world, Citizen& c, const AuId& at)
{
	KillWalker(world, c);
	c.m_Walking = false;
	c.m_At = at;
	c.m_Points.clear();
	c.m_Feet = 0;
	c.m_PendingSince = AuTime();
}

static void EndVisible(DaWorldLL* world, Citizen& c, const AuPoint* pos, const AuTime& now)
{
	double speed = s_WalkMetersPerSec * FeetPerMeter();
	if(pos && c.m_Points.size() >= 2)
	{
		int next = MAX(MIN(c.m_Points.size() - 1, c.m_Next), 1);
		double remaining = pos->Distance(c.m_Points[next]);
		for(int ip=next+1; ip<c.m_Points.size(); ip++)
			remaining += c.m_Points[ip-1].Distance(c.m_Points[ip]);
		remaining = MIN(remaining, c.m_Feet);
		c.m_Depart = now.AddSecs(-(qint64)((c.m_Feet - remaining) / speed));
	}
	KillWalker(world, c);
}

static void StartWalk(DaWorldLL* world, Citizen& c, const AuId& to, const AuTime& now)
{
	DaBd* fromBd = FindBd(world, c.m_At);
	DaBd* toBd = FindBd(world, to);
	if(!toBd)
		return;
	if(!fromBd)
	{
		c.m_At = to;
		return;
	}
	c.m_Walking = true;
	c.m_From = c.m_At;
	c.m_To = to;
	c.m_Depart = now;
	c.m_Npc = AuId();
	c.m_Next = 0;
	c.m_PendingSince = AuTime();

	QList<AuPoint> points;
	double feet = 0;
	if(world->FindRoadRoute(c.m_From, to, points, feet) && points.size() >= 2)
	{
		AuPoint door;
		if(DoorPoint(world, fromBd, points[1], door))
			points[0] = door;
		else
			points.removeFirst();
		if(points.size() >= 2 && DoorPoint(world, toBd, points[points.size()-2], door))
			points.last() = door;
		else if(!points.isEmpty())
			points.removeLast();
	}
	else
		points.clear();
	if(points.size() < 2)
	{
		c.m_Points.clear();
		c.m_Feet = fromBd->Location().Distance(toBd->Location());
		return;
	}
	c.m_Points = points;
	c.m_Feet = RouteFeet(points);
}

static bool Crowded(DaWorldLL* world, const AuPoint& at)
{
	AuGlobeLLF ll;
	if(!world->LLOfLoc(ll, at))
		return true;
	int maxNearbyPeople = (int)ceilf(world->CityAmbientLight(ll, WORLDTEX_Count) * 10.f);
	int nearby = 0;
	DaAtomList subs;
	world->ListNormalSubatoms(subs);
	for(DaAtomList::const_iterator si = subs.cbegin(); si != subs.cend(); si++)
	{
		DaNpc* worker = dynamic_cast<DaNpc*>(*si);
		if(!worker || !worker->IsNpcWorker() || worker->IsBodyDyingOrDead())
			continue;
		if(worker->Location().Distance(at) < 50*FeetPerMeter())
			nearby++;
	}
	return nearby > maxNearbyPeople;
}

static AuId RecentAttacker(DaNpc* npc)
{
	AuId attacker;
	qint64 freshest = -1;
	const AuUnitDamageHash& damage = npc->LockUnitDamage();
	for(AuUnitDamageHash::const_iterator di = damage.cbegin(); di != damage.cend(); di++)
	{
		qint64 age = (*di).second.m_LastDamage.ElapsedSec();
		if(age < 15 && (freshest < 0 || age < freshest))
		{
			freshest = age;
			attacker = (*di).first;
		}
	}
	npc->UnlockUnitDamage();
	return attacker;
}

static void Alarm(DaWorldLL* world, DaBd* capitol, const AuId& attacker, DaNpc* victim, const AuPoint& at)
{
	DaAtomList subs;
	world->ListNormalSubatoms(subs);
	for(DaAtomList::const_iterator si = subs.cbegin(); si != subs.cend(); si++)
	{
		DaNpc* helper = dynamic_cast<DaNpc*>(*si);
		if(!helper || helper == victim || helper->Is(attacker) || helper->IsBodyDyingOrDead())
			continue;
		if(helper->EmpireId() != capitol->EmpireId())
			continue;
		if(helper->IsNpcTroop() && helper->Location().Distance(at) < 300 * FeetPerMeter())
			helper->AmendOrder(ORDER_AttackTarget, attacker, AuPoint(0,0), 0);
	}
}

static int Phase(DaWorldLL* world, DaBd* capitol, CityState& city, const AuTime& now, float& rel)
{
	float sun = world->QuerySunlightAtSeaLevel(capitol->Location());
	qint64 sinceSample = city.m_SunSampled.IsNull() ? -1 : city.m_SunSampled.MSecsTo(now);
	if(sinceSample < 0 || sinceSample >= 60000)
	{
		if(city.m_SunPrev >= 0)
		{
			float d = sun - city.m_SunPrev;
			if(fabsf(d) > 0.0005f)
			{
				city.m_Trend = d > 0 ? 1 : -1;
				city.m_FlatMinutes = 0;
			}
			else
				city.m_FlatMinutes++;
		}
		city.m_SunPrev = sun;
		city.m_SunPeak = MAX(MAX(city.m_SunPeak * 0.9995f, 0.05f), sun);
		city.m_SunSampled = now;
	}
	float lit = MIN(1.f, sun / MAX(city.m_SunPeak, 0.05f));

	if((city.m_FlatMinutes > 90 && lit >= 0.04f) || city.m_FlatMinutes > 30*60)
	{
		qint64 ms = g_Au.CoordinatedTime().MSecsSinceEpoch();
		double hour = (double)((ms / 1000) % 86400) / 3600.0;
		if(hour >= 6 && hour < 9)
		{
			rel = (float)(0.04 + (hour - 6) / 3 * 0.66);
			return PH_Morning;
		}
		if(hour >= 9 && hour < 17)
		{
			rel = 1.f;
			return PH_Day;
		}
		if(hour >= 17 && hour < 22)
		{
			rel = (float)(0.7 - (hour - 17) / 5 * 0.66);
			return PH_Evening;
		}
		rel = 0.f;
		return PH_Night;
	}

	if(lit < 0.04f)
	{
		rel = 0.f;
		return PH_Night;
	}
	if(lit >= 0.7f || city.m_Trend == 0)
	{
		rel = 1.f;
		return PH_Day;
	}
	rel = lit;
	return city.m_Trend > 0 ? PH_Morning : PH_Evening;
}

static AuId BasePlace(const Citizen& c, int phase, float rel)
{
	switch(phase)
	{
	case PH_Morning:
		return rel >= c.m_LeaveHome ? c.m_Work : c.m_Home;
	case PH_Day:
		return c.m_Work;
	case PH_Evening:
		return rel <= c.m_LeaveWork ? c.m_Home : c.m_Work;
	default:
		break;
	}
	return c.m_Home;
}

static void HideAll(DaWorldLL* world, CityState& city, const AuTime& now)
{
	for(int ic=0; ic<city.m_Citizens.size(); ic++)
	{
		Citizen& c = city.m_Citizens[ic];
		if(c.m_Npc.IsNull())
			continue;
		DaNpc* npc = dynamic_cast<DaNpc*>(world->FindIdRecursive(c.m_Npc));
		AuPoint pos = npc && npc->Parent() == world ? npc->Location() : c.m_LastPos;
		EndVisible(world, c, &pos, now);
	}
}

static void Refresh(DaBd* capitol, DaWorldLL* world, CityState& city, const AuTime& now, int phase, float rel)
{
	city.m_Checked = now;
	DaAtomList bds;
	capitol->CourierCityBds(capitol->Id(), true, bds);
	QList<DaBd*> homes;
	QList<int> homeWeights;
	QList<DaBd*> works;
	QList<AuId> errands;
	QList<AuId> evenings;
	QList<AuId> nights;
	int residents = 0;
	quint32 signature = Mix(capitol->Id().GetID());
	for(int ib=0; ib<bds.size(); ib++)
	{
		DaBd* bd = (DaBd*)bds[ib];
		if(!bd || bd->IsUnderConstruction() || bd->IsMilitary())
			continue;
		int iid = (int)bd->IndustryId();
		int weight = 0;
		if(iid == IID_House || iid == IID_Apartment || iid == IID_Hotel)
		{
			weight = (int)bd->Residents();
			residents += weight;
			homes.append(bd);
			homeWeights.append(weight);
		}
		else if(IsWorkplace(iid))
			works.append(bd);
		if(IsErrandPlace(iid))
			errands.append(bd->Id());
		if(IsEveningPlace(iid))
			evenings.append(bd->Id());
		if(IsNightPlace(iid))
			nights.append(bd->Id());
		signature = Mix(signature ^ (bd->Id().GetID() * 31U + (quint32)iid * 7U + (quint32)(weight / s_ResidentsPerCitizen)));
	}
	signature |= 1;
	if(signature == city.m_Signature)
		return;
	HideAll(world, city, now);
	city.m_Signature = signature;
	city.m_Citizens.clear();

	int count = MIN(s_MaxCitizens, (residents + s_ResidentsPerCitizen - 1) / s_ResidentsPerCitizen);
	if(homes.isEmpty() || works.isEmpty() || count <= 0)
		return;
	bool anyWeight = residents > 0;
	for(int ic=0; ic<count; ic++)
	{
		CitizenRng rng(Mix(capitol->Id().GetID() * 2654435761U + (quint32)ic * 40503U));
		Citizen c;
		if(anyWeight)
		{
			int pick = rng.Below(residents);
			for(int ih=0; ih<homes.size(); ih++)
			{
				if(pick < homeWeights[ih])
				{
					c.m_Home = homes[ih]->Id();
					break;
				}
				pick -= homeWeights[ih];
			}
		}
		if(c.m_Home.IsNull())
			c.m_Home = homes[rng.Below(homes.size())]->Id();
		c.m_Work = works[rng.Below(works.size())]->Id();
		for(int ie=0; ie<2 && !errands.isEmpty(); ie++)
		{
			AuId place = errands[rng.Below(errands.size())];
			if(!(place == c.m_Work) && !c.m_Errands.contains(place))
				c.m_Errands.append(place);
		}
		if(!nights.isEmpty())
		{
			AuId place = nights[rng.Below(nights.size())];
			if(!(place == c.m_Work))
				c.m_Evening.append(place);
		}
		for(int ie=0; ie<2 && !evenings.isEmpty(); ie++)
		{
			AuId place = evenings[rng.Below(evenings.size())];
			if(!(place == c.m_Work) && !c.m_Evening.contains(place))
				c.m_Evening.append(place);
		}
		c.m_LeaveHome = 0.08f + 0.4f * rng.Unit();
		c.m_LeaveWork = 0.15f + 0.4f * rng.Unit();
		c.m_DelaySecs = rng.Below(150);
		c.m_NightOwl = rng.Below(100) < 15;
		c.m_Chroma = g_Au.Dice().Roll(1,2,-1);
		c.m_Name = AuNaming::Person(capitol, capitol->ResidentSpecies(), c.m_Chroma);
		c.m_At = BasePlace(c, phase, rel);
		city.m_Citizens.append(c);
	}
}

static void Schedule(DaWorldLL* world, Citizen& c, int phase, float rel, const AuTime& now, bool storm, int& departures)
{
	AuId base = BasePlace(c, phase, rel);
	if(phase == PH_Morning || phase == PH_Day)
		c.m_EveningDecided = false;
	if(phase == PH_Day)
		c.m_NightDone = false;
	if(!c.m_OutingBd.IsNull() && !(now < c.m_OutingUntil))
		c.m_OutingBd = AuId();
	if(c.m_OutingBd.IsNull() && !storm)
	{
		if(phase == PH_Day && c.m_At == c.m_Work && !c.m_Errands.isEmpty() && g_Au.Dice().Roll(1,1800) == 1)
		{
			c.m_OutingBd = c.m_Errands[g_Au.Dice().Roll(1, c.m_Errands.size(), -1)];
			c.m_OutingUntil = now.AddSecs(60 * g_Au.Dice().Roll(1,16,9));
		}
		else if(phase == PH_Evening && c.m_At == c.m_Work && base == c.m_Home && !c.m_EveningDecided)
		{
			c.m_EveningDecided = true;
			if(!c.m_Evening.isEmpty() && g_Au.Dice().Roll(1,100) <= 35)
			{
				c.m_OutingBd = c.m_Evening[g_Au.Dice().Roll(1, c.m_Evening.size(), -1)];
				c.m_OutingUntil = now.AddSecs(60 * g_Au.Dice().Roll(1,61,29));
			}
		}
		else if(phase == PH_Night && c.m_NightOwl && !c.m_NightDone && c.m_At == c.m_Home && !c.m_Evening.isEmpty() &&
				g_Au.Dice().Roll(1,300) == 1)
		{
			c.m_NightDone = true;
			c.m_OutingBd = c.m_Evening.first();
			c.m_OutingUntil = now.AddSecs(60 * g_Au.Dice().Roll(1,61,29));
		}
	}
	AuId dest = c.m_OutingBd.IsNull() ? base : c.m_OutingBd;
	if(dest.IsNull() || dest == c.m_At)
	{
		c.m_PendingSince = AuTime();
		return;
	}
	if(storm)
		return;
	if(c.m_PendingSince.IsNull())
		c.m_PendingSince = now;
	if(c.m_PendingSince.MSecsTo(now) < (qint64)c.m_DelaySecs * 1000)
		return;
	if(departures >= s_MaxDeparturesPerTick)
		return;
	departures++;
	StartWalk(world, c, dest, now);
}

static void TickWalk(DaBd* capitol, DaWorldLL* world, Citizen& c, const AuTime& now, const QList<AuPoint>& players,
		bool hidden, int& visible)
{
	double speed = s_WalkMetersPerSec * FeetPerMeter();
	double appear = s_AppearMeters * FeetPerMeter();
	double vanish = s_VanishMeters * FeetPerMeter();
	double reach = s_ReachMeters * FeetPerMeter();

	if(c.m_Npc.IsNull())
	{
		double traveled = MAX(c.m_Depart.MSecsTo(now) / 1000.0 * speed, 0.);
		if(traveled >= c.m_Feet || c.m_Points.size() < 2)
		{
			if(traveled >= c.m_Feet)
				Arrive(world, c, c.m_To);
			return;
		}
		if(hidden || visible >= s_MaxVisible || players.isEmpty())
			return;
		int next;
		AuPoint at = RoutePoint(c.m_Points, traveled, next);
		double closest = Nearest(players, at);
		if(closest < 0 || closest > appear)
			return;
		if(Crowded(world, at))
			return;
		DaNpc* npc = capitol->CourierSpawn(world, at, c.m_Name, c.m_Chroma);
		if(!npc)
			return;
		npc->SetPedestrian(true);
		npc->SetOrder(ORDER_GoToTarget, world->Id(), c.m_Points[next]);
		Register(npc->Id().GetID());
		c.m_Npc = npc->Id();
		c.m_Next = next;
		c.m_LastPos = at;
		c.m_LastProgress = now;
		c.m_Since = now;
		c.m_Nudges = 0;
		c.m_NudgeUntil = AuTime();
		c.m_FightUntil = AuTime();
		c.m_Fleeing = false;
		visible++;
		return;
	}

	DaNpc* npc = dynamic_cast<DaNpc*>(world->FindIdRecursive(c.m_Npc));
	if(npc && npc->IsBodyDyingOrDead())
	{
		Unregister(c.m_Npc.GetID());
		c.m_Npc = AuId();
		c.m_Fleeing = false;
		Arrive(world, c, c.m_Home);
		c.m_AwayUntil = now.AddSecs(s_AwaySecsAfterKilled);
		c.m_OutingBd = AuId();
		return;
	}
	if(!npc || npc->Parent() != world)
	{
		if(c.m_Since.MSecsTo(now) < 6000)
			return;
		AuPoint last = c.m_LastPos;
		EndVisible(world, c, &last, now);
		return;
	}
	Register(npc->Id().GetID());
	AuPoint pos = npc->Location();
	if(hidden)
	{
		EndVisible(world, c, &pos, now);
		return;
	}
	double closest = Nearest(players, pos);
	if(closest < 0 || closest > vanish)
	{
		EndVisible(world, c, &pos, now);
		return;
	}

	AuId attacker = RecentAttacker(npc);
	if(!attacker.IsNull())
	{
		bool alarm = c.m_FightUntil.IsNull() || c.m_FightUntil < now;
		c.m_FightUntil = now.AddSecs(20);
		if(alarm)
			Alarm(world, capitol, attacker, npc, pos);
		if(!c.m_Fleeing && c.m_Points.size() >= 2)
		{
			bool back = pos.Distance(c.m_Points.first()) < pos.Distance(c.m_Points.last());
			c.m_FleePoint = back ? c.m_Points.first() : c.m_Points.last();
			c.m_FleeBd = back ? c.m_From : c.m_To;
			c.m_Fleeing = true;
			c.m_LastProgress = now;
			npc->SetPedestrian(false);
			npc->SetOrder(ORDER_GoToTarget, world->Id(), c.m_FleePoint);
		}
	}

	if(c.m_Fleeing)
	{
		if(pos.Distance(c.m_FleePoint) < reach)
		{
			Arrive(world, c, c.m_FleeBd);
			return;
		}
		if(pos.Distance(c.m_LastPos) > FeetPerMeter())
		{
			c.m_LastPos = pos;
			c.m_LastProgress = now;
		}
		else if(c.m_LastProgress.MSecsTo(now) > 30000)
		{
			Arrive(world, c, c.m_FleeBd);
			return;
		}
		if(npc->Order() != ORDER_GoToTarget || !(npc->OrderTarget() == world->Id()) ||
				npc->OrderLoc().Distance(c.m_FleePoint) > FeetPerMeter())
			npc->SetOrder(ORDER_GoToTarget, world->Id(), c.m_FleePoint);
		return;
	}

	while(c.m_Next < c.m_Points.size() && pos.Distance(c.m_Points[c.m_Next]) < reach)
		c.m_Next++;
	if(c.m_Next >= c.m_Points.size())
	{
		Arrive(world, c, c.m_To);
		return;
	}

	if(pos.Distance(c.m_LastPos) > FeetPerMeter())
	{
		c.m_LastPos = pos;
		c.m_LastProgress = now;
		c.m_Nudges = 0;
	}
	else if(c.m_LastProgress.MSecsTo(now) > 10000 && (c.m_NudgeUntil.IsNull() || c.m_NudgeUntil < now))
	{
		if(c.m_Nudges < 2)
		{
			AuPoint dir = c.m_Points[c.m_Next] - pos;
			dir.Unit();
			AuPoint up = -world->GravityDir(pos);
			AuPoint side = dir.Cross(up);
			side.Unit();
			AuPoint step = pos + side * ((c.m_Nudges == 0 ? 3 : -3) * FeetPerMeter()) - dir * (1.5 * FeetPerMeter());
			npc->SetOrder(ORDER_GoToTarget, world->Id(), step);
			c.m_Nudges++;
			c.m_NudgeUntil = now.AddSecs(4);
			c.m_LastProgress = now;
		}
		else if(closest > 60 * FeetPerMeter() || c.m_LastProgress.MSecsTo(now) > 30000)
		{
			AuPoint bend = c.m_Points[c.m_Next];
			capitol->CourierPlace(npc, world, bend);
			c.m_LastPos = bend;
			c.m_Next++;
			c.m_LastProgress = now;
			c.m_Nudges = 0;
		}
	}

	if(c.m_Next < c.m_Points.size() && (c.m_NudgeUntil.IsNull() || c.m_NudgeUntil < now))
	{
		if(npc->Order() != ORDER_GoToTarget || !(npc->OrderTarget() == world->Id()) ||
				npc->OrderLoc().Distance(c.m_Points[c.m_Next]) > FeetPerMeter())
			npc->SetOrder(ORDER_GoToTarget, world->Id(), c.m_Points[c.m_Next]);
	}

	if(c.m_Since.MSecsTo(now) > (qint64)(c.m_Feet / speed * 2000) + 300000)
		Arrive(world, c, c.m_To);
}

//static
bool AuCityCitizens::IsWalker(quint32 npcId)
{
	qint64 ms = QDateTime::currentMSecsSinceEpoch();
	QMutexLocker lock(&s_Lock);
	QHash<quint32, qint64>::const_iterator wi = s_Walkers.constFind(npcId);
	return wi != s_Walkers.cend() && ms - *wi < s_WalkerFreshMSecs;
}

//static
void AuCityCitizens::Tick(DaBd* capitol)
{
	if(!capitol || capitol->IndustryId() != IID_Capitol || capitol->IsUnderConstruction())
		return;
	DaWorldLL* world = capitol->FindParentWorldInEnv();
	if(!world)
		return;
	QSharedPointer<CityState> state = CityFor(capitol->Id().GetID());
	CityState& city = *state;
	AuTime now = AuTime::Now();

	if(!g_Au.m_EnableCityCitizens || !g_Au.m_EnableIndigenousEncounters)
	{
		HideAll(world, city, now);
		return;
	}

	float rel;
	int phase = Phase(world, capitol, city, now, rel);
	qint64 sinceCheck = city.m_Checked.IsNull() ? -1 : city.m_Checked.MSecsTo(now);
	if(sinceCheck < 0 || sinceCheck >= (qint64)s_RosterRefreshSecs * 1000)
		Refresh(capitol, world, city, now, phase, rel);
	if(city.m_Citizens.isEmpty())
		return;

	bool storm = false;
	{
		float hzStrength;
		bool hzActive;
		if(AuWxHazard::At(*world, g_Au.CoordinatedTime().MSecsSinceEpoch(), hzStrength, hzActive) && hzStrength > 0.f)
			storm = true;
	}

	int departures = 0;
	for(int ic=0; ic<city.m_Citizens.size(); ic++)
	{
		Citizen& c = city.m_Citizens[ic];
		if(c.m_Walking || !c.m_AwayUntil.IsNull())
			continue;
		Schedule(world, c, phase, rel, now, storm, departures);
	}

	int walking = 0;
	int visible = 0;
	for(int ic=0; ic<city.m_Citizens.size(); ic++)
	{
		const Citizen& c = city.m_Citizens[ic];
		if(c.m_Walking)
			walking++;
		if(!c.m_Npc.IsNull())
			visible++;
	}
	if(walking)
	{
		QList<AuPoint> players;
		DaAtomList people;
		world->FindPeopleOnLineRecursive(people);
		for(DaAtomList::const_iterator pi = people.cbegin(); pi != people.cend(); pi++)
		{
			AuPoint loc;
			if((*pi)->GetLocationRelativeToParent(loc, world))
				players.append(loc);
		}
		for(int ic=0; ic<city.m_Citizens.size(); ic++)
		{
			Citizen& c = city.m_Citizens[ic];
			if(!c.m_AwayUntil.IsNull())
			{
				if(now < c.m_AwayUntil)
					continue;
				c.m_AwayUntil = AuTime();
			}
			if(c.m_Walking)
				TickWalk(capitol, world, c, now, players, storm, visible);
		}
	}
	else
	{
		for(int ic=0; ic<city.m_Citizens.size(); ic++)
		{
			Citizen& c = city.m_Citizens[ic];
			if(!c.m_AwayUntil.IsNull() && !(now < c.m_AwayUntil))
				c.m_AwayUntil = AuTime();
		}
	}
}
