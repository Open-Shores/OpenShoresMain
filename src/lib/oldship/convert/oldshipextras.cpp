// Copyright (c) 2026 OpenShores

#include "oldshipconverter.h"

#include "oldshipedit.h"
#include <cmath>

namespace OldShip
{

const double EmitterHeight = DeckHeight / 2;

static bool IsFighterLoc(int t)
{
	return t >= DETAILTYPE_SpaceFighterLoc && t <= DETAILTYPE_SpaceFighterLocLast;
}

static bool IsSpaceVehicle(int commodity)
{
	return commodity == VEHICLE_SpaceFighter || commodity == VEHICLE_SpaceFighter2 || commodity == VEHICLE_SpaceTransport;
}

static AuScPart* FloorIcon(AuScPart::PART_TYPE type, const AuPoint& at, float turn)
{
	AuScPart* part = AuScPart::Create(type);
	AuScIcon* icon = dynamic_cast<AuScIcon*>(part);
	if(!icon)
	{
		delete part;
		return 0;
	}
	icon->MakeIcon(at, turn, AuMatrix4x4());
	return part;
}

void Converter::BuildGameTables()
{
	for(size_t i = 0; i < m_Ship.details.size(); i++)
	{
		const Detail& d = m_Ship.details[i];
		if(!DetailType::IsGameTable(d.type))
			continue;
		int room;
		P2 at;
		if(!FloorPlace(d, room, at))
		{
			Skip(QObject::tr("The game table %1 is not in an enterable room. Left out.").arg(Where(d)));
			continue;
		}
		const RoomData& rd = m_Rooms[room];
		AuPoint loc = At(at, rd.floorZ + VoidFloor);
		AuScPart* part = FloorIcon(AuScPart::Part_GameTable, loc, d.type == DETAILTYPE_GameTableTurned ? (float)(PI / 4) : 0.f);
		if(!part)
			continue;
		part->SetGroupName(rd.name);
		quint16 id = Add(*part, QString("game table %1").arg(Where(d)));
		delete part;
		if(!id)
			continue;
		ConvertInfo::StationInfo si;
		si.detailType = d.type;
		si.detailId = d.id;
		si.part = id;
		si.room = rd.name;
		si.what = "game table";
		si.at = loc;
		m_Info.tables.append(si);
	}
}

void Converter::BuildParking()
{
	for(size_t i = 0; i < m_Ship.details.size(); i++)
	{
		const Detail& d = m_Ship.details[i];
		if(!DetailType::IsVehicleLoc(d.type) && !IsFighterLoc(d.type))
			continue;
		bool forSpace = IsFighterLoc(d.type) || IsSpaceVehicle(d.extra);
		QString what = forSpace ? QString("space vehicle parking spot") : QString("ground vehicle parking spot");
		int room;
		P2 at;
		if(!FloorPlace(d, room, at))
		{
			Skip(QObject::tr("The vehicle location %1 is not in an enterable room. Left out.").arg(Where(d)));
			continue;
		}
		const RoomData& rd = m_Rooms[room];
		AuPoint loc = At(at, rd.floorZ + VoidFloor);
		double heading = (double)DetailType::Rotation(d.type);
		AuScPart* part = FloorIcon(forSpace ? AuScPart::Part_SpaceVehicleParkingSpot : AuScPart::Part_GroundVehicleParkingSpot,
				loc, (float)(heading - PI / 2));
		AuScIcon* icon = dynamic_cast<AuScIcon*>(part);
		if(!icon)
			continue;
		part->SetGroupName(rd.name);
		quint16 id = Add(*part, QString("%1 %2").arg(what).arg(Where(d)));
		delete part;
		if(!id)
			continue;
		ConvertInfo::StationInfo si;
		si.detailType = d.type;
		si.detailId = d.id;
		si.part = id;
		si.room = rd.name;
		si.what = what;
		si.at = loc;
		m_Info.parking.append(si);
	}
}

void Converter::BuildEmitters()
{
	for(size_t i = 0; i < m_Ship.details.size(); i++)
	{
		const Detail& d = m_Ship.details[i];
		if(d.type != DETAILTYPE_ContrailEmitter)
			continue;
		const Vec3 old = d.Loc();
		AuPoint loc = At(old.x, old.y, old.z + EmitterHeight);
		AuScPart* part = FloorIcon(AuScPart::Part_ContrailEmitter, loc, 0.f);
		if(!part)
			continue;
		int room = RoomAt(d.deck, P2(old.x, old.y), 0.05);
		if(room >= 0)
			part->SetGroupName(m_Rooms[room].name);
		quint16 id = Add(*part, QString("contrail emitter %1").arg(Where(d)));
		delete part;
		if(!id)
			continue;
		ConvertInfo::StationInfo si;
		si.detailType = d.type;
		si.detailId = d.id;
		si.part = id;
		si.room = RoomName(room);
		si.what = QString("contrail emitter");
		si.at = loc;
		m_Info.contrails.append(si);
	}

	QMap<int, QList<int> > byNumber;
	for(size_t i = 0; i < m_Ship.details.size(); i++)
	{
		const Detail& d = m_Ship.details[i];
		if(d.type != DETAILTYPE_WeaponEmitter)
			continue;
		const Vec3 old = d.Loc();
		int room = RoomAt(d.deck, P2(old.x, old.y), 0.05);
		byNumber[room >= 0 ? m_Ship.rooms[m_Rooms[room].index].style : 0].append((int)i);
	}
	if(byNumber.isEmpty())
		return;

	QVector<int> station, stationNumber;
	for(int s = 0; s < m_Info.stations.size(); s++)
	{
		if(m_Info.stations[s].detailType != DETAILTYPE_FireControlStation)
			continue;
		int number = -1;
		for(size_t k = 0; k < m_Ship.details.size(); k++)
		{
			const Detail& d = m_Ship.details[k];
			if(d.type != DETAILTYPE_FireControlStation || d.id != m_Info.stations[s].detailId)
				continue;
			const Vec3 old = d.Loc();
			int room = RoomAt(d.deck, P2(old.x, old.y), 0.05);
			if(room >= 0 && m_Rooms[room].type == ROOMTYPE_WeaponBay)
				number = m_Ship.rooms[m_Rooms[room].index].style;
		}
		station.append(s);
		stationNumber.append(number);
	}
	QVector<bool> taken(station.size(), false);
	QMap<int, int> given;
	for(int pass = 0; pass < 2; pass++)
		for(QMap<int, QList<int> >::const_iterator bi = byNumber.constBegin(); bi != byNumber.constEnd(); bi++)
			for(int e = 0; e < bi.value().size(); e++)
			{
				if(given.contains(bi.value()[e]))
					continue;
				for(int s = 0; s < station.size(); s++)
					if(!taken[s] && (pass == 1 || stationNumber[s] == bi.key()))
					{
						taken[s] = true;
						given[bi.value()[e]] = s;
						break;
					}
			}

	for(QMap<int, QList<int> >::const_iterator bi = byNumber.constBegin(); bi != byNumber.constEnd(); bi++)
		for(int e = 0; e < bi.value().size(); e++)
		{
			const Detail& d = m_Ship.details[bi.value()[e]];
			const Vec3 old = d.Loc();
			ConvertInfo::EmitterInfo ei;
			ei.detailId = d.id;
			ei.bayNumber = bi.key();
			ei.part = 0;
			ei.at = At(old.x, old.y, old.z + EmitterHeight);
			if(given.contains(bi.value()[e]))
			{
				const ConvertInfo::StationInfo& si = m_Info.stations[station[given[bi.value()[e]]]];
				AuScParts::iterator pi = m_Design.Parts().find(si.part);
				AuScConsoleFireControl* bay = pi != m_Design.Parts().end() ? dynamic_cast<AuScConsoleFireControl*>(*pi) : 0;
				if(bay)
				{
					bay->SetEmitLoc(ei.at);
					ei.part = si.part;
				}
			}
			if(!ei.part)
				Skip(QObject::tr("The weapon emitter %1 has no fire control station. Not used.").arg(Where(d)));
			m_Info.emitters.append(ei);
		}
}

void Converter::ReportRailings()
{
	for(size_t i = 0; i < m_Ship.details.size(); i++)
	{
		const Detail& d = m_Ship.details[i];
		if(d.type != DETAILTYPE_Railing)
			continue;
		const Vec3 loc = d.Loc();
		const P2 m(loc.x, loc.y);
		bool found = false;
		P2 u;
		for(int r = 0; r < m_Rooms.size() && !found; r++)
		{
			const RoomData& rd = m_Rooms[r];
			if(rd.deck != d.deck)
				continue;
			for(int k = 0; k < rd.poly.size() && !found; k++)
			{
				const P2& a = rd.poly[k];
				const P2& b = rd.poly[(k + 1) % rd.poly.size()];
				const P2 e = (b - a).Unit();
				double along = (m - a).Dot(e);
				if(fabs((m - a).Cross(e)) < .001 && along > .001 && along < (b - a).Length() - .001)
				{
					u = e;
					found = true;
				}
			}
		}
		if(!found)
			continue;
		const P2 n = u.Left();
		int roomA = RoomAt(d.deck, m - n), roomB = RoomAt(d.deck, m + n);
		double out = VoidInset + 0.4, z = d.deck * DeckHeight + PathHeight;
		if(!Walkable(roomA) || !Walkable(roomB) || !Contains(m_Rooms[roomA].inner, m - n * out)
				|| !Contains(m_Rooms[roomB].inner, m + n * out))
			continue;
		ConvertInfo::RailingInfo ri;
		ri.roomA = m_Rooms[roomA].name;
		ri.roomB = m_Rooms[roomB].name;
		ri.sideA = At(m - n * out, z);
		ri.sideB = At(m + n * out, z);
		m_Info.railings.append(ri);
	}
}

void Converter::ReportTheRest()
{
	int poles = 0, pivots = 0;
	for(size_t i = 0; i < m_Ship.details.size(); i++)
	{
		int t = m_Ship.details[i].type;
		if(t == DETAILTYPE_FlagPole || t == DETAILTYPE_LightPole)
			poles++;
		else if(t == DETAILTYPE_PivotPoint)
			pivots++;
	}
	if(poles)
		Note(Counted(poles, QObject::tr("1 flag pole or light pole was left out."),
				QObject::tr("%1 flag poles and light poles were left out.")));
	if(pivots && !m_Info.pivot && !m_Options.keepOrigin)
		Note(QObject::tr("The pivot point is outside the hull. The middle of the hull is used."));
}

}
