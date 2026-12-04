// Copyright (c) 2026 OpenShores

#include "oldshipconvert.h"
#include "oldpath.h"
#include "oldpathship.h"
#include "oldshiptypes.h"
#include <QHash>
#include <QVector>
#include <algorithm>

namespace OldShip
{

namespace
{

enum TARGETRULE { RuleNone, RuleCrew, RuleTroop, RuleOfficer, RulePublic };

bool IsVehicleSpot(int type)
{
	return type >= DETAILTYPE_VehicleLoc && type <= DETAILTYPE_VehicleLocLast;
}

TARGETRULE Rule(int type)
{
	if(IsVehicleSpot(type))
		return RuleCrew;
	if(type >= DETAILTYPE_TurretSideTurned && type <= DETAILTYPE_TurretSideLast)
		return RuleTroop;
	switch(type)
	{
	case DETAILTYPE_NavigatorStation: case DETAILTYPE_EngineerStation: case DETAILTYPE_FireControlStation:
	case DETAILTYPE_Helm: case DETAILTYPE_PowerRelayStation: case DETAILTYPE_SensorStation: case DETAILTYPE_ShieldStation:
		return RuleCrew;
	case DETAILTYPE_TurretSide: case DETAILTYPE_TurretTop: case DETAILTYPE_TurretBottom:
		return RuleTroop;
	case DETAILTYPE_CaptainsChair:
		return RuleOfficer;
	case DETAILTYPE_MedicStation: case DETAILTYPE_SurgeryUnit: case DETAILTYPE_TransporterStation: case DETAILTYPE_TransporterPad:
	case DETAILTYPE_GameTable: case DETAILTYPE_GameTableTurned:
		return RulePublic;
	default:
		return RuleNone;
	}
}

bool IsBerth(int type)
{
	return type == DETAILTYPE_DoubleBerth || (type >= DETAILTYPE_DoubleBerthTurned && type <= DETAILTYPE_DoubleBerthLast)
			|| (type >= DETAILTYPE_SingleBerth && type <= DETAILTYPE_SingleBerthLast);
}

bool IsOutsideStation(int type)
{
	return Rule(type) != RuleNone && !IsVehicleSpot(type) && type != DETAILTYPE_TransporterPad;
}

bool IsPublicOutsideStation(int type)
{
	return type == DETAILTYPE_MedicStation || type == DETAILTYPE_SurgeryUnit || type == DETAILTYPE_TransporterStation
			|| type == DETAILTYPE_TransporterPad || type == DETAILTYPE_GameTable || type == DETAILTYPE_GameTableTurned;
}

bool ChecksBerth(TARGETRULE rule, int roomType)
{
	if(roomType == ROOMTYPE_Stateroom)
		return rule != RuleNone;
	switch(rule)
	{
	case RuleCrew:
		return roomType == ROOMTYPE_OfficerCabin || roomType == ROOMTYPE_CrewCabin;
	case RuleTroop:
		return roomType == ROOMTYPE_Barracks;
	case RuleOfficer:
		return roomType == ROOMTYPE_OfficerCabin;
	case RulePublic:
		return true;
	default:
		return false;
	}
}

QString RoomName(int type)
{
	const RoomTypeInfo* info = RoomTypeInfoOf(type);
	return info && info->name ? QString::fromUtf8(info->name) : QObject::tr("Unknown Room");
}

QString DetailName(int type)
{
	const DetailTypeInfo* info = DetailTypeInfoOf(type);
	return info && info->name ? QString::fromUtf8(info->name) : QObject::tr("Detail %1").arg(type);
}

QString Place(const Room* room, int deck, int minDeck)
{
	return QObject::tr("%1 %2 deck %3").arg((room ? RoomName(room->type) : QObject::tr("Unknown Room")).toHtmlEscaped())
			.arg(room ? room->style + 1 : 1).arg(deck - minDeck + 1);
}

QString Station(const Detail& detail, const Room* room, int minDeck, bool roomDeck)
{
	return QObject::tr("%1 in %2").arg(DetailName(detail.type).toHtmlEscaped())
			.arg(Place(room, roomDeck && room ? room->deck : detail.deck, minDeck));
}

void Warning(QString& html, PathReportCounts& counts, const QString& message, bool security = false)
{
	(security ? counts.securityWarnings : counts.pathWarnings)++;
	html += QString("&middot; <span style=\"color: rgb(%1);\">%2</span> %3<br>")
			.arg(security ? "255,255,0" : "255,0,0").arg(security ? QObject::tr("Security Warning:") : QObject::tr("Path Warning:"))
			.arg(message);
}

void FinishSection(QString& html, bool warned)
{
	if(!warned)
		html += QString("&middot; <span style=\"color: rgb(0,255,0);\">%1</span><br>").arg(QObject::tr("Ok"));
	html += "<br>";
}

QString Canceled(const QString& html)
{
	return html + QString("<span style=\"color: rgb(255,255,0);\">%1</span><br>").arg(QObject::tr("Canceled"));
}

void SeatPoint(const Detail& d, double& x, double& y)
{
	x = d.x * GridUnit;
	y = d.y * GridUnit;
	switch(d.type)
	{
	case 21: x -= 0.5; break;
	case 34: x -= 0.35; y -= 0.35; break;
	case 35: y -= 0.5; break;
	case 36: x += 0.35; y -= 0.35; break;
	case 37: x += 0.5; break;
	case 38: x += 0.35; y += 0.35; break;
	case 39: y += 0.5; break;
	case 40: x -= 0.35; y += 0.35; break;
	case 74: case 75: x += 4.0; y += 4.0; break;
	default: break;
	}
}

int SeatDeck(const Detail& d)
{
	return d.deck - (d.type == DETAILTYPE_TurretTop ? 1 : 0);
}

struct Router
{
	OldPath::Openings		openings;
	OldPath::Path			path;
	OldPath::RoomArray		rooms;
	OldPath::ShipFrame		frame;
	OldPath::DoorStates		doors;
	std::vector<OldPath::Point>	outside;

