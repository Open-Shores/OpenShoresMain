// Copyright (c) 2026 OpenShores

#include "oldshipedit.h"

#include "model.h"
#include "oldbuildingedit.h"
#include "oldbuildingspots.h"
#include "oldshiptypes.h"
#include "aumath.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace OldShip
{

static const double BerthSpacing = 2.74509379;
static const double GameTableSpacing = 5.0;
static const double GameTableTurnedSpacing = 7.071;
static const double FittingSpacing = 1.0;
static const double OverlapSampleStep = 0.125;
static const double OverlapSampleStartX = 0.0613;
static const double OverlapSampleStartY = 0.0371;

static bool Inside(const Room& r, double x, double y)
{
	return WhereInRoom(r, x, y) == 2;
}

static bool IsCorner(const Room& r, int x, int y)
{
	const std::vector<FootPoint> o = RoomOutline(r);
	for(size_t i = 0; i < o.size(); i++)
		if(fabs(o[i].x - x) < .000001 && fabs(o[i].y - y) < .000001)
			return true;
	return false;
}

static bool IsMarker(int t)
{
	return t == DETAILTYPE_PivotPoint || t == DETAILTYPE_ContrailEmitter || t == DETAILTYPE_WeaponEmitter;
}

static double Spacing(int t)
{
	if(t == DETAILTYPE_GameTable) return GameTableSpacing;
	if(t == DETAILTYPE_GameTableTurned) return GameTableTurnedSpacing;
	if(t == DETAILTYPE_NavigatorStation || t == DETAILTYPE_DoubleBerth || t == DETAILTYPE_MedicStation
			|| t == DETAILTYPE_EngineerStation || t == DETAILTYPE_FireControlStation || t == DETAILTYPE_SurgeryUnit
			|| t == DETAILTYPE_Helm || t == DETAILTYPE_PowerRelayStation || t == DETAILTYPE_SensorStation
			|| t == DETAILTYPE_ShieldStation || t == DETAILTYPE_TransporterStation
			|| (t >= DETAILTYPE_DoubleBerthTurned && t <= DETAILTYPE_DoubleBerthLast)
			|| (t >= DETAILTYPE_SingleBerth && t <= DETAILTYPE_CaptainsChair))
		return BerthSpacing;
	if(t == DETAILTYPE_ManeuverDrive || t == DETAILTYPE_PowerPlant || t == DETAILTYPE_Sensors || t == DETAILTYPE_Shields
			|| (t >= DETAILTYPE_TransporterPad && t <= DETAILTYPE_FtlDrive)
			|| (t >= DETAILTYPE_LifeSupport && t <= DETAILTYPE_TurretSideLast)
			|| (t >= DETAILTYPE_FlagPole && t <= DETAILTYPE_LightPole))
		return FittingSpacing;
	return 0.0;
}

static void Spacing(const Detail& d, double& sx, double& sy)
{
	sx = sy = Spacing(d.type);
	if(DetailType::IsVehicleLoc(d.type))
	{
		double halfLength, halfWidth;
		VehicleHalfSize(d.extra, halfLength, halfWidth);
		double a = DetailType::Rotation(d.type);
		sx = fabs(halfLength * cos(a)) + fabs(halfWidth * sin(a));
		sy = fabs(halfLength * sin(a)) + fabs(halfWidth * cos(a));
	}
}

static std::vector<FootPoint> Placed(const std::vector<FootPoint>& footprint, const Detail& d)
{
	std::vector<FootPoint> out(footprint);
	for(size_t i = 0; i < out.size(); i++)
	{
		out[i].x += d.x;
		out[i].y += d.y;
	}
	return out;
}

static bool FootprintsOverlap(const std::vector<FootPoint>& a, const std::vector<FootPoint>& b)
{
	if(a.size() < 3 || b.size() < 3)
		return false;
	double x0 = a[0].x, x1 = a[0].x, y0 = a[0].y, y1 = a[0].y;
	for(size_t i = 1; i < a.size(); i++)
	{
		x0 = MIN(a[i].x, x0); x1 = MAX(a[i].x, x1);
		y0 = MIN(a[i].y, y0); y1 = MAX(a[i].y, y1);
	}
	for(double x = x0 + OverlapSampleStartX; x < x1; x += OverlapSampleStep)
		for(double y = y0 + OverlapSampleStartY; y < y1; y += OverlapSampleStep)
			if(PointInFootprint(a, x, y, false) && PointInFootprint(b, x, y, false))
				return true;
	return false;
}

static bool MayBeOnWall(int t)
{
	return FillsArea(t) || t == DETAILTYPE_WeaponEmitter;
}

bool FillsArea(int t)
{
	return t == DETAILTYPE_ManeuverDrive || t == DETAILTYPE_PowerPlant || t == DETAILTYPE_Sensors || t == DETAILTYPE_Shields
			|| t == DETAILTYPE_WeaponSystem;
}

bool Editor::CanPlace(int t)
{
	const DetailTypeInfo* info = DetailTypeInfoOf(t);
	if(!info)
		return false;
	return info->placement != PLACE_OutsideDeck0;
}

int Editor::NextDetailId() const
{
	int32_t top = 0;
	for(size_t i = 0; i < m.details.size(); i++)
		top = MAX(m.details[i].id, top);
	return top + 1;
}

bool Editor::IsDetailValid(const Detail& d, int self, int& type, int& room, std::string& reason) const
{
	type = d.type;
	room = d.room;
	const DetailTypeInfo* info = DetailTypeInfoOf(d.type);
	if(d.deck < -DeckLimit || d.deck > DeckLimit)
	{
		reason = "There is no such deck.";
		return false;
	}
	if(d.x < -GridLimit || d.x > GridLimit || d.y < -GridLimit || d.y > GridLimit)
	{
		reason = "That is beyond the edge of the design grid.";
		return false;
	}
	if(IsSpot(d.type))
		return IsSpotValid(d, self, room, reason);
	if(!info)
	{
		reason = "There is no such kind of equipment.";
		return false;
	}
	int place = info->placement;
	const std::string name = DetailName(d.type);
	const char* outsideWall = b ? "an outside wall" : "a hull wall";

	if(place == PLACE_Extents)
	{
		if(m.rooms.empty())
		{
			reason = "The design has no rooms yet.";
			return false;
		}
		int minX = 0, maxX = 0, minY = 0, maxY = 0, minDeck = 0, maxDeck = 0;
		bool first = true;
		for(size_t i = 0; i < m.rooms.size(); i++)
			for(size_t k = 0; k < m.rooms[i].points.size(); k++)
			{
				const GridPoint& p = m.rooms[i].points[k];
				if(first)
				{
					minX = maxX = p.x; minY = maxY = p.y; minDeck = maxDeck = m.rooms[i].deck;
					first = false;
				}
				minX = MIN(p.x, minX); maxX = MAX(p.x, maxX);
				minY = MIN(p.y, minY); maxY = MAX(p.y, maxY);
				minDeck = MIN(m.rooms[i].deck, minDeck); maxDeck = MAX(m.rooms[i].deck, maxDeck);
			}
		if(first || d.x < minX || d.x > maxX || d.y < minY || d.y > maxY || d.deck < minDeck || d.deck > maxDeck)
		{
			reason = "The " + name + " must be within the rooms.";
			return false;
		}
		room = 0;
		return true;
	}

	if(place == PLACE_Stairs)
	{
		const std::vector<FootPoint> points = StairTestPoints(d.type);
		if(points.size() != 7)
		{
			reason = "There is no such kind of stairs.";
			return false;
		}
		std::vector<size_t> rooms;
		for(size_t i = 0; i < m.rooms.size(); i++)
		{
			const Room& r = m.rooms[i];
			if(r.deck != d.deck)
				continue;
			int where = WhereInRoom(r, d.x + points[0].x, d.y + points[0].y);
			bool inside = where == 2;
			if(!where)
				continue;
			bool closed = r.type == ROOMTYPE_FuelCell || IsRoofType(r.type);
			if(inside && closed)
			{
				reason = b ? "Stairs cannot be in liquid storage or in a roof." : "Stairs cannot be in a fuel cell.";
				return false;
			}
			if(!closed)
				rooms.push_back(i);
		}
		if(rooms.empty())
		{
			reason = "The stairs must be in a room.";
			return false;
		}
		for(size_t k = 1; k < points.size(); k++)
		{
			bool found = false;
			for(size_t i = 0; i < rooms.size() && !found; i++)
				found = WhereInRoom(m.rooms[rooms[i]], d.x + points[k].x, d.y + points[k].y) != 0;
			if(!found)
			{
				reason = "The stairs would reach through a wall.";
				return false;
			}
		}
		return true;
	}

	int count = 0;
	for(size_t i = 0; i < m.rooms.size(); i++)
	{
		const Room& r = m.rooms[i];
		if(r.deck != d.deck)
			continue;
		int where = WhereInRoom(r, d.x, d.y);
		bool inside = where == 2;
		bool onWall = where == 1;
		if(!inside && !onWall)
			continue;

		if(r.type == ROOMTYPE_Bridge && !info->okOnBridge)
		{
			reason = "The " + name + (b ? " cannot be in the command center." : " cannot be on the bridge.");
			return false;
		}

		if(place == PLACE_Berth)
		{
			if(count)
			{
				reason = "The " + name + " cannot be in two rooms at once.";
				return false;
			}
			if(r.type != ROOMTYPE_Barracks && r.type != ROOMTYPE_OfficerCabin && r.type != ROOMTYPE_CrewCabin
					&& r.type != ROOMTYPE_Stateroom)
			{
				reason = "The " + name + " must be in a barracks, cabin or stateroom.";
				return false;
			}
			if(onWall)
			{
				reason = "The " + name + " cannot be on a wall.";
				return false;
			}
			if(DetailType::IsBerth(d.type))
			{
				static const double h = 0.70710678118654752;
				static const double step[8][2] = { { 1, 0 }, { h, h }, { 0, 1 }, { -h, h }, { -1, 0 }, { -h, -h }, { 0, -1 }, { h, -h } };
				int turn = (int)floor(DetailType::Rotation(d.type) / (Pi / 4) + 0.5) & 7;
				if(!Inside(r, d.x + step[turn][0], d.y + step[turn][1]))
				{
					reason = "The " + name + " doesn't fit in the room.";
					return false;
				}
			}
		}
		else if(place == PLACE_HullWall)
		{
			if(r.type == ROOMTYPE_FuelCell)
			{
				reason = "The " + name + " cannot be in a fuel cell.";
				return false;
			}
			if(count)
			{
				reason = "The " + name + " must be on " + outsideWall + ".";
				return false;
			}
			if(!onWall)
			{
				reason = "The " + name + " must be on " + outsideWall + ".";
				return false;
			}
			if(IsCorner(r, d.x, d.y))
			{
				reason = "The " + name + " cannot be on a corner.";
				return false;
			}
			if(DetailType::IsWallTurret(d.type))
			{
				double nx = 0, ny = 0;
				const std::vector<FootPoint> o = RoomOutline(r);
				size_t n = o.size();
				for(size_t k = 0; k < n; k++)
				{
					const FootPoint& p = o[k];
					const FootPoint& q = o[(k + 1) % n];
					double cross = (q.x - p.x) * (d.y - p.y) - (q.y - p.y) * (d.x - p.x);
					if(fabs(cross) < .000001 && d.x >= MIN(q.x, p.x) - .000001 && d.x <= MAX(q.x, p.x) + .000001
							&& d.y >= MIN(q.y, p.y) - .000001 && d.y <= MAX(q.y, p.y) + .000001)
					{
						double len = sqrt((q.x - p.x) * (q.x - p.x) + (q.y - p.y) * (q.y - p.y));
						nx = -(q.y - p.y) / len;
						ny = (q.x - p.x) / len;
						break;
					}
				}
				if(Inside(r, d.x + nx * 0.25, d.y + ny * 0.25))
				{
					nx = -nx;
					ny = -ny;
				}
				double angle = atan2(ny, nx);
				if(angle < 0)
					angle += 2 * Pi;
				static const int variant[DetailTurns] = { DETAILTYPE_TurretSide, DETAILTYPE_TurretSideTurned,
						DETAILTYPE_TurretSideTurned + 1, DETAILTYPE_TurretSideTurned + 2, DETAILTYPE_TurretSideTurned + 3,
						DETAILTYPE_TurretSideTurned + 4, DETAILTYPE_TurretSideTurned + 5, DETAILTYPE_TurretSideLast };
				int sector = 0;
				while(sector < 8 && angle >= Pi / 8 + sector * Pi / 4)
					sector++;
				type = variant[sector & 7];
			}
		}
		else if(place == PLACE_InteriorWall)
		{
			if(r.type == ROOMTYPE_FuelCell)
			{
				reason = "The " + name + " cannot be in a fuel cell.";
				return false;
			}
			if(count > 1)
			{
				reason = "The " + name + " cannot be where more than two rooms meet.";
				return false;
			}
			if(!onWall)
			{
				reason = "The " + name + " must be on a wall between two rooms.";
				return false;
			}
			if(IsCorner(r, d.x, d.y))
			{
				reason = "The " + name + " cannot be on a corner.";
				return false;
			}
		}
		else if(place == PLACE_Floor || place == PLACE_FloorOrOutside || place == PLACE_HullTopBottom)
		{
			if(r.type == ROOMTYPE_FuelCell)
			{
				reason = "The " + name + " cannot be in a fuel cell.";
				return false;
			}
			if(count)
			{
				reason = "The " + name + " cannot be in two rooms at once.";
				return false;
			}
			if(onWall)
			{
				reason = "The " + name + " cannot be on a wall.";
				return false;
			}
			if(place == PLACE_HullTopBottom && DetailType::IsTurret(d.type))
				type = DETAILTYPE_TurretBottom;
		}
		else if(place == PLACE_Anywhere)
		{
			for(size_t k = 0; k < m.details.size(); k++)
			{
				const Detail& o = m.details[k];
				if((int)k != self && o.type == d.type && o.deck == d.deck && o.x == d.x && o.y == d.y)
				{
					reason = "There is a " + name + " there already.";
					code = REASON_AlreadyThere;
					return false;
				}
			}
		}
		else if(place == PLACE_OutsideDeck0)
		{
			reason = "The " + name + " cannot be in a room.";
			return false;
		}
		else
		{
			if(count)
			{
				reason = "The " + name + " cannot be in two rooms at once.";
				return false;
			}
			bool gameTable = d.type == DETAILTYPE_GameTable || d.type == DETAILTYPE_GameTableTurned;
			bool rightRoom = r.type == place
					|| (gameTable ? r.type == ROOMTYPE_Galley : (r.type == ROOMTYPE_Bridge && info->okOnBridge));
			if(!rightRoom)
			{
				const RoomTypeInfo* want = RoomTypeInfoOf(place);
				reason = "The " + name + " belongs in a " + std::string(want ? want->name : "different room") + ".";
				return false;
			}
			if(onWall && !MayBeOnWall(d.type))
			{
				reason = "The " + name + " cannot be on a wall.";
				return false;
			}
			if(d.type == DETAILTYPE_WeaponEmitter)
			{
				for(size_t k = 0; k < m.details.size(); k++)
				{
					const Detail& o = m.details[k];
					if((int)k == self || o.type != DETAILTYPE_WeaponEmitter)
						continue;
					for(size_t q = 0; q < m.rooms.size(); q++)
						if((m.rooms[q].id & 0xffff) == (o.room & 0xffff))
						{
							if(m.rooms[q].style == r.style)
							{
								reason = "Weapon bays with this number already have an emitter.";
								code = REASON_AlreadyThere;
								return false;
							}
							break;
						}
				}
			}
			else if(DetailType::IsLimitOnePerRoom(d.type))
			{
				for(size_t k = 0; k < m.details.size(); k++)
				{
					const Detail& o = m.details[k];
					if((int)k != self && o.type == d.type && o.deck == d.deck && (o.room & 0xffff) == (r.id & 0xffff))
					{
						reason = "A room can have only one " + name + ".";
						return false;
					}
				}
			}
			if(gameTable)
			{
				double h = 5.0 / GridUnit, k = 7.0710678 / GridUnit;
				const double corner[2][4][2] = { { { -h, -h }, { -h, h }, { h, h }, { h, -h } },
						{ { -k, 0 }, { 0, k }, { k, 0 }, { 0, -k } } };
				for(int c = 0; c < 4; c++)
					if(!Inside(r, d.x + corner[d.type - DETAILTYPE_GameTable][c][0],
								d.y + corner[d.type - DETAILTYPE_GameTable][c][1]))
					{
						reason = "The " + name + " doesn't fit in the room.";
						return false;
					}
			}
			if(DetailType::IsVehicleLoc(d.type))
			{
				const std::vector<FootPoint> corners = VehicleFootprint(d.type, d.extra);
				for(size_t c = 0; c < corners.size(); c++)
					if(!Inside(r, d.x + corners[c].x, d.y + corners[c].y))
					{
						reason = "The " + name + " doesn't fit in the room.";
						return false;
					}
			}
		}

		double ownX, ownY;
		Spacing(d, ownX, ownY);
		if(ownX != 0.0 && ownY != 0.0)
		{
			for(size_t k = 0; k < m.details.size(); k++)
			{
				const Detail& o = m.details[k];
				if((int)k == self || o.deck != d.deck || (o.room & 0xffff) != (r.id & 0xffff))
					continue;
				if(DetailType::IsStairs(o.type))
				{
					reason = "The " + name + " is too close to the stairs.";
					return false;
				}
				if(DetailType::IsVehicleLoc(d.type) && DetailType::IsVehicleLoc(o.type)
						&& hypot((double)(o.x - d.x), (double)(o.y - d.y)) * GridUnit < 15.0)
				{
					reason = "Parking spots must be at least 15 ft apart.";
					return false;
				}
				double otherX, otherY;
				Spacing(o, otherX, otherY);
				if(otherX == 0.0 && otherY == 0.0)
					continue;
				if(fabs((double)(o.x - d.x)) * GridUnit < ownX + otherX && fabs((double)(o.y - d.y)) * GridUnit < ownY + otherY)
				{
					reason = "The " + name + " is too close to other equipment.";
					return false;
				}
			}
		}

		room = r.id;
		count++;
	}

	if(place == PLACE_Floor || place == PLACE_HullTopBottom)
	{
		int below = 0;
		for(size_t i = 0; i < m.rooms.size(); i++)
		{
			const Room& r = m.rooms[i];
			if(r.deck != d.deck - 1)
				continue;
			int where = WhereInRoom(r, d.x, d.y);
			if(where == 1)
			{
				reason = "The " + name + " cannot be above a wall.";
				return false;
			}
			if(where != 2)
				continue;
			if(r.type == ROOMTYPE_FuelCell)
			{
				reason = "The " + name + " cannot be above a fuel cell.";
				return false;
			}
			if(below)
			{
				reason = "The " + name + " cannot be above more than one room.";
				return false;
			}
			if(count == 0)
			{
				if(DetailType::IsTurret(d.type))
					type = DETAILTYPE_TurretTop;
				room = r.id;
			}
			below++;
			count++;
		}
		if(count == 0)
		{
			reason = "The " + name + " must be in or above a room.";
			return false;
		}
		if(b && place == PLACE_HullTopBottom && (d.deck < -1 || (d.deck < 1 && below == 0)))
		{
			reason = "The " + name + " must be above the ground.";
			return false;
		}
		if(place == PLACE_Floor && count != 2)
		{
			reason = "The " + name + " must have a room above and a room below.";
			return false;
		}
		if(place == PLACE_HullTopBottom && count != 1)
		{
			reason = "The " + name + (b ? " must be in an outside wall of the building." : " must be in a hull wall.");
			return false;
		}
		return true;
	}

	if(place == PLACE_OutsideDeck0 && d.deck != 0)
	{
		reason = "The " + name + " must be on story 0.";
		return false;
	}
	if(count == 0)
	{
		if(!b || (place != PLACE_FloorOrOutside && place != PLACE_OutsideDeck0))
		{
			reason = "The " + name + (b ? " cannot be outside the building." : " cannot be outside the ship.");
			return false;
		}
		if(d.deck != 0)
		{
			reason = "The " + name + " must be on story 0.";
			return false;
		}
		room = 0;
	}
	if(b && d.deck < 0 && DetailType::IsHullOpening(d.type))
	{
		reason = "The " + name + " cannot be below the ground.";
		return false;
	}
	if(count == 0)
		return true;
	if(place == PLACE_InteriorWall && count != 2)
	{
		reason = "The " + name + " must be on a wall between two rooms.";
		return false;
	}
	if(place == PLACE_HullWall && count != 1)
	{
		reason = "The " + name + " must be on " + outsideWall + ".";
		return false;
	}
	return true;
}

bool Editor::IsPlacementValid(const Detail& d, int& type, int& room, std::string& reason) const
{
	if(DetailType::IsStairs(d.type) && !StairOnTiles(d.type, d.x, d.y))
	{
		type = d.type;
		room = d.room;
		reason = "Stairs must be placed on whole tiles.";
		return false;
	}
	return IsDetailValid(d, -1, type, room, reason);
}

int Editor::PlaceDetail(Detail d, std::string& reason)
{
	int dt = d.type;
	std::vector<size_t> replaced;
	if(DetailType::IsStairs(dt))
	{
		const std::vector<FootPoint> floor = Placed(StairFootprint(dt), d);
		for(size_t i = 0; i < m.details.size(); i++)
		{
			const Detail& o = m.details[i];
			if(o.deck != d.deck || IsMarker(o.type))
				continue;
			bool goes = false;
			if(DetailType::IsStairs(o.type))
			{
				if(o.type == dt && o.x == d.x && o.y == d.y)
				{
					reason = "There are stairs there already.";
					code = REASON_AlreadyThere;
					return -1;
				}
				goes = FootprintsOverlap(floor, Placed(StairFootprint(o.type), o));
			}
			else
				goes = PointInFootprint(floor, o.x, o.y, !DetailType::CanBeOnStairEdge(o.type));
			if(goes)
				replaced.push_back(i);
		}
	}
	else if(!IsMarker(dt))
	{
		for(size_t i = 0; i < m.details.size(); i++)
		{
			const Detail& o = m.details[i];
			if(o.deck != d.deck || IsMarker(o.type))
				continue;
			if(DetailType::IsStairs(o.type))
			{
				if(PointInFootprint(Placed(StairFootprint(o.type), o), d.x, d.y, !DetailType::CanBeOnStairEdge(dt)))
				{
					reason = "There are stairs there.";
					return -1;
				}
			}
			else if(o.x == d.x && o.y == d.y)
			{
				if(o.type == dt)
				{
					const DetailTypeInfo* info = DetailTypeInfoOf(dt);
					reason = "There is a " + std::string(info ? info->name : "piece of equipment") + " there already.";
					code = REASON_AlreadyThere;
					return -1;
				}
				if(replaced.empty())
					replaced.push_back(i);
			}
		}
	}

	const std::vector<Detail> before(m.details);
	for(size_t i = replaced.size(); i > 0; i--)
		m.details.erase(m.details.begin() + replaced[i - 1]);
	int type, room;
	if(!IsPlacementValid(d, type, room, reason))
	{
		m.details = before;
		return -1;
	}
	if(dt == DETAILTYPE_PivotPoint || (b && (dt == DETAILTYPE_FlagPole || dt == DETAILTYPE_LightPole)))
	{
		for(size_t i = m.details.size(); i > 0; i--)
			if(m.details[i - 1].type == dt)
				m.details.erase(m.details.begin() + (i - 1));
	}
	d.type = type;
	d.room = room;
	d.id = NextDetailId();
	m.details.push_back(d);
	return (int)m.details.size() - 1;
}

bool Editor::AddDetail(int deck, double gx, double gy, int detailType, int brush, std::string& reason, int commodity)
{
	code = REASON_Other;
	if(!CanPlaceHere(detailType))
	{
		reason = b ? "Buildings do not have this kind of equipment." : "This kind of equipment is not for spacecraft.";
		return false;
	}
	Detail d;
	d.deck = deck;
	d.type = detailType;
	d.flag = false;
	d.design = m.id;
	d.id = 0;
	d.x = (int)floor(gx + 0.5);
	d.y = (int)floor(gy + 0.5);
	if(DetailType::IsStairs(detailType))
		StairSnap(detailType, gx, gy, d.x, d.y);
	d.room = 0;
	d.extra = commodity;
	if(b && !IsSpot(detailType) && !b->ValidGrid(d.x, d.y, deck))
	{
		reason = "That is beyond the edge of the building site.";
		return false;
	}

	if(detailType == DETAILTYPE_ContrailEmitter)
	{
		int emitters = 0;
		for(size_t i = 0; i < m.details.size(); i++)
			if(m.details[i].type == DETAILTYPE_ContrailEmitter)
				emitters++;
		if(emitters >= ContrailEmittersMax)
		{
			reason = "The design has the most contrail emitters allowed.";
			return false;
		}
	}

	int at = PlaceDetail(d, reason);
	if(at < 0)
		return false;
	int room = m.details[at].room;

	if(brush > 0 && FillsArea(detailType))
	{
		if(brush > BrushMax)
			brush = BrushMax;
		int roomAt = -1;
		for(size_t i = 0; i < m.rooms.size(); i++)
			if(m.rooms[i].deck == deck && (m.rooms[i].id & 0xffff) == (room & 0xffff))
				roomAt = (int)i;
		if(roomAt >= 0)
		{
			const std::vector<GridPoint> outline = m.rooms[roomAt].points;
			for(int i = -brush; i <= brush; i++)
				for(int j = -brush; j <= brush; j++)
				{
					if((i == 0 && j == 0) || !PointInOutline(outline, d.x + i, d.y + j, true))
						continue;
					Detail more(d);
					more.x = d.x + i;
					more.y = d.y + j;
					std::string ignored;
					PlaceDetail(more, ignored);
				}
		}
	}
	code = REASON_Other;
	return true;
}

bool Editor::EraseDetail(int deck, double gx, double gy, int brush, std::string& reason)
{
	int x = (int)floor(gx + 0.5), y = (int)floor(gy + 0.5);
	int type = -1;
	for(size_t i = 0; i < m.details.size(); i++)
		if(m.details[i].deck == deck && m.details[i].x == x && m.details[i].y == y)
		{
			type = m.details[i].type;
			m.details.erase(m.details.begin() + i);
			break;
		}
	if(type < 0)
	{
		for(size_t i = 0; i < m.details.size() && type < 0; i++)
		{
			const Detail& o = m.details[i];
			if(o.deck == deck && DetailType::IsStairs(o.type) && PointInFootprint(Placed(StairFootprint(o.type), o), gx, gy, true))
			{
				type = o.type;
				m.details.erase(m.details.begin() + i);
				brush = 0;
			}
		}
	}
	if(type < 0)
	{
		for(size_t i = 0; i < m.details.size() && type < 0; i++)
		{
			const Detail& o = m.details[i];
			if(o.deck == deck && IsSpot(o.type) && PointInFootprint(Placed(SpotFootprint(o.type), o), gx, gy, true))
			{
				type = o.type;
				m.details.erase(m.details.begin() + i);
				brush = 0;
			}
		}
	}
	if(type < 0)
	{
		reason = "There is no equipment there to erase.";
		return false;
	}
	if(brush > 0)
	{
		if(brush > BrushMax)
			brush = BrushMax;
		for(size_t i = m.details.size(); i > 0; i--)
		{
			const Detail& o = m.details[i - 1];
			if(o.deck == deck && o.type == type && abs(o.x - x) <= brush && abs(o.y - y) <= brush)
				m.details.erase(m.details.begin() + (i - 1));
		}
	}
	return true;
}

int Editor::VerifyDetails()
{
	int removed = 0;
	for(size_t i = 0; i < m.details.size(); )
	{
		int type, room;
		std::string reason;
		if(IsDetailValid(m.details[i], (int)i, type, room, reason))
		{
			m.details[i].type = type;
			m.details[i].room = room;
			i++;
		}
		else
		{
			m.details.erase(m.details.begin() + i);
			removed++;
		}
	}
	return removed;
}

bool Editor::IsSpotValid(const Detail& d, int self, int& room, std::string& reason) const
{
	room = 0;
	if(!b)
	{
		reason = "Parking spots are for buildings.";
		return false;
	}
	SpotKind kind = SpotKindOf(d.type);
	const std::vector<FootPoint> spot = Placed(SpotFootprint(d.type), d);

	bool inGarage = false;
	if(kind == Spot_Ground)
		for(size_t i = 0; i < m.rooms.size() && !inGarage; i++)
		{
			const Room& r = m.rooms[i];
			if(r.deck != d.deck || r.type != ROOMTYPE_VehicleBay)
				continue;
			const std::vector<FootPoint> o = RoomOutline(r);
			bool inside = true;
			for(size_t k = 0; k < spot.size() && inside; k++)
				inside = PointInFootprint(o, spot[k].x, spot[k].y, true);
			if(inside)
			{
				inGarage = true;
				room = r.id;
			}
		}

	if(!inGarage)
	{
		if(d.deck != 0)
		{
			reason = kind == Spot_Ground ? "Ground vehicles park on story 0 or in a garage." : "Parking spots must be on story 0.";
			return false;
		}
		for(size_t i = 0; i < m.rooms.size(); i++)
		{
			const Room& r = m.rooms[i];
			if(r.deck != 0 || IsRoofType(r.type))
				continue;
			const std::vector<FootPoint> o = RoomOutline(r);
			bool covers = FootprintsOverlap(spot, o);
			for(size_t k = 0; k < o.size() && !covers; k++)
				covers = PointInFootprint(spot, o[k].x, o[k].y, false);
			for(size_t k = 0; k < spot.size() && !covers; k++)
				covers = PointInFootprint(o, spot[k].x, spot[k].y, false);
			if(covers)
			{
				reason = "The parking spot overlaps the building.";
				return false;
			}
		}
		bool coastal = BuildingIsCoastal(b->industry);
		if(kind == Spot_Water && !coastal)
		{
			reason = "Only coastal buildings have water vehicle spots.";
			return false;
		}
		for(size_t k = 0; k < spot.size(); k++)
		{
			if(kind == Spot_Water && spot[k].y <= 0)
			{
				reason = "Water vehicle spots must be on the water side of the site.";
				return false;
			}
			if(kind != Spot_Water && coastal && spot[k].y > 0)
			{
				reason = "This kind of spot must be on the land side of the site.";
				return false;
			}
		}
	}

	for(size_t i = 0; i < m.details.size(); i++)
	{
		const Detail& o = m.details[i];
		if((int)i == self || o.deck != d.deck || !IsSpot(o.type))
			continue;
		const std::vector<FootPoint> other = Placed(SpotFootprint(o.type), o);
		bool overlap = FootprintsOverlap(spot, other);
		for(size_t k = 0; k < other.size() && !overlap; k++)
			overlap = PointInFootprint(spot, other[k].x, other[k].y, false);
		for(size_t k = 0; k < spot.size() && !overlap; k++)
			overlap = PointInFootprint(other, spot[k].x, spot[k].y, false);
		if(overlap)
		{
			reason = "The parking spot overlaps another one.";
			return false;
		}
	}
	return true;
}

}
