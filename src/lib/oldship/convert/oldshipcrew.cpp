// Copyright (c) 2026 OpenShores

#include "oldshipconverter.h"

#include "dbcommodity.h"
#include "oldshipedit.h"
#include <QSet>
#include <cmath>

namespace OldShip
{

namespace
{

struct StationKind
{
	int						detailType;
	AuScPart::PART_TYPE		part;
	const char*				name;
	COMMODITYID				plainest;
	SYSTEM					system;
	const char*				moduleName;
};

const StationKind Stations[] =
{
	{ DETAILTYPE_Helm, AuScPart::Part_ConsoleHelm, "helm", CID_Invalid, SYS_CommandAndControl, 0 },
	{ DETAILTYPE_CaptainsChair, AuScPart::Part_ConsoleCommand, "captain's chair", CID_Invalid, SYS_CommandAndControl, 0 },
	{ DETAILTYPE_NavigatorStation, AuScPart::Part_ConsoleNavigator, "navigator station", CID_Invalid, SYS_CommandAndControl, 0 },
	{ DETAILTYPE_EngineerStation, AuScPart::Part_ConsoleEngineer, "engineer station", CID_Invalid, SYS_CommandAndControl, 0 },
	{ DETAILTYPE_FireControlStation, AuScPart::Part_ConsoleFireControl, "fire control station", CID_BallisticWeaponBayModule,
			SYS_Weapon, "ballistic weapon bay" },
	{ DETAILTYPE_SensorStation, AuScPart::Part_ConsoleSensor, "sensor station", CID_SensorModule, SYS_Sensor, "sensor" },
	{ DETAILTYPE_ShieldStation, AuScPart::Part_ConsoleShield, "shield station", CID_EnergyShieldModule, SYS_Shield, "energy shield" },
	{ DETAILTYPE_PowerRelayStation, AuScPart::Part_ConsolePowerRelay, "power relay station", CID_Invalid, SYS_CommandAndControl, 0 },
	{ DETAILTYPE_TransporterStation, AuScPart::Part_ConsoleTransporter, "transporter station", CID_PersonnelTransporterModule,
			SYS_Transporter, "personnel transporter" },
	{ DETAILTYPE_MedicStation, AuScPart::Part_ConsoleMedic, "medic station", CID_SurgeryMedicalModule, SYS_SurgeryUnit, "surgery" },
	{ DETAILTYPE_TroopStation, AuScPart::Part_TroopPost, "troop station", CID_Invalid, SYS_CommandAndControl, 0 },
};

COMMODITYID ChosenModule(int cid, SYSTEM system, COMMODITYID plainest)
{
	return cid > 0 && cid < CID_Count && DbCommodity::IsScModule(system, (COMMODITYID)cid) ? (COMMODITYID)cid : plainest;
}

int ModuleFor(const std::vector<std::pair<int, int> >& modules, int number)
{
	for(size_t i = 0; i < modules.size(); i++)
		if(modules[i].first == number)
			return modules[i].second;
	return 0;
}

int StationBay(const Design& ship, const Detail& station)
{
	int own = BayNumberAt(ship, station);
	if(own >= 0)
		return own;
	QSet<int> manned;
	for(size_t i = 0; i < ship.details.size(); i++)
		if(ship.details[i].type == DETAILTYPE_FireControlStation)
			manned.insert(BayNumberAt(ship, ship.details[i]));
	int lowest = -1, loose = -1;
	for(size_t i = 0; i < ship.rooms.size(); i++)
	{
		if(ship.rooms[i].type != ROOMTYPE_WeaponBay)
			continue;
		int bay = ship.rooms[i].style;
		if(lowest < 0 || bay < lowest)
			lowest = bay;
		if(!manned.contains(bay) && (loose < 0 || bay < loose))
			loose = bay;
	}
	return loose >= 0 ? loose : lowest;
}

}

int ConsoleModuleKey(int detailId)
{
	return -1 - detailId;
}

int FireControlModule(const Design& ship, const Detail& station)
{
	int cid = ModuleFor(ship.bayModules, ConsoleModuleKey(station.id));
	if(!cid)
		cid = ModuleFor(ship.bayModules, StationBay(ship, station));
	return cid;
}

void Converter::BuildStations()
{
	QMap<int, int> made;
	QStringList names;
	int troopBerths = 0;
	for(int i = 0; i < m_Info.berths.size(); i++)
		if(m_Info.berths[i].what == QString("troop berth"))
			troopBerths++;
	QSet<int> padsUsed, surgeryUsed;
	bool sensorStation = false;
	for(size_t i = 0; i < m_Ship.details.size(); i++)
		sensorStation = sensorStation || m_Ship.details[i].type == DETAILTYPE_SensorStation;
	QStringList modules;
	for(size_t i = 0; i < m_Ship.details.size(); i++)
	{
		const Detail& d = m_Ship.details[i];
		const StationKind* kind = 0;
		for(size_t k = 0; k < sizeof(Stations) / sizeof(Stations[0]); k++)
			if(Stations[k].detailType == d.type)
				kind = &Stations[k];
		if(!kind)
			continue;
		P2 at;
		int room = StationRoom(d, kind->name, at);
		if(room < 0)
			continue;
		const RoomData& rd = m_Rooms[room];
		if(made[d.type] >= 10)
		{
			Skip(QObject::tr("The %1 %2 is one too many. The game allows ten.").arg(kind->name).arg(Where(d)));
			continue;
		}
		if(d.type == DETAILTYPE_FireControlStation && !sensorStation)
		{
			Skip(QObject::tr("The fire control station %1 has no sensor station. Left out.").arg(Where(d)));
			continue;
		}
		if(d.type == DETAILTYPE_TroopStation && made[d.type] >= troopBerths)
		{
			Skip(QObject::tr("The troop station %1 is left out. The game allows one per troop berth.").arg(Where(d)));
			continue;
		}
		double z = rd.floorZ + VoidFloor;
		AuScPart* part = AuScPart::Create(kind->part);
		AuScIcon* icon = dynamic_cast<AuScIcon*>(part);
		if(!icon)
		{
			delete part;
			continue;
		}
		icon->MakeIcon(At(at, z), 0.f, AuMatrix4x4());

		if(d.type == DETAILTYPE_TransporterStation)
			StationPads(part, d, room, z, padsUsed);
		int surgeryModule = 0;
		if(d.type == DETAILTYPE_MedicStation)
		{
			bool found = false;
			for(size_t k = 0; k < m_Ship.details.size() && !found; k++)
			{
				const Detail& s = m_Ship.details[k];
				const Vec3 sl = s.Loc();
				if(s.type == DETAILTYPE_SurgeryUnit && s.deck == d.deck && !surgeryUsed.contains((int)k)
						&& RoomAt(s.deck, P2(sl.x, sl.y), 0.05) == room && Contains(rd.inner, P2(sl.x, sl.y)))
				{
					AuScConsoleMedic* medic = dynamic_cast<AuScConsoleMedic*>(part);
					if(medic)
						medic->SetPatient(AuScPart::Patient_Prone, At(sl.x, sl.y, z), At(sl.x, sl.y + 1.0, z));
					surgeryUsed.insert((int)k);
					surgeryModule = s.extra;
					found = true;
				}
			}
			if(!found)
				Skip(QObject::tr("The medic station %1 has no surgery unit in its room.").arg(Where(d)));
		}
		int roomNumber = rd.index >= 0 && rd.index < (int)m_Ship.rooms.size() ? m_Ship.rooms[rd.index].style : -1;
		COMMODITYID module = CID_Invalid;
		if(kind->plainest != CID_Invalid)
		{
			int chosen = surgeryModule;
			if(d.type == DETAILTYPE_FireControlStation)
				chosen = FireControlModule(m_Ship, d);
			else if(d.type == DETAILTYPE_SensorStation)
				chosen = m_Ship.modules[6];
			else if(d.type == DETAILTYPE_ShieldStation)
				chosen = m_Ship.modules[7];
			else if(d.type == DETAILTYPE_TransporterStation)
				chosen = ModuleFor(m_Ship.transporterModules, roomNumber);
			module = ChosenModule(chosen, kind->system, kind->plainest);
		}
		if(module != CID_Invalid)
		{
			part->SetModule(module);
			if(module == kind->plainest)
				modules.append(QObject::tr("%1 (%2)").arg(kind->name).arg(kind->moduleName));
			else
				modules.append(QObject::tr("%1 (module %2)").arg(kind->name).arg((int)module));
		}
		part->SetGroupName(rd.name);
		quint16 id = Add(*part, QString("%1 %2").arg(kind->name).arg(Where(d)));
		delete part;
		if(!id)
			continue;
		made[d.type]++;
		if(d.type == DETAILTYPE_FireControlStation)
			GiveBayVolume(id);
		NoteStation(d, id, rd, kind->name, At(at, z));
	}
	for(size_t k = 0; k < sizeof(Stations) / sizeof(Stations[0]); k++)
		if(made.value(Stations[k].detailType))
			names.append(QString("%1 x %2").arg(made.value(Stations[k].detailType)).arg(Stations[k].name));
	Log(QObject::tr("Stations: %1.").arg(names.isEmpty() ? QObject::tr("none") : names.join(", ")));
	if(!modules.isEmpty())
		Log(QObject::tr("Station modules: %1.").arg(modules.join(", ")));

	int pads = 0, units = 0;
	for(size_t k = 0; k < m_Ship.details.size(); k++)
	{
		if(m_Ship.details[k].type == DETAILTYPE_TransporterPad && !padsUsed.contains((int)k))
			pads++;
		if(m_Ship.details[k].type == DETAILTYPE_SurgeryUnit && !surgeryUsed.contains((int)k))
			units++;
	}
	if(pads)
		Skip(Counted(pads, QObject::tr("1 transporter pad has no transporter station in its room. Decoration only."),
				QObject::tr("%1 transporter pads have no transporter station in their room. Decoration only.")));
	if(units)
		Skip(Counted(units, QObject::tr("1 surgery unit has no medic station in its room. Decoration only."),
				QObject::tr("%1 surgery units have no medic station in their room. Decoration only.")));
	if(!made.value(DETAILTYPE_Helm))
		Log(QString(LogWarning) + QObject::tr(": No helm station in an enterable room."));
}

int Converter::StationRoom(const Detail& d, const char* name, P2& at)
{
	const Vec3 loc = d.Loc();
	at = P2(loc.x, loc.y);
	int room = RoomAt(d.deck, at, 0.05);
	if(!Walkable(room))
	{
		Skip(QObject::tr("The %1 %2 is not in an enterable room. Left out.").arg(name).arg(Where(d)));
		return -1;
	}
	const RoomData& rd = m_Rooms[room];
	if(!Contains(rd.inner, at))
	{
		at = at + (rd.center - at).Unit();
		if(!Contains(rd.inner, at))
		{
			Skip(QObject::tr("The %1 %2 is in a wall of %3. Left out.").arg(name).arg(Where(d)).arg(rd.name));
			return -1;
		}
	}
	return room;
}

void Converter::StationPads(AuScPart* part, const Detail& d, int room, double z, QSet<int>& padsUsed)
{
	const RoomData& rd = m_Rooms[room];
	AuPointArray pads;
	for(size_t k = 0; k < m_Ship.details.size(); k++)
	{
		const Detail& p = m_Ship.details[k];
		const Vec3 pl = p.Loc();
		if(p.type == DETAILTYPE_TransporterPad && p.deck == d.deck && !padsUsed.contains((int)k)
				&& RoomAt(p.deck, P2(pl.x, pl.y), 0.05) == room
				&& Contains(rd.inner, P2(pl.x, pl.y)))
		{
			pads.append(At(pl.x, pl.y, z));
			padsUsed.insert((int)k);
		}
	}
	if(pads.isEmpty())
		Skip(QObject::tr("The transporter station %1 has no transporter pad in its room.").arg(Where(d)));
	else
		part->SetPadLocs(pads);
}

void Converter::NoteStation(const Detail& d, quint16 id, const RoomData& rd, const char* what, const AuPoint& at)
{
	ConvertInfo::StationInfo si;
	si.detailType = d.type;
	si.detailId = d.id;
	si.part = id;
	si.room = rd.name;
	si.what = what;
	si.at = at;
	m_Info.stations.append(si);
}

void Converter::GiveBayVolume(quint16 part)
{
	((AuScDesign&)m_Design).SetBayVolume(part, 1);
}

void Converter::BuildBerths()
{
	bool captain = false;
	QMap<QString, int> made;
	for(size_t i = 0; i < m_Ship.details.size(); i++)
	{
		const Detail& d = m_Ship.details[i];
		int bunks = DetailType::Bunks(d.type);
		TriList tris;
		if(bunks <= 0 || !RenderFitting(tris, d) || tris.empty())
			continue;
		Vec3 lo(1e30, 1e30, 1e30), hi(-1e30, -1e30, -1e30);
		for(size_t t = 0; t < tris.size(); t++)
			for(int k = 0; k < 3; k++)
			{
				const Vec3& p = tris[t].v[k].pos;
				lo = Vec3(MIN(lo.x, p.x), MIN(lo.y, p.y), MIN(lo.z, p.z));
				hi = Vec3(MAX(p.x, hi.x), MAX(p.y, hi.y), MAX(p.z, hi.z));
			}
		const P2 mid((lo.x + hi.x) / 2, (lo.y + hi.y) / 2);
		int room = RoomAt(d.deck, mid, 0.05);
		if(!Walkable(room) || !Contains(m_Rooms[room].inner, mid))
		{
			Skip(QObject::tr("The berth %1 is not in an enterable room. Decoration only.").arg(Where(d)));
			continue;
		}
		const RoomData& rd = m_Rooms[room];
		float turn = (float)((double)DetailType::Rotation(d.type) - PI / 2);
		double z = rd.floorZ + VoidFloor;
		const P2 along(qCos(turn + PI / 2), qSin(turn + PI / 2));
		for(int b = 0; b < bunks; b++)
		{
			const P2 at = mid + along * (0.5 * b);
			AuScPart* part;
			QString what;
			if(rd.type == ROOMTYPE_OfficerCabin && !captain)
			{
				part = new AuScBerthCapt;
				what = "captain's berth";
				captain = true;
			}
			else if(rd.type == ROOMTYPE_OfficerCabin)
			{
				part = new AuScBerthOfficer;
				what = "officer berth";
			}
			else if(rd.type == ROOMTYPE_Barracks)
			{
				part = new AuScBerthTroop;
				what = "troop berth";
			}
			else if(rd.type == ROOMTYPE_Stateroom)
			{
				part = new AuScBerthPassenger;
				what = "passenger berth";
			}
			else
			{
				part = new AuScBerthCrew;
				what = "crew berth";
			}
			AuScIcon* icon = dynamic_cast<AuScIcon*>(part);
			icon->MakeIcon(At(at, z), turn, AuMatrix4x4());
			part->SetGroupName(rd.name);
			quint16 id = Add(*part, QString("%1 %2").arg(what).arg(Where(d)));
			delete part;
			if(!id)
				continue;
			made[what]++;
			ConvertInfo::StationInfo si;
			si.detailType = d.type;
			si.detailId = d.id;
			si.part = id;
			si.room = rd.name;
			si.what = what;
			si.at = At(at, z);
			m_Info.berths.append(si);
		}
	}
	QStringList list;
	for(QMap<QString, int>::const_iterator mi = made.constBegin(); mi != made.constEnd(); mi++)
		list.append(QString("%1 x %2").arg(mi.value()).arg(mi.key()));
	Log(QObject::tr("Berths: %1.").arg(list.isEmpty() ? QObject::tr("none") : list.join(", ")));
}

void Converter::ReportTurrets()
{
	int wall = 0, flat = 0;
	for(size_t i = 0; i < m_Ship.details.size(); i++)
	{
		int t = m_Ship.details[i].type;
		if(DetailType::IsWallTurret(t))
			wall++;
		else if(DetailType::IsTurret(t))
			flat++;
	}
	if(wall + flat)
		Note(QObject::tr("Turrets are decoration only. Wall %1, top or bottom %2.").arg(wall).arg(flat));
}

}
