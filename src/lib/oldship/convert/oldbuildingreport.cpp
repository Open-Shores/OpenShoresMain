// Copyright (c) 2026 OpenShores

#include "oldbuildingconverter.h"
#include "oldreporthtml.h"

#include "aubdreport.h"
#include "oldbuildingedit.h"
#include "oldshipedit.h"
#include "oldshiptypes.h"
#include <QMap>
#include <QSet>
#include <cmath>

namespace OldShip
{

static QString RoomName(const Room& r)
{
	const char* name = RoomTypeBuildingName(r.type);
	const RoomTypeInfo* info = RoomTypeInfoOf(r.type);
	return QString("%1 %2").arg(QString::fromUtf8(name ? name : info && info->name ? info->name : "Room")).arg(r.style + 1);
}

static QString DetailName(int type)
{
	const char* name = DetailTypeBuildingName(type);
	const DetailTypeInfo* info = DetailTypeInfoOf(type);
	return QString::fromUtf8(name ? name : info && info->name ? info->name : "equipment");
}

static QString StoryName(int deck)
{
	if(deck == 0)
		return QObject::tr("Ground story (0)");
	if(deck > 0)
		return QObject::tr("Story %1").arg(deck);
	if(deck == -1)
		return QObject::tr("Basement");
	return QObject::tr("Basement %1").arg(-deck);
}

QList<Problem> BuildingProblems(const OldBuilding::Design& building, const BuildingInfo& info)
{
	Design rooms;
	BuildingToEdit(building, rooms);
	for(size_t i = rooms.rooms.size(); i > 0; i--)
		if(IsRoofType(rooms.rooms[i - 1].type))
			rooms.rooms.erase(rooms.rooms.begin() + (i - 1));
	QList<Problem> all = Problems(rooms, info);
	bool anyWay = false, groundWay = false;
	for(int i = 0; i < info.doors.size(); i++)
	{
		const ConvertInfo::DoorInfo& d = info.doors[i];
		if(d.roomA.isEmpty() == d.roomB.isEmpty())
			continue;
		anyWay = true;
		if(d.kind != ConvertInfo::DoorInfo::HullDoor && d.kind != ConvertInfo::DoorInfo::HullOpening)
			continue;
		for(size_t k = 0; k < rooms.details.size(); k++)
			if(rooms.details[k].id == d.detailId && rooms.details[k].type == d.detailType && rooms.details[k].deck == 0)
				groundWay = true;
	}
	if(anyWay && !groundWay)
	{
		bool bHeader = false;
		for(int i = 0; i < info.rooms.size(); i++)
		{
			const ConvertInfo::RoomInfo& r = info.rooms[i];
			if(r.deck != 0 || !r.walkable)
				continue;
			Problem p;
			p.kind = Problem::NoWayIn;
			p.line = QString("%1 (deck %2)").arg(r.name).arg(r.deck);
			if(!bHeader)
				p.text = QObject::tr("No exterior door on the ground story");
			bHeader = true;
			p.deck = 0;
			p.room = r.name;
			p.at = AuPoint(r.center.x + info.offset.x, r.center.y + info.offset.y, 0);
			if(r.room >= 0 && r.room < (int)rooms.rooms.size())
				p.outline = OutlineOnFloor(rooms.rooms[r.room]);
			all.prepend(p);
		}
	}
	return all;
}

static QString Linked(int at, const QString& shown, bool red)
{
	const char* rgb = red ? "255, 32, 32" : "255, 255, 32";
	return QString("<span style=\"color: rgb(%1);\">%2</span><br>").arg(QString(rgb)).arg(ProblemLink(at, shown, rgb));
}

QString BuildingReportHtml(const OldBuilding::Design& building, const BuildingInfo& info, const QStringList& log, bool converted,
		const AuBdReport* game, const QStringList& gameMsgs, bool stale, const QList<Problem>* problems)
{
	Design asEdited;
	BuildingToEdit(building, asEdited);
	Design rooms(asEdited);
	for(size_t i = rooms.rooms.size(); i > 0; i--)
		if(IsRoofType(rooms.rooms[i - 1].type))
			rooms.rooms.erase(rooms.rooms.begin() + (i - 1));

	QString name = QString::fromUtf8(building.name.c_str()).trimmed();
	if(game && !game->DesignName().trimmed().isEmpty())
		name = game->DesignName();
	if(name.isEmpty())
		name = QObject::tr("Noname");
	const BuildingIndustryInfo* industry = BuildingIndustryInfoOf(building.industry);
	QString industryName = !info.industryName.isEmpty() ? info.industryName
			: industry ? QString::fromUtf8(industry->name) : QObject::tr("industry %1").arg(building.industry);
	int material = info.material ? info.material : (int)BM_Stone;

	QString html("<html>");
	html += QString("<b>%1</b><br>").arg(name.toHtmlEscaped());
	if(rooms.rooms.empty())
	{
		html += Line(QObject::tr("%1, of %2").arg(industryName.toUpper()).arg(BuildingMaterialName(material)));
		html += Line(QString("No rooms yet. Pick a room button and paint cells on the grid."));
		return html + "</html>";
	}

	QStringList errors, warnings, notDone, notes, gameLines;
	for(int i = 0; i < gameMsgs.size(); i++)
	{
		QString line = Plain(gameMsgs[i]);
		if(line.startsWith("Error"))
			errors.append(line.mid(line.indexOf(':') + 1).trimmed());
		else if(line.startsWith("Warning"))
			warnings.append(line.mid(line.indexOf(':') + 1).trimmed());
		else if(!line.isEmpty())
			gameLines.append(line);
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
	const BuildingRules rules(building.industry);
	Editor editor(asEdited, &rules);
	std::vector<std::string> faults;
	editor.BuildingFaults(faults);

	bool noWayIn = false;
	const QStringList unreached = converted || !info.rooms.isEmpty() ? RoomsNobodyReaches(rooms, info, noWayIn) : QStringList();
	int exteriorDoors = 0, exteriorOpenings = 0, exteriorHatches = 0, doors = 0, openings = 0, hatches = 0, groundWays = 0;
	for(int i = 0; i < info.doors.size(); i++)
	{
		const ConvertInfo::DoorInfo& d = info.doors[i];
		int deck = 0;
		for(size_t k = 0; k < asEdited.details.size(); k++)
			if(asEdited.details[k].id == d.detailId && asEdited.details[k].type == d.detailType)
				deck = asEdited.details[k].deck;
		switch(d.kind)
		{
		case ConvertInfo::DoorInfo::HullDoor:
			exteriorDoors++;
			if(deck == 0)
				groundWays++;
			break;
		case ConvertInfo::DoorInfo::HullOpening:
			exteriorOpenings++;
			if(deck == 0)
				groundWays++;
			break;
		case ConvertInfo::DoorInfo::HullHatchTop:
		case ConvertInfo::DoorInfo::HullHatchBottom:
			exteriorHatches++;
			break;
		case ConvertInfo::DoorInfo::Hatch:
			hatches++;
			break;
		case ConvertInfo::DoorInfo::Opening:
			openings++;
			break;
		default:
			doors++;
			break;
		}
	}

	if(!converted)
		html += QString("<b>%1</b><br>").arg(Red(QObject::tr("INVALID DESIGN")));
	else
		html += QString("<b>%1</b><br>").arg(industryName.toUpper().toHtmlEscaped());
	QString head;
	head += Line(QObject::tr("Old building design, of %1").arg(BuildingMaterialName(material)));
	if(stale)
		head += Yellow(QObject::tr("The design has changed since this report was made."));
	if(!converted)
		head += Red(QObject::tr("The design cannot be made into a blueprint."));
	for(int i = 0; i < errors.size(); i++)
		head += Red(errors[i]);
	for(size_t i = 0; i < faults.size(); i++)
		head += Red(QString::fromStdString(faults[i]));
	if(converted && noWayIn)
		head += Linked(FindProblem(problems, Problem::NoWayIn, QString()),
				QObject::tr("Exterior Door Needed. The building has no exterior door."), true);
	else if(converted && !groundWays)
		head += Linked(FindProblem(problems, Problem::NoWayIn, QString()),
				QObject::tr("Ground Entrance Needed. The building has no exterior door or opening on the ground story."), true);
	if(!unreached.isEmpty() && !noWayIn)
	{
		QStringList shut;
		for(int i = 0; i < unreached.size(); i++)
			shut.append(ProblemLink(FindProblem(problems, Problem::RoomUnreached, unreached[i]), unreached[i], "255, 32, 32"));
		head += QString("<span style=\"color: rgb(255, 32, 32);\">%1%2</span><br>")
				.arg(Counted(unreached.size(), QObject::tr("1 room cannot be reached: "), QObject::tr("%1 rooms cannot be reached: ")).toHtmlEscaped())
				.arg(shut.join(", "));
	}
	if(problems)
		for(int i = 0; i < problems->size(); i++)
			if((*problems)[i].kind == Problem::InUnreachedRoom)
				head += Linked(i, (*problems)[i].line, false);
	if(!info.industryFault.isEmpty())
		head += Red(QObject::tr("The blueprint cannot be used for the %1 industry. %2").arg(industryName).arg(info.industryFault));
	for(int i = 0; i < warnings.size(); i++)
		head += Yellow(warnings[i]);
	for(int i = 0; i < info.stairsShut.size(); i++)
		head += Linked(FindProblem(problems, Problem::StairsShut, info.stairsShut[i]), info.stairsShut[i], false);
	if(game && errors.isEmpty())
		head += Line(QObject::tr("The game will finalize the blueprint of this design."));
	html += Sub(head);

	html += Section("BUILDING");
	QString bd;
	int lo = 0, hi = 0;
	QMap<int, QStringList> byStory;
	for(size_t i = 0; i < rooms.rooms.size(); i++)
	{
		const Room& r = rooms.rooms[i];
		if(i == 0 || r.deck < lo) lo = r.deck;
		if(i == 0 || r.deck > hi) hi = r.deck;
		byStory[r.deck].append(RoomName(r));
	}
	bd += Line(QObject::tr("%1 Rooms on %2 Stories (%3 to %4)%5").arg((int)rooms.rooms.size()).arg(byStory.size()).arg(lo).arg(hi)
			.arg(lo < 0 ? QObject::tr(", %1 Below the Ground").arg(-lo) : QString()));
	if(game)
	{
		bd += Line(QObject::tr("%1 Volume").arg(Cubic(game->HullVolume())));
		AuPoint low, high;
		game->Extents(low, high);
		bd += Sub(Line(QObject::tr("%L1m North to South").arg((high.y - low.y) / FeetInMeter, 0, 'f', 1))
				+ Line(QObject::tr("%L1m East to West").arg((high.x - low.x) / FeetInMeter, 0, 'f', 1))
				+ Line(QObject::tr("%L1m Height").arg((high.z - low.z) / FeetInMeter, 0, 'f', 1)));
	}
	if(converted)
		bd += Line(QObject::tr("Site %L1m by %L2m").arg((info.siteHi.x - info.siteLo.x) / FeetInMeter, 0, 'f', 1)
				.arg((info.siteHi.y - info.siteLo.y) / FeetInMeter, 0, 'f', 1));
	int gable = 0, hip = 0, domes = 0;
	for(size_t i = 0; i < asEdited.rooms.size(); i++)
	{
		gable += asEdited.rooms[i].type == ROOMTYPE_RoofGable ? 1 : 0;
		hip += asEdited.rooms[i].type == ROOMTYPE_RoofHip ? 1 : 0;
		domes += asEdited.rooms[i].type == ROOMTYPE_RoofRound ? 1 : 0;
	}
	if(gable + hip + domes)
		bd += Line(QObject::tr("%1 Roofs: %2 gable, %3 hip, %4 round").arg(gable + hip + domes).arg(gable).arg(hip).arg(domes));
	else
		bd += Line(QObject::tr("No Roofs"));
	if(info.windows)
		bd += Line(Counted(info.windows, QObject::tr("Windows of 1 room light up at night"),
				QObject::tr("Windows of %1 rooms light up at night")));
	int flagPoles = CountDetails(asEdited, DETAILTYPE_FlagPole, DETAILTYPE_FlagPole),
			lightPoles = CountDetails(asEdited, DETAILTYPE_LightPole, DETAILTYPE_LightPole);
	if(flagPoles || lightPoles)
		bd += Line(Counted(flagPoles, QObject::tr("1 Flag Pole"), QObject::tr("%1 Flag Poles")) + ", "
				+ Counted(lightPoles, QObject::tr("1 Light Pole"), QObject::tr("%1 Light Poles")));
	html += Sub(bd);

	html += Section("ROOMS");
	QString rm;
	QMapIterator<int, QStringList> story(byStory);
	story.toBack();
	while(story.hasPrevious())
	{
		story.previous();
		rm += Line(QString("%1: %2").arg(StoryName(story.key())).arg(story.value().join(", ")));
	}
	html += Sub(rm);

	html += Section("DOORS");
	QString dr;
	if(converted && noWayIn)
		dr += Red(QObject::tr("No way in from outside."));
	dr += Line(QObject::tr("%1 Exterior Doors, %2 Exterior Wall Openings, %3 Exterior Hatches").arg(exteriorDoors)
			.arg(exteriorOpenings).arg(exteriorHatches));
	if(converted && !noWayIn)
		dr += Sub(Line(QObject::tr("%1 on the Ground Story").arg(groundWays)));
	dr += Line(QObject::tr("%1 Doors, %2 Wall Openings, %3 Hatches Between Rooms").arg(doors).arg(openings).arg(hatches));
	int stairsOpen = 0;
	for(int i = 0; i < info.stairs.size(); i++)
		if(info.stairs[i].open)
			stairsOpen++;
	if(!info.stairs.isEmpty())
		dr += Line(QObject::tr("%1 Stairs, %2 Between Stories").arg(info.stairs.size()).arg(stairsOpen));
	if(!info.railings.isEmpty())
		dr += Line(QObject::tr("%1 Railings").arg(info.railings.size()));
	html += Sub(dr);

	html += Section("QUARTERS");
	QString quarters;
	int beds = CountDetails(asEdited, DETAILTYPE_SingleBerth, DETAILTYPE_SingleBerthLast),
			bunks = CountDetails(asEdited, DETAILTYPE_DoubleBerth, DETAILTYPE_DoubleBerth)
					+ CountDetails(asEdited, DETAILTYPE_DoubleBerthTurned, DETAILTYPE_DoubleBerthLast);
	quarters += Line(QObject::tr("%1 Beds, %2 Bunk Beds in the Old Design").arg(beds).arg(bunks));
	if(converted)
	{
		QMap<QString, int> kinds;
		for(int i = 0; i < info.berths.size(); i++)
			kinds[info.berths[i].what]++;
		QStringList made;
		for(QMap<QString, int>::const_iterator ki = kinds.constBegin(); ki != kinds.constEnd(); ki++)
			made.append(ki.value() == 1 ? QObject::tr("1 %1").arg(ki.key()) : QObject::tr("%1 %2s").arg(ki.value()).arg(ki.key()));
		quarters += Line(made.isEmpty() ? QObject::tr("No Berths in the Blueprint") : QObject::tr("In the Blueprint: %1").arg(made.join(", ")));
	}
	if(game)
		quarters += Line(QObject::tr("%1 Beds Counted by the Game").arg(game->Beds()));
	html += Sub(quarters);

	html += Section("STATIONS");
	QString st;
	for(int i = 0; i < info.stations.size(); i++)
		st += Line(QObject::tr("%1 in %2").arg(DetailName(info.stations[i].detailType)).arg(info.stations[i].room));
	if(info.stations.isEmpty())
		st += Line(QObject::tr("None"));
	if(!info.tables.isEmpty())
		st += Line(QObject::tr("%1 Game Tables").arg(info.tables.size()));
	for(int i = 0; i < info.skipped.size(); i++)
	{
		int left = FindProblem(problems, Problem::LeftOut, info.skipped[i]);
		int shut = FindProblem(problems, Problem::RoomShut, info.skipped[i]);
		st += Linked(MAX(shut, left), info.skipped[i], false);
	}
	html += Sub(st);

	html += Section("INDUSTRY");
	QString ind;
	ind += Line(QString("%1 (%2)").arg(industryName).arg(building.industry));
	if(game)
	{
		struct Share
		{
			const char*	name;
			quint32		volume;
		};
		const Share shares[] =
		{
			{ "Arena", game->ArenaVolume() }, { "Auditorium", game->AuditoriumVolume() }, { "Large Homes", game->HomeLargeVolume() },
			{ "Medium Homes", game->HomeMediumVolume() }, { "Small Homes", game->HomeSmallVolume() }, { "Lounge", game->LoungeVolume() },
			{ "Office", game->OfficeVolume() }, { "Workshop", game->ShopVolume() }, { "Storage", game->HoldVolume() },
			{ "Generator", game->PowerPlantVolume() }, { "Battery", game->CapacitorVolume() }, { "Radar", game->SensorVolume() },
			{ "Life Support", game->LifeSupportVolume() }, { "Armor", game->ArmorVolume() }, { "Weapon Bays", game->BayVolume() }
		};
		quint32 given = 0;
		QString list;
		for(size_t i = 0; i < sizeof(shares) / sizeof(shares[0]); i++)
			if(shares[i].volume)
			{
				list += Line(QString("%1 %2").arg(Cubic(shares[i].volume)).arg(shares[i].name));
				given += shares[i].volume;
			}
		ind += Line(QObject::tr("%1 Given to the Industry, of %2 in the Building").arg(Cubic(given)).arg(Cubic(game->HullVolume())));
		ind += Sub(list);
		if(given > game->HullVolume())
			ind += Yellow(QObject::tr("More volume is allocated than the building holds. The game accepts the blueprint."));
	}
	html += Sub(ind);

	if(game || !gameLines.isEmpty())
	{
		html += Section("CONSTRUCTION");
		QString made;
		for(int i = 0; i < log.size(); i++)
			if(log[i].startsWith(LogSize) || log[i].startsWith(LogMade))
				made += Line(log[i]);
		for(int i = 0; i < gameLines.size(); i++)
			made += Line(gameLines[i]);
		if(game && !errors.isEmpty())
			made += Red(QObject::tr("Unable to Construct. See the lines in red."));
		html += Sub(made);
	}

	if(!notDone.isEmpty() || !notes.isEmpty())
	{
		html += Section("NOTES");
		QString rest;
		for(int i = 0; i < notDone.size(); i++)
		{
			int left = FindProblem(problems, Problem::LeftOut, notDone[i]);
			int shut = FindProblem(problems, Problem::RoomShut, notDone[i]);
			rest += Linked(MAX(shut, left), QObject::tr("Not done: ") + notDone[i], false);
		}
		for(int i = 0; i < notes.size(); i++)
			rest += Line(notes[i]);
		html += Sub(rest);
	}
	return html + "</html>";
}

}