	Router(const Design& design)
	{
		OldPath::AnalyzeOpenings(design, openings);
		path.CreateSpacecraft(design, openings);
		rooms.FromDesign(design);
		OldPath::AnalyzeFrame(design, frame);
		doors.SetDoorCount((unsigned)openings.doors.size());
		const OldPath::Point cg((frame.min.x + frame.max.x) / 2, (frame.min.y + frame.max.y) / 2, (frame.min.z + frame.max.z) / 2);
		double ringFar = 341.41125494, ringHalf = 170.70562747;
		const double ring[16][2] =
		{
			{ ringFar, 0 }, { ringFar, ringHalf }, { ringFar, ringFar }, { ringHalf, ringFar },
			{ 0, ringFar }, { -ringHalf, ringFar }, { -ringFar, ringFar }, { -ringFar, ringHalf },
			{ -ringFar, 0 }, { -ringFar, -ringHalf }, { -ringFar, -ringFar }, { -ringHalf, -ringFar },
			{ 0, -ringFar }, { ringHalf, -ringFar }, { ringFar, -ringFar }, { ringFar, -ringHalf }
		};
		for(int i = 0; i < 16; i++)
			outside.push_back(OldPath::Point(cg.x + ring[i][0], cg.y + ring[i][1], cg.z));
	}

	bool Reach(double x, double y, int deck, const OldPath::Point& to, bool crew) const
	{
		OldPath::Route route;
		return path.SpacecraftRoute(route, OldPath::Point(x, y, deck * DeckHeight + 0.1), to, rooms, false, false, doors, crew,
				false, false);
	}

