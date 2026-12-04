// Copyright (c) 2026 OpenShores

#include "oldbuildingconverter.h"

#include "dbcommodity.h"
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
	COMMODITYID				module;
	const char*				moduleName;
	const char*				system;
};

const StationKind Stations[] =
{
	{ DETAILTYPE_NavigatorStation, AuScPart::Part_ConsoleNavigator, "telescope station", CID_Invalid, 0, 0 },
	{ DETAILTYPE_SensorStation, AuScPart::Part_ConsoleSensor, "radar station", CID_SensorModule, "sensor", "a radar" },
	{ DETAILTYPE_ShieldStation, AuScPart::Part_ConsoleShield, "shield station", CID_EnergyShieldModule, "energy shield", "shields" },
	{ DETAILTYPE_FireControlStation, AuScPart::Part_ConsoleFireControl, "fire control station", CID_BallisticWeaponBayModule,
			"ballistic weapon bay", "a weapon bay" },
	{ DETAILTYPE_TransporterStation, AuScPart::Part_ConsoleTransporter, "transporter station", CID_PersonnelTransporterModule,
			"personnel transporter", "a transporter" },
	{ DETAILTYPE_MedicStation, AuScPart::Part_ConsoleMedic, "doctor's station", CID_SurgeryMedicalModule, "surgery", "a surgery" },
	{ DETAILTYPE_TroopStation, AuScPart::Part_TroopPost, "troop station", CID_Invalid, 0, "a guard post" },
};

}

void BuildingConverter::BuildStations()
{
	QMap<int, int> made;
	QStringList names, modules;
	QSet<int> padsUsed, surgeryUsed;
	for(size_t k = 0; k < sizeof(Stations) / sizeof(Stations[0]); k++)
	{
		const StationKind& kind = Stations[k];
		qint8 rule = !m_HasIndustry ? 0 : kind.detailType == DETAILTYPE_SensorStation ? m_Industry.Sensor()
				: kind.detailType == DETAILTYPE_ShieldStation ? m_Industry.Shield()
				: kind.detailType == DETAILTYPE_FireControlStation ? m_Industry.WeaponBay()
				: kind.detailType == DETAILTYPE_TransporterStation ? m_Industry.Transporter()
				: kind.detailType == DETAILTYPE_MedicStation ? m_Industry.Surgery()
				: kind.detailType == DETAILTYPE_TroopStation ? m_Industry.GuardPost() : 0;
		int refused = 0;
		for(size_t i = 0; i < m_Ship.details.size(); i++)
		{
			const Detail& d = m_Ship.details[i];
			if(d.type != kind.detailType)
				continue;
			if(!Allowed(rule))
			{
				refused++;
				continue;
			}
			P2 at;
			int room = StationRoom(d, kind.name, at);
			if(room < 0)
				continue;
			const RoomData& rd = m_Rooms[room];
			if(made[d.type] >= 10)
			{
				Skip(QObject::tr("The %1 %2 is one too many. The game allows ten.").arg(kind.name).arg(Where(d)));
				continue;
			}
			if(d.type == DETAILTYPE_TransporterStation && !m_SensorStations)
			{
				Skip(QObject::tr("The transporter station %1 has no radar station. Left out.").arg(Where(d)));
				continue;
			}
			double z = rd.floorZ + VoidFloor;
			AuScPart* part = AuScPart::Create(kind.part);
			AuScIcon* icon = dynamic_cast<AuScIcon*>(part);
			if(!icon)
			{
				delete part;
				continue;
			}
			icon->MakeIcon(At(at, z), 0.f, AuMatrix4x4());

			if(d.type == DETAILTYPE_TransporterStation)
				StationPads(part, d, room, z, padsUsed);
			if(d.type == DETAILTYPE_MedicStation)
			{
				bool found = false;
				for(size_t s = 0; s < m_Ship.details.size() && !found; s++)
				{
					const Detail& unit = m_Ship.details[s];
					const Vec3 sl = unit.Loc();
					if(unit.type == DETAILTYPE_SurgeryUnit && unit.deck == d.deck && !surgeryUsed.contains((int)s)
							&& RoomAt(unit.deck, P2(sl.x, sl.y), 0.05) == room && Contains(rd.inner, P2(sl.x, sl.y)))
					{
						AuScConsoleMedic* medic = dynamic_cast<AuScConsoleMedic*>(part);
						if(medic)
							medic->SetPatient(AuScPart::Patient_Prone, At(sl.x, sl.y, z), At(sl.x, sl.y + 1.0, z));
						surgeryUsed.insert((int)s);
						found = true;
					}
				}
				if(!found)
					Skip(QObject::tr("The doctor's station %1 has no surgery unit in its room.").arg(Where(d)));
			}
			if(kind.module != CID_Invalid)
			{
				part->SetModule(kind.module);
				QString line = QObject::tr("%1 (%2)").arg(kind.name).arg(kind.moduleName);
				if(!modules.contains(line))
					modules.append(line);
			}
			part->SetGroupName(rd.name);
			quint16 id = Add(*part, QString("%1 %2").arg(kind.name).arg(Where(d)));
			delete part;
			if(!id)
				continue;
			made[d.type]++;
			if(d.type == DETAILTYPE_SensorStation)
				m_SensorStations++;
			if(d.type == DETAILTYPE_FireControlStation)
				GiveBayVolume(id);
			NoteStation(d, id, rd, kind.name, At(at, z));
		}
		if(refused)
			Skip(QObject::tr("%1 x %2 left out. A %3 building cannot have %4.").arg(refused).arg(kind.name)
					.arg(m_BdInfo.industryName).arg(kind.system));
		if(made.value(kind.detailType))
			names.append(QString("%1 x %2").arg(made.value(kind.detailType)).arg(kind.name));
	}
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
		Skip(Counted(units, QObject::tr("1 surgery unit has no doctor's station in its room. Decoration only."),
				QObject::tr("%1 surgery units have no doctor's station in their room. Decoration only.")));
}

}
