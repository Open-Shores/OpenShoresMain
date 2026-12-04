// Copyright (c) 2026 OpenShores

#include "oldshipconverter.h"
#include "oldreporthtml.h"

#include "auscreport.h"
#include "oldshipedit.h"
#include <QMap>
#include <QProgressDialog>
#include <QSet>
#include <cmath>

namespace OldShip
{

const double SquareFeetInSquareMeter = 10.7639104;

static int DeckOfDetail(const Design& ship, int detailId, int detailType)
{
	for(size_t i = 0; i < ship.details.size(); i++)
		if(ship.details[i].id == detailId && ship.details[i].type == detailType)
			return ship.details[i].deck;
	return 0;
}

static double RoomArea(const Design& ship, int roomType, int& count)
{
	double area = 0;
	count = 0;
	for(size_t i = 0; i < ship.rooms.size(); i++)
	{
		const Room& r = ship.rooms[i];
		if(r.type != roomType)
			continue;
		long twice = 0;
		for(size_t k = 0; k < r.points.size(); k++)
			twice += (long)r.points[k].x * r.points[(k + 1) % r.points.size()].y
					- (long)r.points[(k + 1) % r.points.size()].x * r.points[k].y;
		area += fabs((double)twice) / 2 * GridUnit * GridUnit / SquareFeetInSquareMeter;
		count++;
	}
	return area;
}

QStringList RoomsNobodyReaches(const Design& ship, const ConvertInfo& info, bool& noWayIn)
{
	QMap<QString, QSet<QString> > links;
	QSet<QString> reached, frontier;
	for(int i = 0; i < info.doors.size(); i++)
	{
		const ConvertInfo::DoorInfo& d = info.doors[i];
		if(d.roomA.isEmpty() || d.roomB.isEmpty())
			frontier.insert(d.roomA.isEmpty() ? d.roomB : d.roomA);
		else
		{
			links[d.roomA].insert(d.roomB);
			links[d.roomB].insert(d.roomA);
		}
	}
	for(int i = 0; i < info.stations.size(); i++)
		if(info.stations[i].detailType == DETAILTYPE_TransporterStation)
			frontier.insert(info.stations[i].room);
	for(int i = 0; i < info.stairs.size(); i++)
		if(!info.stairs[i].roomHigh.isEmpty())
		{
			links[info.stairs[i].roomLow].insert(info.stairs[i].roomHigh);
			links[info.stairs[i].roomHigh].insert(info.stairs[i].roomLow);
		}
	for(int i = 0; i < info.rooms.size(); i++)
	{
		const ConvertInfo::RoomInfo& r = info.rooms[i];
		if(!r.openBelow)
			continue;
		double gx = (r.center.x + info.offset.x) / GridUnit, gy = (r.center.y + info.offset.y) / GridUnit;
		for(int k = 0; k < info.rooms.size(); k++)
		{
			const ConvertInfo::RoomInfo& under = info.rooms[k];
			if(under.deck == r.deck - 1 && under.room >= 0 && under.room < (int)ship.rooms.size()
					&& PointInOutline(ship.rooms[under.room].points, gx, gy, true))
			{
				links[r.name].insert(under.name);
				links[under.name].insert(r.name);
			}
		}
	}
	noWayIn = frontier.isEmpty();
	while(!frontier.isEmpty())
	{
		QString room = *frontier.begin();
		frontier.remove(room);
		if(reached.contains(room))
			continue;
		reached.insert(room);
		foreach(const QString& next, links.value(room))
			if(!reached.contains(next))
				frontier.insert(next);
	}
	QStringList unreached;
	for(int i = 0; i < info.rooms.size(); i++)
		if(info.rooms[i].walkable && !reached.contains(info.rooms[i].name))
			unreached.append(QString("%1 (deck %2)").arg(info.rooms[i].name).arg(info.rooms[i].deck));
	return unreached;
}

bool AnalyzeConverted(AuScDesign& design, AuScReport& report, QStringList& msgs, quint32 hullVolume)
{
	QProgressDialog progress;
	progress.setMinimumDuration(1000000);
	bool ok = design.FinalizeDesign(msgs, progress);
	progress.reset();
	if(hullVolume)
		design.SetHullVolume(hullVolume);
	design.ReportDesign(report);
	return ok;
}

static QString BerthRooms(const ConvertInfo& info, const char* what)
{
	QStringList rooms;
	for(int i = 0; i < info.berths.size(); i++)
		if(info.berths[i].what == QString(what) && !rooms.contains(info.berths[i].room))
			rooms.append(info.berths[i].room);
	return rooms.isEmpty() ? QString() : QObject::tr(", in %1").arg(rooms.join(", "));
}

static QString Linked(const QList<Problem>* problems, Problem::KIND kind, const QString& line, const QString& shown, bool red)
{
	const char* rgb = red ? "255, 32, 32" : "255, 255, 32";
	return QString("<span style=\"color: rgb(%1);\">%2</span><br>").arg(QString(rgb))
			.arg(ProblemLink(FindProblem(problems, kind, line), shown, rgb));
}

QString ReportHtml(const Design& ship, const ConvertInfo& info, const QStringList& log, bool converted, const AuScReport* game,
		const QStringList& gameMsgs, bool stale, const QList<Problem>* problems)
{
	QString name = QString::fromUtf8(ship.name.c_str()).trimmed();
	if(game && !game->DesignName().trimmed().isEmpty())
		name = game->DesignName();
	if(name.isEmpty())
		name = QObject::tr("Noname");
	const DesignCounts counts = Count(ship);

	QStringList errors, warnings, notDone, notes;
	for(int i = 0; i < gameMsgs.size(); i++)
	{
		QString line = Plain(gameMsgs[i]);
		if(line.startsWith("Error"))
			errors.append(line.mid(line.indexOf(':') + 1).trimmed());
		else if(line.startsWith("Warning"))
			warnings.append(line.mid(line.indexOf(':') + 1).trimmed());
	}
	for(int i = 0; i < log.size(); i++)
	{
		if(log[i].startsWith(LogWarning) || log[i].startsWith(LogFailed) || log[i].startsWith(LogTooBig))
			errors.append(log[i]);
		else if(log[i].startsWith(LogNotDone))
			notDone.append(log[i].mid(LogNotDone.size()));
		else if(log[i].startsWith(LogNote) && !info.stairsShut.contains(log[i].mid(LogNote.size())))
			notes.append(log[i].mid(LogNote.size()));
	}
	bool noWayIn = false;
	const QStringList unreached = converted || !info.rooms.isEmpty() ? RoomsNobodyReaches(ship, info, noWayIn) : QStringList();

	QString html("<html>");
	html += QString("<b>%1</b><br>").arg(name.toHtmlEscaped());
	if(ship.rooms.empty())
	{
		html += Line(QString("No rooms yet. Pick a room button and paint cells on the grid."));
		return html + "</html>";
	}
	if(!converted)
		html += QString("<b>%1</b><br>").arg(Red(QObject::tr("INVALID DESIGN")));
	else if(game)
		html += QString("<b>%1%2</b><br>").arg(game->Streamline() != SLINE_None ? QObject::tr("STREAMLINED ") : QString())
				.arg(SpacecraftStructureName(game->Structure()).toUpper().toHtmlEscaped());
	QString head;
	if(game)
		head += Line(QObject::tr("Quality %1").arg(game->Quality()));
	if(stale)
		head += Yellow(QObject::tr("The design has changed since this report was made."));
	if(!converted)
		head += Red(QObject::tr("The design cannot be made into a blueprint."));
	if(game && errors.isEmpty())
		head += Line(QObject::tr("The game will finalize the blueprint of this design."));
	html += Sub(head);

	html += Section("HULL");
	QString hull;
	for(int i = 0; i < errors.size(); i++)
		hull += Red(errors[i]);
	if(noWayIn && converted)
		hull += Red(QObject::tr("Hull Opening or Transporter Needed. The ship has no entrance."));
	if(!unreached.isEmpty() && !noWayIn)
	{
		QStringList rooms;
		for(int i = 0; i < unreached.size(); i++)
			rooms.append(ProblemLink(FindProblem(problems, Problem::RoomUnreached, unreached[i]), unreached[i], "255, 32, 32"));
		hull += QString("<span style=\"color: rgb(255, 32, 32);\">%1%2</span><br>")
				.arg(Counted(unreached.size(), QObject::tr("1 room cannot be reached: "), QObject::tr("%1 rooms cannot be reached: ")).toHtmlEscaped())
				.arg(rooms.join(", "));
	}
	if(problems)
		for(int i = 0; i < problems->size(); i++)
			if((*problems)[i].kind == Problem::InUnreachedRoom)
				hull += Linked(problems, Problem::InUnreachedRoom, (*problems)[i].line, (*problems)[i].line, false);
	for(int i = 0; i < warnings.size(); i++)
		hull += Yellow(warnings[i]);
	for(int i = 0; i < info.stairsShut.size(); i++)
		hull += Linked(problems, Problem::StairsShut, info.stairsShut[i], info.stairsShut[i], false);
	hull += Line(QObject::tr("%1 Rooms on %2 Decks (%3 to %4)").arg(counts.rooms).arg(counts.decks).arg(ship.minDeck).arg(ship.maxDeck));
	hull += Line(ship.armor ? QObject::tr("Old Design Armor Level %1, Sets the Hull Look").arg(ship.armor)
			: QObject::tr("Old Design Unarmored, Sets the Hull Look"));
	if(game)
	{
		hull += Line(QObject::tr("Armor Level %1, %2 of Armor").arg(game->ArmorLevel(), 0, 'f', 1).arg(Cubic(game->ArmorVolume())));
		hull += Line(QObject::tr("%1 Volume").arg(Cubic(game->HullVolume())));
		AuPoint lo, hi;
		game->Extents(lo, hi);
		QString size;
		bool mustSpace = game->MustBeBuiltInSpace();
		size += Line(QObject::tr("%L1m Length").arg((hi.y - lo.y) / FeetInMeter, 0, 'f', 1));
		size += Line(QObject::tr("%L1m Width").arg((hi.x - lo.x) / FeetInMeter, 0, 'f', 1));
		size += Line(QObject::tr("%L1m Height, %2 Decks").arg((hi.z - lo.z) / FeetInMeter, 0, 'f', 1).arg(counts.decks));
		if(mustSpace)
			size += QString("<b>%1</b><br>").arg(QObject::tr("Must Be Built in Space"));
		hull += Sub(size);
		hull += Line(QObject::tr("%L1kg Mass").arg((double)game->MassKg(), 0, 'f', 0));
	}
	html += Sub(hull);

	html += Section("ENGINEERING");
	QString eng;
	int drives = CountDetails(ship, DETAILTYPE_ManeuverDrive, DETAILTYPE_ManeuverDrive),
			plants = CountDetails(ship, DETAILTYPE_PowerPlant, DETAILTYPE_PowerPlant),
			ftl = CountDetails(ship, DETAILTYPE_FtlDrive, DETAILTYPE_FtlDrive);
	eng += Line(QObject::tr("%L1 Maneuver Drive Units, %L2 Power Plant Units, %L3 FTL Drive Units (decoration)").arg(drives)
			.arg(plants).arg(ftl));
	if(game)
	{
		eng += Line(QString("%1 Maneuver Drive").arg(Cubic(game->ManeuverDriveVolume())));
		eng += Sub(Line(QObject::tr("%L1m/sec/sec Acceleration").arg(game->ManeuverAcceleration() / FeetInMeter, 0, 'f', 1))
				+ Line(QObject::tr("%L1m/sec/sec Vertical Acceleration").arg(game->ManeuverAccelerationVertical() / FeetInMeter, 0, 'f', 1)));
		eng += Line(QObject::tr("%1 Power Plant").arg(Cubic(game->PowerPlantVolume())));
		eng += Sub(Line(QObject::tr("%1 Capacitor, Holding %L2").arg(Cubic(game->CapacitorVolume())).arg(game->CapacitorMax(), 0, 'f', 1)));
		if(game->HasFTLDrive())
			eng += Line(QObject::tr("%1 FTL Drive").arg(Cubic(game->FTLDriveVolume())))
					+ Sub(Line(QObject::tr("%L1m%2 Sufficient to Engage")
							.arg(ceil(game->FTLDriveUnitsToEngageCuFt() / CubicFeetInCubicMeter), 0, 'f', 0)
							.arg(QChar(0x00B3))));
		else
			eng += Line(QObject::tr("No FTL Drive"));
	}
	html += Sub(eng);

	html += Section("FUEL");
	QString fuel;
	int count = 0;
	double fuelArea = RoomArea(ship, ROOMTYPE_FuelCell, count);
	if(count)
		fuel += Line(QObject::tr("%1 Fuel Cells, %L2m%3 of floor (decoration)").arg(count).arg(fuelArea, 0, 'f', 0)
				.arg(QChar(0x00B2)));
	if(game)
		fuel += game->FuelVolume() ? Line(QObject::tr("%1 Fuel, Room for %L2 Units of Hydrogen").arg(Cubic(game->FuelVolume())).arg(game->FuelCapacity()))
				: Red(QObject::tr("NO FUEL"));
	html += Sub(fuel);

	html += Section("AVIONICS");
	QString avionics;
	for(int i = 0; i < info.stations.size(); i++)
	{
		const ConvertInfo::StationInfo& s = info.stations[i];
		QString what = s.what;
		if(!what.isEmpty())
			what[0] = what[0].toUpper();
		avionics += Line(QObject::tr("%1 - %2 Deck %3").arg(what).arg(s.room).arg(DeckOfDetail(ship, s.detailId, s.detailType)));
	}
	if(!info.tables.isEmpty())
		avionics += Line(QObject::tr("%L1 Game Tables").arg(info.tables.size()));
	if(game)
	{
		avionics += Line(QString("%1 Life Support").arg(Cubic(game->LifeSupportVolume())));
		avionics += Line(QObject::tr("%1 Sensors").arg(Cubic(game->SensorVolume())));
		if(game->HasSensor())
			avionics += Sub(Line(QObject::tr("Range %L1m").arg(game->SensorRange() / FeetInMeter, 0, 'f', 0)));
		avionics += Line(QObject::tr("%1 Shields").arg(Cubic(game->ShieldVolume())));
	}
	int doors = 0, openings = 0;
	for(int i = 0; i < info.doors.size(); i++)
		(info.doors[i].part ? doors : openings)++;
	avionics += Line(QObject::tr("%L1 Operable Doors/Hatches, %L2 Openings, %L3 Stairs, %L4 Railings").arg(doors).arg(openings)
			.arg(info.stairs.size()).arg(info.railings.size()));
	html += Sub(avionics);

	html += Section("ARMAMENT");
	QString arms;
	int bays = 0;
	for(int i = 0; i < info.stations.size(); i++)
	{
		const ConvertInfo::StationInfo& s = info.stations[i];
		if(s.detailType != DETAILTYPE_FireControlStation)
			continue;
		bays++;
		bool emitter = false;
		for(int e = 0; e < info.emitters.size(); e++)
			emitter = emitter || info.emitters[e].part == s.part;
		arms += Line(QObject::tr("Weapon Bay %1, Fire Control Station in %2%3").arg(bays).arg(s.room)
				.arg(game ? QString(", %1").arg(Cubic(game->BayVolume(s.part))) : QString()));
		arms += Sub(Line(emitter ? QObject::tr("Fires From Its Weapon Emitter")
				: QObject::tr("No Weapon Emitter, Fires From the Middle of the Ship")));
	}
	if(!bays)
		arms += Line(QObject::tr("No Weapon Bays"));
	int turrets = CountDetails(ship, DETAILTYPE_TurretSide, DETAILTYPE_TurretTop)
			+ CountDetails(ship, DETAILTYPE_TurretBottom, DETAILTYPE_TurretSideLast);
	if(turrets)
		arms += Line(QObject::tr("%L1 Turrets (decoration)").arg(turrets));
	html += Sub(arms);

	html += Section("CREW");
	QString crew;
	if(game)
	{
		crew += Line(QObject::tr("%L1 Officer Stations").arg(game->CommandStationCount()));
		crew += Line(QObject::tr("%L1 Crew Stations").arg(game->CrewStationCount()));
		if(!game->GuardPosts().empty())
			crew += Line(QObject::tr("%L1 Guards").arg((int)game->GuardPosts().size()));
	}
	else
		crew += Line(QObject::tr("%L1 Stations").arg(info.stations.size()));
	html += Sub(crew);

	html += Section("QUARTERS");
	QString quarters;
	if(game)
	{
		quarters += Line(Counted(game->CaptBerths(), QObject::tr("1 Captain's Berth"), QObject::tr("%L1 Captain's Berths"))
				+ BerthRooms(info, "captain's berth"));
		quarters += Line(QObject::tr("%L1 Officer Berths%2").arg(game->OfficerBerths()).arg(BerthRooms(info, "officer berth")));
		quarters += Line(QObject::tr("%L1 Crew Berths%2").arg(game->CrewBerths()).arg(BerthRooms(info, "crew berth")));
		quarters += Line(QObject::tr("%L1 Passenger Berths%2").arg(game->PassengerBerths()).arg(BerthRooms(info, "passenger berth")));
		quarters += Line(QObject::tr("%L1 Troop Berths%2").arg(game->TroopBerths()).arg(BerthRooms(info, "troop berth")));
		if(game->CryoBerths())
			quarters += Line(QObject::tr("%L1 Cryo Berths").arg(game->CryoBerths()));
	}
	else
		quarters += Line(QObject::tr("%L1 Berths").arg(info.berths.size()));
	html += Sub(quarters);

	html += Section("HOLD");
	QString hold;
	double holdArea = RoomArea(ship, ROOMTYPE_Hold, count);
	if(count)
		hold += Line(QObject::tr("%1 Holds Drawn, %L2m%3 of Floor").arg(count).arg(holdArea, 0, 'f', 0).arg(QChar(0x00B2)));
	if(game)
		hold += Line(QObject::tr("%1 Storage Space").arg(Cubic(game->HoldVolume())))
				+ Sub(Line(QObject::tr("Room for %L1 Commodities").arg(game->HoldCapacity())));
	html += Sub(hold);

	html += Section("VEHICLE BAYS");
	QString bay;
	double bayArea = RoomArea(ship, ROOMTYPE_VehicleBay, count);
	bay += Line(QObject::tr("%1 Vehicle Bays, %L2m%3 of Floor").arg(count).arg(bayArea, 0, 'f', 0).arg(QChar(0x00B2)));
	int ground = 0, space = 0;
	for(int i = 0; i < info.parking.size(); i++)
		(info.parking[i].what.startsWith("ground") ? ground : space)++;
	bay += Line(QObject::tr("%L1 Ground Vehicle Parking Spots").arg(ground));
	bay += Line(QObject::tr("%L1 Space Vehicle Parking Spots").arg(space));
	html += Sub(bay);

	if(game)
	{
		html += Section("DAMAGE CONTROL");
		QString damage;
		damage += Line(QObject::tr("%L1 Total Hit Points").arg(game->TotalHits()));
		damage += Line(QObject::tr("%L1 Structure Hit Points").arg(game->StructureHits()));
		damage += Line(QObject::tr("%L1 Equipment Hit Points").arg(game->NonStructureHits()));
		html += Sub(damage);
	}

	html += Section("MANUFACTURE");
	QString made;
	for(int i = 0; i < log.size(); i++)
		if(log[i].startsWith(LogSize) || log[i].startsWith(LogMade))
			made += Line(log[i]);
	if(game)
		made += errors.isEmpty() ? Line(QObject::tr("A spacecraft can be manufactured using the blueprint."))
				: Red(QObject::tr("Unable to Manufacture. See the lines in red."));
	html += Sub(made);

	if(!notDone.isEmpty() || !notes.isEmpty())
	{
		html += Section("NOTES");
		QString rest;
		for(int i = 0; i < notDone.size(); i++)
		{
			int left = FindProblem(problems, Problem::LeftOut, notDone[i]);
			int shut = FindProblem(problems, Problem::RoomShut, notDone[i]);
			int at = MAX(shut, left);
			rest += QString("<span style=\"color: rgb(255, 255, 32);\">%1</span><br>")
					.arg(ProblemLink(at, QObject::tr("Not done: ") + notDone[i], "255, 255, 32"));
		}
		for(int i = 0; i < notes.size(); i++)
			rest += Line(notes[i]);
		html += Sub(rest);
	}
	return html + "</html>";
}

}