	bool ReachOutside(double x, double y, int deck, bool crew) const
	{
		for(size_t i = 0; i < outside.size(); i++)
			if(Reach(x, y, deck, outside[i], crew))
				return true;
		return false;
	}
};

}

static bool Tick(const std::function<bool(const QString&, int, int)>& progress, int maximum, qint64& done,
		const QString& label)
{
	bool go = !progress || progress(label, (int)MIN((qint64)maximum, (qint64)done), maximum);
	done++;
	return go;
}

QString PathReportHtml(const Design& design, const std::function<bool(const QString&, int, int)>& progress,
		PathReportCounts* counts)
{
	PathReportCounts own;
	PathReportCounts& tally = counts ? *counts : own;
	tally = PathReportCounts();

	QHash<int, const Room*> rooms;
	int minDeck = 0;
	bool hasDeck = false;
	for(size_t i = 0; i < design.rooms.size(); i++)
	{
		const Room& r = design.rooms[i];
		if(!rooms.contains(r.id))
			rooms.insert(r.id, &r);
		if(!IsRoofType(r.type) && r.points.size() >= 3)
		{
			minDeck = hasDeck ? MIN(r.deck, minDeck) : r.deck;
			hasDeck = true;
		}
	}

	QVector<const Detail*> berths, outsideStations;
	for(size_t i = 0; i < design.details.size(); i++)
	{
		const Detail& d = design.details[i];
		if(!rooms.contains(d.room))
			continue;
		if(IsBerth(d.type))
			berths.append(&d);
		else if(IsOutsideStation(d.type))
			outsideStations.append(&d);
	}

	QString html;
	if(progress && !progress(QObject::tr("Checking paths..."), 0, 1))
		return Canceled(html);
	const Router router(design);

	qint64 matching[5] = { 0, 0, 0, 0, 0 };
	for(int rule = RuleCrew; rule <= RulePublic; rule++)
		for(int b = 0; b < berths.size(); b++)
			if(ChecksBerth((TARGETRULE)rule, rooms.value(berths[b]->room)->type))
				matching[rule]++;
	qint64 work = berths.size() + outsideStations.size();
	for(size_t i = 0; i < design.details.size(); i++)
		work += matching[Rule(design.details[i].type)];
	int maximum = (int)MAX((qint64)(MIN((qint64)0x7fffffff, (qint64)work)), (qint64)1);
	qint64 done = 0;

	html += QString("<b>%1</b><br>").arg(QObject::tr("Paths to Outside from Berths"));
	bool warned = false;
	for(int b = 0; b < berths.size(); b++)
	{
		if(!Tick(progress, maximum, done, QObject::tr("Finding paths to the outside from all berths...")))
			return Canceled(html);
		const Detail& d = *berths[b];
		const Room* room = rooms.value(d.room);
		bool crew = room->type != ROOMTYPE_Stateroom;
		double x = d.x * GridUnit, y = d.y * GridUnit;
		if(router.ReachOutside(x, y, d.deck, crew))
			continue;
		QString place = Place(room, room->deck, minDeck);
		if(!crew && router.ReachOutside(x, y, d.deck, true))
			Warning(html, tally, QObject::tr("Path from berth in %1 to the outside is passable by crew but not by passengers.").arg(place));
		else
			Warning(html, tally, QObject::tr("No path from berth in %1 to the outside.").arg(place));
		warned = true;
	}
	FinishSection(html, warned);

	html += QString("<b>%1</b><br>").arg(QObject::tr("Paths to Outside from Stations and Turrets"));
	warned = false;
	for(int s = 0; s < outsideStations.size(); s++)
	{
		if(!Tick(progress, maximum, done, QObject::tr("Finding paths to the outside from all stations and turrets...")))
			return Canceled(html);
		const Detail& d = *outsideStations[s];
		double x, y;
		if(IsPublicOutsideStation(d.type) && d.type < DETAILTYPE_GameTable)
		{
			x = d.x * GridUnit;
			y = d.y * GridUnit;
		}
		else
			SeatPoint(d, x, y);
		int deck = SeatDeck(d);
		bool publicAccess = router.ReachOutside(x, y, deck, false);
		bool crewAccess = publicAccess || router.ReachOutside(x, y, deck, true);
		QString station = Station(d, rooms.value(d.room), minDeck, true);
		if(IsPublicOutsideStation(d.type))
		{
			if(publicAccess)
				continue;
			Warning(html, tally, crewAccess
					? QObject::tr("Path from %1 to the outside is passable by crew but not by passengers or guests.").arg(station)
					: QObject::tr("No path from %1 to the outside.").arg(station));
		}
		else if(publicAccess)
			Warning(html, tally, QObject::tr("%1 is accessible to passengers or guests from a hull entrance.").arg(station), true);
		else if(!crewAccess)
			Warning(html, tally, QObject::tr("No path from %1 to the outside.").arg(station));
		else
			continue;
		warned = true;
	}
	FinishSection(html, warned);

	html += QString("<b>%1</b><br>").arg(QObject::tr("Paths to Stations and Turrets from Berths"));
	warned = false;
	for(size_t i = 0; i < design.details.size(); i++)
	{
		const Detail& d = design.details[i];
		const TARGETRULE rule = Rule(d.type);
		if(rule == RuleNone)
			continue;
		double tx, ty;
		if(rule == RuleTroop || d.type == DETAILTYPE_GameTable || d.type == DETAILTYPE_GameTableTurned)
			SeatPoint(d, tx, ty);
		else
		{
			tx = d.x * GridUnit;
			ty = d.y * GridUnit;
		}
		const OldPath::Point target(tx, ty, SeatDeck(d) * DeckHeight + 0.1);
		QString station = Station(d, rooms.value(d.room), minDeck, false);
		for(int b = 0; b < berths.size(); b++)
		{
			const Detail& berth = *berths[b];
			const Room* from = rooms.value(berth.room);
			if(!ChecksBerth(rule, from->type))
				continue;
			if(!Tick(progress, maximum, done, QObject::tr("Finding paths to stations and turrets from berths...")))
				return Canceled(html);
			bool passenger = from->type == ROOMTYPE_Stateroom;
			double x = berth.x * GridUnit, y = berth.y * GridUnit;
			bool reachable = router.Reach(x, y, berth.deck, target, !passenger);
			QString place = Place(from, from->deck, minDeck);
			if(rule != RulePublic && passenger)
			{
				if(!reachable)
					continue;
				Warning(html, tally, QObject::tr("%1 is accessible to passenger berth in %2.").arg(station).arg(place), true);
			}
			else
			{
				if(reachable)
					continue;
				bool crewAccess = passenger && router.Reach(x, y, berth.deck, target, true);
				Warning(html, tally, crewAccess
						? QObject::tr("Path from berth in %1 to %2 is passable by crew but not by passengers or guests.").arg(place).arg(station)
						: QObject::tr("No path from berth in %1 to %2.").arg(place).arg(station));
			}
			warned = true;
		}
	}
	FinishSection(html, warned);
	if(progress && !progress(QObject::tr("Checking paths..."), maximum, maximum))
		return Canceled(html);
	tally.complete = true;
	return html;
}

}
