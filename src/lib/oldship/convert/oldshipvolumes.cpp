// Copyright (c) 2026 OpenShores

#include "oldshipconverter.h"

#include "audef.h"
#include "dbcommodity.h"
#include "oldshipedit.h"
#include <cmath>

namespace OldShip
{

namespace
{

const double FtlShare = 0.25;
const double EngineShares[3] = { 0.40, 0.30, 0.30 };
const QLatin1String VolumeBayKey("volume bay ");
const QLatin1String VolumeFtlKey("volume ftl ");

double RoomVolume(const Room& r)
{
	double twice = 0;
	for(size_t k = 0; k < r.points.size(); k++)
	{
		const GridPoint& a = r.points[k];
		const GridPoint& b = r.points[(k + 1) % r.points.size()];
		twice += (double)a.x * b.y - (double)b.x * a.y;
	}
	return fabs(twice) / 2 * GridUnit * GridUnit * DeckHeight / CubicFeetPerCubicMeter();
}

double RoomsVolume(const Design& ship, int roomType)
{
	double cubicMeters = 0;
	for(size_t i = 0; i < ship.rooms.size(); i++)
		if(ship.rooms[i].type == roomType)
			cubicMeters += RoomVolume(ship.rooms[i]);
	return cubicMeters;
}

const Detail* DetailOf(const Design& ship, int id, int type)
{
	for(size_t i = 0; i < ship.details.size(); i++)
		if(ship.details[i].id == id && ship.details[i].type == type)
			return &ship.details[i];
	return 0;
}

quint16 StationPart(const ConvertInfo& info, int detailType, int detailId)
{
	for(int i = 0; i < info.stations.size(); i++)
		if(info.stations[i].detailType == detailType && info.stations[i].detailId == detailId)
			return info.stations[i].part;
	return 0;
}

struct Share
{
	QString	setting;
	double	want;
	quint32	least;
	QString	how;
};

}

int BayNumberAt(const Design& ship, const Detail& d)
{
	for(size_t i = 0; i < ship.rooms.size(); i++)
	{
		const Room& r = ship.rooms[i];
		if(r.deck == d.deck && r.type == ROOMTYPE_WeaponBay && PointInOutline(r.points, d.x, d.y, true))
			return r.style;
	}
	return -1;
}
QVector<AuPoint> OutlineOnFloor(const Room& room)
{
	QVector<AuPoint> outline;
	for(size_t k = 0; k < room.points.size(); k++)
		outline.append(AuPoint(room.points[k].x * GridUnit, room.points[k].y * GridUnit, room.deck * DeckHeight));
	return outline;
}

quint32 LeastVolume(const QString& setting, const ConvertInfo& info)
{
	if(setting == QString("volume maneuver drive") || setting == QString("volume power plant")
			|| setting == QString("volume capacitor") || setting == QString("volume fuel"))
		return 1;
	if(setting == QString("volume life support"))
		return (quint32)MAX(info.berths.size() * 3 / 2 + 1, 1);
	if(setting.startsWith(VolumeBayKey))
		return 1;
	if(setting == QString("volume sensors"))
	{
		for(int i = 0; i < info.stations.size(); i++)
			if(info.stations[i].detailType == DETAILTYPE_FireControlStation)
				return 1;
	}
	return 0;
}

bool SetVolume(AuScDesign& design, const ConvertInfo& info, const QString& setting, quint32 volume)
{
	if(setting == QString("volume capacitor"))
		design.SetCapacitorVolume(volume);
	else if(setting == QString("volume fuel"))
		design.SetFuelVolume(volume);
	else if(setting == QString("volume hold"))
		design.SetHoldVolume(volume);
	else if(setting == QString("volume life support"))
		design.SetLifeSupportVolume(volume);
	else if(setting == QString("volume maneuver drive"))
		design.SetManeuverDriveVolume(volume);
	else if(setting == QString("volume power plant"))
		design.SetPowerPlantVolume(volume);
	else if(setting == QString("volume sensors"))
		design.SetSensorVolume(volume);
	else if(setting == QString("volume shields"))
		design.SetShieldVolume(volume);
	else if(setting == QString("volume armor"))
		design.SetArmorVolume(volume);
	else if(setting == QString("volume cryo berths"))
		design.SetCryoBerthVolume(volume);
	else if(setting == QString("volume framework"))
		design.SetSkeletonVolume(volume);
	else if(setting.startsWith(VolumeBayKey))
	{
		quint16 part = StationPart(info, DETAILTYPE_FireControlStation, setting.mid(VolumeBayKey.size()).toInt());
		if(!part)
			return false;
		design.SetBayVolume(part, volume);
	}
	else if(setting.startsWith(VolumeFtlKey))
	{
		quint16 part = StationPart(info, DETAILTYPE_EngineerStation, setting.mid(VolumeFtlKey.size()).toInt());
		if(!part)
			return false;
		design.SetFTLDriveVolume(part, volume);
	}
	else
		return false;
	return true;
}

QString VolumeTitle(const QString& setting, const ConvertInfo& info)
{
	if(setting.startsWith(VolumeBayKey) || setting.startsWith(VolumeFtlKey))
	{
		bool bay = setting.startsWith(VolumeBayKey);
		int id = setting.mid(bay ? VolumeBayKey.size() : VolumeFtlKey.size()).toInt();
		QString room;
		for(int i = 0; i < info.stations.size(); i++)
			if(info.stations[i].detailId == id
					&& info.stations[i].detailType == (bay ? DETAILTYPE_FireControlStation : DETAILTYPE_EngineerStation))
				room = info.stations[i].room;
		return bay ? QObject::tr("Weapon Bay of the Fire Control Station in %1").arg(room)
				: QObject::tr("FTL Drive of the Engineer Station in %1").arg(room);
	}
	if(setting == QString("volume capacitor")) return QString("Capacitor");
	if(setting == QString("volume fuel")) return QString("Fuel");
	if(setting == QString("volume hold")) return QString("Hold");
	if(setting == QString("volume life support")) return QString("Life Support");
	if(setting == QString("volume maneuver drive")) return QString("Maneuver Drive");
	if(setting == QString("volume power plant")) return QString("Power Plant");
	if(setting == QString("volume sensors")) return QString("Sensors");
	if(setting == QString("volume shields")) return QString("Shields");
	if(setting == QString("volume armor")) return QString("Armor");
	if(setting == QString("volume cryo berths")) return QString("Cryo Berths");
	if(setting == QString("volume framework")) return QString("Framework");
	return setting;
}

void SuggestVolumes(const Design& ship, AuScDesign& design, ConvertInfo& info, QStringList& log)
{
	VolumeSuggestion& s = info.suggestion;
	s = VolumeSuggestion();
	quint32 hull = design.HullVolume();
	if(!hull)
		return;
	s.made = true;
	s.hullVolume = hull;
	s.kept = design.ArmorVolume() + design.CryoBerthVolume();

	bool sensorStation = false, shieldStation = false;
	int engineer = 0;
	QList<int> fireControl;
	for(int i = 0; i < info.stations.size(); i++)
	{
		const ConvertInfo::StationInfo& st = info.stations[i];
		sensorStation = sensorStation || st.detailType == DETAILTYPE_SensorStation;
		shieldStation = shieldStation || st.detailType == DETAILTYPE_ShieldStation;
		if(st.detailType == DETAILTYPE_EngineerStation && !engineer)
			engineer = st.detailId;
		if(st.detailType == DETAILTYPE_FireControlStation)
			fireControl.append(st.detailId);
	}

	QList<Share> shares;
	const COMMODITYID ftlModule = (COMMODITYID)ship.modules[1];
	bool starship = ftlModule != CID_Invalid && ScModuleSystem(ftlModule) == SYS_FTLDrive;
	double engine = RoomsVolume(ship, ROOMTYPE_EngineRoom), sensorRooms = RoomsVolume(ship, ROOMTYPE_SensorRoom),
			shieldRooms = RoomsVolume(ship, ROOMTYPE_ShieldRoom);
	double engineLeft = engine * (starship && engineer ? 1.0 - FtlShare : 1.0);
	QString ofEngine = QObject::tr("%1% of the engine rooms (%2 cubic meters)");
	{
		const Share share = { QString("volume maneuver drive"), engineLeft * EngineShares[0], 0,
				ofEngine.arg(engineLeft / MAX(.000000001, engine) * EngineShares[0] * 100, 0, 'f', 0).arg(engine, 0, 'f', 0) };
		shares.append(share);
	}
	{
		const Share share = { QString("volume power plant"), engineLeft * EngineShares[1], 0,
				ofEngine.arg(engineLeft / MAX(.000000001, engine) * EngineShares[1] * 100, 0, 'f', 0).arg(engine, 0, 'f', 0) };
		shares.append(share);
	}
	{
		const Share share = { QString("volume capacitor"), engineLeft * EngineShares[2], 0,
				ofEngine.arg(engineLeft / MAX(.000000001, engine) * EngineShares[2] * 100, 0, 'f', 0).arg(engine, 0, 'f', 0) };
		shares.append(share);
	}
	{
		const Share share = { QString("volume fuel"), RoomsVolume(ship, ROOMTYPE_FuelCell), 0,
				QObject::tr("the fuel cells' floor times a deck's height") };
		shares.append(share);
	}
	{
		const Share share = { QString("volume life support"), 0.0, 0,
				Counted(info.berths.size(), QObject::tr("what 1 berth needs"), QObject::tr("what %1 berths need")) };
		shares.append(share);
	}
	{
		const Share share = { QString("volume sensors"), sensorStation ? sensorRooms : 0.0, 0, sensorStation
				? QObject::tr("the sensor rooms' floor times a deck's height")
				: sensorRooms > 0 ? QObject::tr("no sensor station for the sensor rooms") : QObject::tr("none") };
		shares.append(share);
	}
	{
		const Share share = { QString("volume shields"), shieldStation ? shieldRooms : 0.0, 0, shieldStation
				? QObject::tr("the shield rooms' floor times a deck's height")
				: shieldRooms > 0 ? QObject::tr("no shield station for the shield rooms") : QObject::tr("none") };
		shares.append(share);
	}
	{
		const Share share = { QString("volume hold"), RoomsVolume(ship, ROOMTYPE_Hold), 0,
				QObject::tr("the holds' floor times a deck's height") };
		shares.append(share);
	}

	double bayRooms = 0;
	for(size_t i = 0; i < ship.rooms.size(); i++)
		if(ship.rooms[i].type == ROOMTYPE_WeaponBay)
			bayRooms += RoomVolume(ship.rooms[i]);
	if(!fireControl.isEmpty())
	{
		QMap<int, double> unitsOf;
		for(size_t i = 0; i < ship.rooms.size(); i++)
			if(ship.rooms[i].type == ROOMTYPE_WeaponBay)
				unitsOf[ship.rooms[i].style] += RoomVolume(ship.rooms[i]);
		QMap<int, QList<int> > stationsOf;
		for(int i = 0; i < fireControl.size(); i++)
		{
			const Detail* d = DetailOf(ship, fireControl[i], DETAILTYPE_FireControlStation);
			stationsOf[d ? BayNumberAt(ship, *d) : -1].append(fireControl[i]);
		}
		QMap<int, double> units;
		double loose = 0;
		for(QMap<int, double>::const_iterator ui = unitsOf.constBegin(); ui != unitsOf.constEnd(); ui++)
		{
			const QList<int> theirs = ui.key() < 0 ? QList<int>() : stationsOf.value(ui.key());
			if(theirs.isEmpty())
				loose += ui.value();
			for(int k = 0; k < theirs.size(); k++)
				units[theirs[k]] += (double)ui.value() / theirs.size();
		}
		if(loose > 0)
		{
			QList<int> takers;
			for(int i = 0; i < fireControl.size(); i++)
				if(!units.contains(fireControl[i]))
					takers.append(fireControl[i]);
			if(takers.isEmpty())
				takers = fireControl;
			for(int k = 0; k < takers.size(); k++)
				units[takers[k]] += loose / takers.size();
		}
		for(int i = 0; i < fireControl.size(); i++)
		{
			double has = units.value(fireControl[i]);
			const Share share = { QString(VolumeBayKey) + QString::number(fireControl[i]), has, 0,
					QObject::tr("%1 cubic meters of weapon bay rooms").arg(has, 0, 'f', 0) };
			shares.append(share);
		}
	}
	else if(bayRooms > 0)
		s.lines.append(QObject::tr("No weapon systems. The design has no fire control station."));

	for(int i = 0; i < shares.size(); i++)
	{
		shares[i].least = LeastVolume(shares[i].setting, info);
		shares[i].want = MAX((double)shares[i].least, shares[i].want);
	}
	double room = hull > s.kept ? (double)(hull - s.kept) : 0.0;

	if(starship && engineer && StationPart(info, DETAILTYPE_EngineerStation, engineer))
	{
		quint16 part = StationPart(info, DETAILTYPE_EngineerStation, engineer);
		const COMMODITYID module = ftlModule;
		quint32 driveLeast = (quint32)ceil(design.FTLDriveUnitsToEngage() / CubicFeetPerCubicMeter()) + 1;
		quint32 capacitorBefore = design.CapacitorVolume();
		quint32 capacitorLeast = 1;
		bool engages = false;
		while(capacitorLeast <= hull && !engages)
		{
			design.SetCapacitorVolume(capacitorLeast);
			engages = design.MaxCapacitorFTLSetting(module, design.MinQ(), design.MinQ()) >= 0;
			if(!engages)
				capacitorLeast += MAX(capacitorLeast / 64, (quint32)1);
		}
		design.SetCapacitorVolume(capacitorBefore);
		double least = driveLeast;
		for(int i = 0; i < shares.size(); i++)
			least += shares[i].setting == QString("volume capacitor") ? MAX(capacitorLeast, shares[i].least) : shares[i].least;
		if(engages && least <= room)
		{
			for(int i = 0; i < shares.size(); i++)
				if(shares[i].setting == QString("volume capacitor"))
				{
					shares[i].least = MAX(capacitorLeast, shares[i].least);
					shares[i].want = MAX((double)shares[i].least, shares[i].want);
					shares[i].how += QObject::tr(", at least enough to engage the FTL drive");
				}
			s.lines.append(QObject::tr("This hull of %1 cubic meters needs %2 cubic meters of FTL drive and %3 of capacitor at "
					"quality %4.").arg(hull).arg(driveLeast).arg(capacitorLeast).arg(design.MinQ()));
			const Share share = { QString(VolumeFtlKey) + QString::number(engineer),
					MAX((double)driveLeast, engine * FtlShare), driveLeast,
					QObject::tr("%1% of the engine rooms, at least enough to engage").arg(FtlShare * 100, 0, 'f', 0) };
			shares.append(share);
			s.ftlDetail = engineer;
			s.ftlModule = (int)module;
			AuScParts::iterator pi = design.Parts().find(part);
			if(pi != design.Parts().end())
				(*pi)->SetModule(module);
			design.SetStructure(SC_Starship);
		}
		else
			s.lines.append(QObject::tr("No FTL drive. This hull of %1 cubic meters needs %2 cubic meters of FTL drive and %3 of "
					"capacitor, which do not fit. The design is a Spaceship.").arg(hull).arg(driveLeast).arg(capacitorLeast));
	}
	else if(starship)
		s.lines.append(QObject::tr("No FTL drive. A Starship needs an engineer station. The design is a Spaceship."));

	double want = 0, least = 0;
	for(int i = 0; i < shares.size(); i++)
	{
		want += shares[i].want;
		least += shares[i].least;
	}
	QVector<quint32> given(shares.size());
	quint32 sum = 0;
	for(int i = 0; i < shares.size(); i++)
	{
		given[i] = MAX((quint32)floor(shares[i].want + 0.5), shares[i].least);
		sum += given[i];
	}
	if(sum > room)
	{
		s.scaled = true;
		double f = want > least && room > least ? (room - least) / (want - least) : 0.0;
		sum = 0;
		for(int i = 0; i < shares.size(); i++)
		{
			given[i] = shares[i].least + (quint32)floor((shares[i].want - shares[i].least) * MIN(1.0, f));
			sum += given[i];
		}
	}
	s.framework = room > sum ? (quint32)room - sum : 0;
	for(int i = 0; i < shares.size(); i++)
	{
		s.volumes.insert(shares[i].setting, given[i]);
		s.least.insert(shares[i].setting, shares[i].least);
		SetVolume(design, info, shares[i].setting, given[i]);
		s.lines.append(QObject::tr("%1: %2 cubic meters (%3)").arg(VolumeTitle(shares[i].setting, info)).arg(given[i])
				.arg(shares[i].how));
	}
	design.SetSkeletonVolume(s.framework);
	s.lines.append(QObject::tr("Framework: %1 cubic meters, the rest of the hull's %2%3").arg(s.framework).arg(hull)
			.arg(s.kept ? QObject::tr(" after %1 for armor and cryo berths").arg(s.kept) : QString()));

	for(int i = 0; i < s.lines.size(); i++)
		log.append("  " + s.lines[i]);
	if(sum > room)
		log.append(QString(LogWarning) + QObject::tr(": The hull is too small for the required systems. They need %1 cubic meters "
				"and the hull has %2.").arg(sum).arg((quint32)room));
	if(s.ftlDetail)
		log.append(QObject::tr("The design is a Starship. Its engineer station has the FTL drive."));
}

}
