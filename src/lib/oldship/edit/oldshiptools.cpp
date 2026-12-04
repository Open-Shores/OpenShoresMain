// Copyright (c) 2026 OpenShores

#include "oldshiptools.h"

#include "model.h"
#include "oldbuildingedit.h"
#include "oldbuildingspots.h"
#include "oldshiptypes.h"
#include "oldshipview.h"
#include "aumath.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>

namespace OldShip
{

static const double OctagonCornerShare = 0.293;

static int MirrorKey(int deck, int roomType, int roomNumber)
{
	return ((deck + 64) << 16) | ((roomType & 255) << 8) | (roomNumber & 255);
}

struct Signature
{
	double				mx, my;
	std::vector<Vec3>	points;
};

static Signature GetSignature(const std::vector<Vec3>& lines, bool flip, bool turn)
{
	Signature s;
	s.mx = s.my = 1000000000.;
	for(size_t i = 0; i < lines.size(); i++)
	{
		Vec3 p(lines[i]);
		if(turn)
		{
			p.x = lines[i].y;
			p.y = -lines[i].x;
		}
		if(flip)
			p.x = -p.x;
		s.mx = MIN(p.x, s.mx);
		s.my = MIN(p.y, s.my);
		s.points.push_back(p);
	}
	for(size_t i = 0; i < s.points.size(); i++)
	{
		s.points[i].x -= s.mx;
		s.points[i].y -= s.my;
	}
	return s;
}

static bool Covers(const std::vector<Vec3>& a, const std::vector<Vec3>& b)
{
	for(size_t i = 0; i < a.size(); i++)
	{
		bool found = false;
		for(size_t k = 0; k < b.size() && !found; k++)
			found = fabs(a[i].x - b[k].x) < 0.03 && fabs(a[i].y - b[k].y) < 0.03 && fabs(a[i].z - b[k].z) < 0.03;
		if(!found)
			return false;
	}
	return true;
}

static bool SameShape(const Signature& a, const Signature& b)
{
	return !a.points.empty() && !b.points.empty() && Covers(a.points, b.points) && Covers(b.points, a.points);
}

static std::vector<Vec3> DetailShape(int detailType, int commodity)
{
	std::vector<Vec3> lines;
	if(DetailType::IsStairs(detailType))
		StairFigure(detailType, lines);
	else
		ToolGhost(detailType, false, 0, lines, commodity);
	return lines;
}

static DetailTwin FindTwin(int detailType, int commodity, bool flip)
{
	static std::map<std::pair<int, int>, DetailTwin> memo[2];
	const std::pair<int, int> key(detailType, commodity);
	std::map<std::pair<int, int>, DetailTwin>::const_iterator known = memo[flip ? 1 : 0].find(key);
	if(known != memo[flip ? 1 : 0].end())
		return known->second;

	DetailTwin twin;
	twin.type = detailType;
	twin.dx = twin.dy = 0;
	int base = DetailBase(detailType);
	const int* family = DetailFamily(base);
	if(family)
	{
		std::vector<int> candidates(family, family + DetailTurns);
		if(flip)
		{
			int hand = base == DETAILTYPE_StairsTurnLeft ? DETAILTYPE_StairsTurnRight
					: base == DETAILTYPE_StairsTurnRight ? DETAILTYPE_StairsTurnLeft
					: base == DETAILTYPE_StairsUTurnLeft ? DETAILTYPE_StairsUTurnRight
					: base == DETAILTYPE_StairsUTurnRight ? DETAILTYPE_StairsUTurnLeft : 0;
			if(hand)
				candidates.insert(candidates.end(), DetailFamily(hand), DetailFamily(hand) + DetailTurns);
		}
		const Signature source = GetSignature(DetailShape(detailType, commodity), flip, !flip);
		for(size_t i = 0; i < candidates.size(); i++)
		{
			const Signature s = GetSignature(DetailShape(candidates[i], commodity), false, false);
			if(SameShape(s, source))
			{
				twin.type = candidates[i];
				twin.dx = (source.mx - s.mx) / GridUnit;
				twin.dy = (source.my - s.my) / GridUnit;
				break;
			}
		}
	}
	memo[flip ? 1 : 0][key] = twin;
	return twin;
}

static std::vector<GridPoint> Shifted(const std::vector<GridPoint>& points, int dx, int dy, bool flip)
{
	std::vector<GridPoint> out;
	if(flip)
		for(size_t i = points.size(); i-- > 0;)
			out.push_back(Pt(-points[i].x + dx, points[i].y + dy));
	else
		for(size_t i = 0; i < points.size(); i++)
			out.push_back(Pt(points[i].x + dx, points[i].y + dy));
	return out;
}

static bool BeyondGrid(const std::vector<GridPoint>& points)
{
	for(size_t i = 0; i < points.size(); i++)
		if(abs(points[i].x) > GridLimit || abs(points[i].y) > GridLimit)
			return true;
	return false;
}

static std::string OutlineKey(const std::vector<GridPoint>& points, bool flip)
{
	std::vector<std::pair<int, int> > v;
	for(size_t i = 0; i < points.size(); i++)
		v.push_back(std::make_pair(flip ? -points[i].x : points[i].x, points[i].y));
	std::sort(v.begin(), v.end());
	std::string key;
	char one[40];
	for(size_t i = 0; i < v.size(); i++)
	{
		snprintf(one, sizeof(one), "%d,%d;", v[i].first, v[i].second);
		key += one;
	}
	return key;
}

static std::string SpotKey(int type, double x, double y)
{
	char key[64];
	snprintf(key, sizeof(key), "%d@%ld,%ld", type, lround(x * 4), lround(y * 4));
	return key;
}

static bool OwnsDetail(const Room& room, const Detail& detail)
{
	if(detail.deck != room.deck)
		return false;
	if(detail.room & 0xffff)
		return (room.id & 0xffff) == (detail.room & 0xffff);
	double x = detail.x, y = detail.y;
	if(DetailType::IsStairs(detail.type))
	{
		const std::vector<FootPoint> floor = StairFootprint(detail.type);
		double sx = 0, sy = 0;
		for(size_t i = 0; i < floor.size(); i++)
		{
			sx += floor[i].x;
			sy += floor[i].y;
		}
		if(!floor.empty())
		{
			x += sx / floor.size();
			y += sy / floor.size();
		}
	}
	return WhereInRoom(room, x, y) == 2;
}

std::vector<GridPoint> BoxOutline(int i0, int j0, int i1, int j1, int cut)
{
	int x0 = MIN(i1, i0) * 2, x1 = (MAX(i1, i0) + 1) * 2;
	int y0 = MIN(j1, j0) * 2, y1 = (MAX(j1, j0) + 1) * 2;
	int c = 2 * MIN(MIN((y1 - y0) / 2, (x1 - x0) / 2) / 2, MAX(0, cut));
	std::vector<GridPoint> out;
	if(!c)
	{
		out.push_back(Pt(x0, y0));
		out.push_back(Pt(x0, y1));
		out.push_back(Pt(x1, y1));
		out.push_back(Pt(x1, y0));
		return out;
	}
	const GridPoint raw[8] = { Pt(x0 + c, y0), Pt(x0, y0 + c), Pt(x0, y1 - c), Pt(x0 + c, y1), Pt(x1 - c, y1), Pt(x1, y1 - c),
			Pt(x1, y0 + c), Pt(x1 - c, y0) };
	for(int i = 0; i < 8; i++)
	{
		const GridPoint& next = raw[(i + 1) % 8];
		if(raw[i].x != next.x || raw[i].y != next.y)
			out.push_back(raw[i]);
	}
	return out;
}

int RoundCut(int cellsWide, int cellsLong)
{
	return MAX((int)floor(MIN(cellsLong, cellsWide) * OctagonCornerShare + 0.5), 1);
}

std::vector<GridPoint> MirrorOutline(const std::vector<GridPoint>& outline)
{
	return Shifted(outline, 0, 0, true);
}

bool SameOutline(const std::vector<GridPoint>& a, const std::vector<GridPoint>& b)
{
	return a.size() == b.size() && OutlineKey(a, false) == OutlineKey(b, false);
}

bool RoomInsidePoint(const Room& room, double& gx, double& gy)
{
	if(room.points.empty())
		return false;
	int x0 = room.points[0].x, x1 = x0, y0 = room.points[0].y, y1 = y0;
	for(size_t i = 1; i < room.points.size(); i++)
	{
		x0 = MIN(room.points[i].x, x0);
		x1 = MAX(room.points[i].x, x1);
		y0 = MIN(room.points[i].y, y0);
		y1 = MAX(room.points[i].y, y1);
	}
	static const double spot[4][2] = { { 1, 1.0 / 3 }, { 1.0 / 3, 1 }, { 1, 5.0 / 3 }, { 5.0 / 3, 1 } };
	for(int x = (int)floor(x0 / 2.0) * 2; x < x1; x += 2)
		for(int y = (int)floor(y0 / 2.0) * 2; y < y1; y += 2)
			for(int k = 0; k < 4; k++)
				if(WhereInRoom(room, x + spot[k][0], y + spot[k][1]) == 2)
				{
					gx = x + spot[k][0];
					gy = y + spot[k][1];
					return true;
				}
	gx = room.points[0].x;
	gy = room.points[0].y;
	return false;
}

const int* DetailFamily(int baseType)
{
	static const int singleBerth[8] = { DETAILTYPE_SingleBerth, DETAILTYPE_SingleBerth + 1, DETAILTYPE_SingleBerth + 2,
			DETAILTYPE_SingleBerth + 3, DETAILTYPE_SingleBerth + 4, DETAILTYPE_SingleBerth + 5,
			DETAILTYPE_SingleBerth + 6, DETAILTYPE_SingleBerthLast };
	static const int doubleBerth[8] = { DETAILTYPE_DoubleBerth, DETAILTYPE_DoubleBerthTurned,
			DETAILTYPE_DoubleBerthTurned + 1, DETAILTYPE_DoubleBerthTurned + 2, DETAILTYPE_DoubleBerthTurned + 3,
			DETAILTYPE_DoubleBerthTurned + 4, DETAILTYPE_DoubleBerthTurned + 5, DETAILTYPE_DoubleBerthLast };
	static const int hatch[8] = { DETAILTYPE_Hatch, DETAILTYPE_HatchTurned, DETAILTYPE_HatchTurned + 1,
			DETAILTYPE_HatchTurned + 2, DETAILTYPE_HatchTurned + 3, DETAILTYPE_HatchTurned + 4,
			DETAILTYPE_HatchTurned + 5, DETAILTYPE_HatchLast };
	static const int crewHatch[8] = { DETAILTYPE_CrewHatch, DETAILTYPE_CrewHatchTurned, DETAILTYPE_CrewHatchTurned + 1,
			DETAILTYPE_CrewHatchTurned + 2, DETAILTYPE_CrewHatchTurned + 3, DETAILTYPE_CrewHatchTurned + 4,
			DETAILTYPE_CrewHatchTurned + 5, DETAILTYPE_CrewHatchLast };
	static const int hullHatch[8] = { DETAILTYPE_HullHatch, DETAILTYPE_HullHatchTurned, DETAILTYPE_HullHatchTurned + 1,
			DETAILTYPE_HullHatchTurned + 2, DETAILTYPE_HullHatchTurned + 3, DETAILTYPE_HullHatchTurned + 4,
			DETAILTYPE_HullHatchTurned + 5, DETAILTYPE_HullHatchLast };
	static const int gameTable[8] = { DETAILTYPE_GameTable, DETAILTYPE_GameTableTurned, DETAILTYPE_GameTable,
			DETAILTYPE_GameTableTurned, DETAILTYPE_GameTable, DETAILTYPE_GameTableTurned, DETAILTYPE_GameTable,
			DETAILTYPE_GameTableTurned };
	static const int stairsStraight[8] = { DETAILTYPE_StairsStraight, DETAILTYPE_StairsStraight + 1,
			DETAILTYPE_StairsStraight + 2, DETAILTYPE_StairsStraight + 3, DETAILTYPE_StairsStraight + 4,
			DETAILTYPE_StairsStraight + 5, DETAILTYPE_StairsStraight + 6, DETAILTYPE_StairsStraightLast };
	static const int stairsTurnLeft[8] = { DETAILTYPE_StairsTurnLeft, DETAILTYPE_StairsTurnLeft + 1,
			DETAILTYPE_StairsTurnLeft + 2, DETAILTYPE_StairsTurnLeft + 3, DETAILTYPE_StairsTurnLeft + 4,
			DETAILTYPE_StairsTurnLeft + 5, DETAILTYPE_StairsTurnLeft + 6, DETAILTYPE_StairsTurnLeftLast };
	static const int stairsTurnRight[8] = { DETAILTYPE_StairsTurnRight, DETAILTYPE_StairsTurnRight + 1,
			DETAILTYPE_StairsTurnRight + 2, DETAILTYPE_StairsTurnRight + 3, DETAILTYPE_StairsTurnRight + 4,
			DETAILTYPE_StairsTurnRight + 5, DETAILTYPE_StairsTurnRight + 6, DETAILTYPE_StairsTurnRightLast };
	static const int stairsUTurnLeft[8] = { DETAILTYPE_StairsUTurnLeft, DETAILTYPE_StairsUTurnLeft + 1,
			DETAILTYPE_StairsUTurnLeft + 2, DETAILTYPE_StairsUTurnLeft + 3, DETAILTYPE_StairsUTurnLeft + 4,
			DETAILTYPE_StairsUTurnLeft + 5, DETAILTYPE_StairsUTurnLeft + 6, DETAILTYPE_StairsUTurnLeftLast };
	static const int stairsUTurnRight[8] = { DETAILTYPE_StairsUTurnRight, DETAILTYPE_StairsUTurnRight + 1,
			DETAILTYPE_StairsUTurnRight + 2, DETAILTYPE_StairsUTurnRight + 3, DETAILTYPE_StairsUTurnRight + 4,
			DETAILTYPE_StairsUTurnRight + 5, DETAILTYPE_StairsUTurnRight + 6, DETAILTYPE_StairsUTurnRightLast };
	static const int vehicleLoc[8] = { DETAILTYPE_VehicleLoc, DETAILTYPE_VehicleLoc + 1, DETAILTYPE_VehicleLoc + 2,
			DETAILTYPE_VehicleLoc + 3, DETAILTYPE_VehicleLoc + 4, DETAILTYPE_VehicleLoc + 5, DETAILTYPE_VehicleLoc + 6,
			DETAILTYPE_VehicleLocLast };
	static int spots[4][8];
	static bool spotsMade = false;
	if(!spotsMade)
	{
		const int bases[4] = { SpotGroundBase, SpotSpaceBase, SpotRocketBase, SpotWaterBase };
		for(int k = 0; k < 4; k++)
			for(int i = 0; i < 8; i++)
				spots[k][i] = bases[k] + i;
		spotsMade = true;
	}
	switch(baseType)
	{
	case SpotGroundBase: return spots[0];
	case SpotSpaceBase: return spots[1];
	case SpotRocketBase: return spots[2];
	case SpotWaterBase: return spots[3];
	case DETAILTYPE_SingleBerth: return singleBerth;
	case DETAILTYPE_DoubleBerth: return doubleBerth;
	case DETAILTYPE_Hatch: return hatch;
	case DETAILTYPE_CrewHatch: return crewHatch;
	case DETAILTYPE_HullHatch: return hullHatch;
	case DETAILTYPE_GameTable: return gameTable;
	case DETAILTYPE_StairsStraight: return stairsStraight;
	case DETAILTYPE_StairsTurnLeft: return stairsTurnLeft;
	case DETAILTYPE_StairsTurnRight: return stairsTurnRight;
	case DETAILTYPE_StairsUTurnLeft: return stairsUTurnLeft;
	case DETAILTYPE_StairsUTurnRight: return stairsUTurnRight;
	case DETAILTYPE_VehicleLoc: return vehicleLoc;
	}
	return 0;
}

int DetailBase(int detailType)
{
	static const int bases[16] = { SpotGroundBase, SpotSpaceBase, SpotRocketBase, SpotWaterBase, DETAILTYPE_SingleBerth,
			DETAILTYPE_DoubleBerth, DETAILTYPE_Hatch, DETAILTYPE_CrewHatch, DETAILTYPE_HullHatch, DETAILTYPE_GameTable,
			DETAILTYPE_StairsStraight, DETAILTYPE_StairsTurnLeft, DETAILTYPE_StairsTurnRight, DETAILTYPE_StairsUTurnLeft,
			DETAILTYPE_StairsUTurnRight, DETAILTYPE_VehicleLoc };
	for(int k = 0; k < 16; k++)
	{
		const int* family = DetailFamily(bases[k]);
		for(int i = 0; i < DetailTurns; i++)
			if(family[i] == detailType)
				return bases[k];
	}
	return detailType;
}

DetailTwin MirrorDetail(int detailType, int commodity)
{
	return FindTwin(detailType, commodity, true);
}

DetailTwin TurnDetail(int detailType, int commodity)
{
	return FindTwin(detailType, commodity, false);
}

bool ToolPaint(Design& design, const BuildingRules* rules, ToolState& state, int deck, const std::vector<GridPoint>& outline,
		int roomType, int& roomNumber, bool firstOfStroke, std::string& reason)
{
	Editor editor(design, rules);
	bool done = editor.PaintCell(deck, outline, roomType, roomNumber, reason);
	if(!done && firstOfStroke && state.autoNumber && editor.LastReason() == REASON_CellApartFromRoom)
	{
		int next = editor.NextRoomNumber(deck, roomType);
		std::string ignored;
		if(next > 0 && next <= RoomNumberMax && editor.PaintCell(deck, outline, roomType, next, ignored))
		{
			roomNumber = next;
			done = true;
			reason.clear();
		}
	}
	if(!state.mirror)
		return done;
	const std::vector<GridPoint> twin = MirrorOutline(outline);
	if(SameOutline(twin, outline))
		return done;

	int key = MirrorKey(deck, roomType, roomNumber);
	std::map<int, int>::const_iterator known = state.mirrorNumbers.find(key);
	std::string twinWhy;
	bool twinDone = false;
	if(known != state.mirrorNumbers.end() && editor.FindRoom(deck, roomType, known->second) < 0)
	{
		state.mirrorNumbers.erase(key);
		known = state.mirrorNumbers.end();
	}
	if(known != state.mirrorNumbers.end())
		twinDone = editor.PaintCell(deck, twin, roomType, known->second, twinWhy);
	else
	{
		twinDone = editor.PaintCell(deck, twin, roomType, roomNumber, twinWhy);
		if(!twinDone && editor.LastReason() == REASON_CellApartFromRoom)
		{
			int next = editor.NextRoomNumber(deck, roomType);
			if(next > 0 && next <= RoomNumberMax && editor.PaintCell(deck, twin, roomType, next, twinWhy))
			{
				state.mirrorNumbers[key] = next;
				twinDone = true;
			}
		}
	}
	if(twinDone && !done)
		reason.clear();
	return done || twinDone;
}

bool ToolEraseCells(Design& design, const BuildingRules* rules, const ToolState& state, int deck,
		const std::vector<GridPoint>& outline, std::string& reason)
{
	Editor editor(design, rules);
	bool done = editor.EraseCells(deck, outline, reason);
	if(state.mirror)
	{
		const std::vector<GridPoint> twin = MirrorOutline(outline);
		std::string ignored;
		if(!SameOutline(twin, outline) && editor.EraseCells(deck, twin, ignored))
			done = true;
	}
	return done;
}

bool ToolEraseRoom(Design& design, const BuildingRules* rules, const ToolState& state, int deck, double gx, double gy,
		int gridLines, std::string& reason)
{
	Editor editor(design, rules);
	bool done = editor.EraseRoom(deck, FillShapeAt(gx, gy, gridLines), reason);
	std::string ignored;
	if(state.mirror && fabs(gx) > 0.01 && editor.EraseRoom(deck, FillShapeAt(-gx, gy, gridLines), ignored))
		done = true;
	return done;
}

bool ToolRetype(Design& design, const BuildingRules* rules, const ToolState& state, int deck, double gx, double gy,
		int roomType, std::string& reason)
{
	Editor editor(design, rules);
	int here = editor.RoomAt(deck, gx, gy);
	int there = state.mirror ? editor.RoomAt(deck, -gx, gy) : -1;
	bool done = editor.ChangeRoomType(deck, gx, gy, roomType, reason);
	std::string ignored;
	if(there >= 0 && there != here && editor.ChangeRoomType(deck, -gx, gy, roomType, ignored))
		done = true;
	if(done)
		editor.VerifyDetails();
	return done;
}

bool ToolAddDetail(Design& design, const BuildingRules* rules, const ToolState& state, int deck, double gx, double gy,
		int detailType, int brush, int commodity, std::string& reason)
{
	Editor editor(design, rules);
	bool done = editor.AddDetail(deck, gx, gy, detailType, brush, reason, commodity);
	if(!state.mirror)
		return done;
	int x = (int)floor(gx + 0.5), y = (int)floor(gy + 0.5);
	if(DetailType::IsStairs(detailType))
		StairSnap(detailType, gx, gy, x, y);
	const DetailTwin twin = MirrorDetail(detailType, commodity);
	double mx = -x + twin.dx, my = y + twin.dy;
	std::string ignored;
	if((fabs(mx - x) > .000001 || twin.type != detailType) && editor.AddDetail(deck, mx, my, twin.type, brush, ignored, commodity))
		done = true;
	return done;
}

bool ToolEraseDetail(Design& design, const BuildingRules* rules, const ToolState& state, int deck, double gx, double gy,
		int brush, std::string& reason)
{
	Editor editor(design, rules);
	bool done = editor.EraseDetail(deck, gx, gy, brush, reason);
	std::string ignored;
	if(state.mirror && fabs(gx) > 0.5 && editor.EraseDetail(deck, -gx, gy, brush, ignored))
		done = true;
	return done;
}

std::vector<int> RoomsAtPoints(const Design& design, const BuildingRules* rules, int deck, const std::vector<FootPoint>& points)
{
	std::vector<int> rooms;
	for(size_t i = 0; i < points.size(); i++)
	{
		int at = RoomAt(design, deck, points[i].x, points[i].y);
		if(at >= 0 && !IsRoofType(design.rooms[at].type) && std::find(rooms.begin(), rooms.end(), at) == rooms.end())
			rooms.push_back(at);
	}
	return rooms;
}

std::vector<int> RoomsOnDeck(const Design& design, int deck)
{
	std::vector<int> rooms;
	for(size_t i = 0; i < design.rooms.size(); i++)
		if(design.rooms[i].deck == deck && !IsRoofType(design.rooms[i].type))
			rooms.push_back((int)i);
	return rooms;
}

bool MoveRooms(Design& design, const BuildingRules* rules, int deck, const std::vector<int>& rooms, int dx, int dy, bool flip,
		bool keep, std::vector<FootPoint>* placed, int* lost, std::string& reason)
{
	if(lost)
		*lost = 0;
	if(rooms.empty())
	{
		reason = "Select rooms first with the Select Rooms tool.";
		return false;
	}
	const Design before(design);
	std::vector<Room> moved;
	for(size_t i = 0; i < rooms.size(); i++)
		if(rooms[i] >= 0 && rooms[i] < (int)before.rooms.size() && before.rooms[rooms[i]].deck == deck)
			moved.push_back(before.rooms[rooms[i]]);
	for(size_t i = 0; i < moved.size(); i++)
		if(BeyondGrid(Shifted(moved[i].points, dx, dy, flip)))
		{
			reason = "That is beyond the edge of the design grid.";
			return false;
		}
	std::vector<Detail> own;
	for(size_t i = 0; i < before.details.size(); i++)
		for(size_t k = 0; k < moved.size(); k++)
			if(OwnsDetail(moved[k], before.details[i]))
			{
				own.push_back(before.details[i]);
				break;
			}

	Editor editor(design, rules);
	std::vector<FootPoint> inside(moved.size());
	for(size_t i = 0; i < moved.size(); i++)
		RoomInsidePoint(moved[i], inside[i].x, inside[i].y);
	if(!keep)
		for(size_t i = 0; i < moved.size(); i++)
		{
			std::string ignored;
			editor.EraseRoom(deck, FillShapeAt(inside[i].x, inside[i].y, GRID_All), ignored);
		}

	std::vector<FootPoint> dest;
	for(size_t i = 0; i < moved.size(); i++)
	{
		const Room& room = moved[i];
		const std::vector<GridPoint> outline = Shifted(room.points, dx, dy, flip);
		FootPoint to;
		to.x = (flip ? -inside[i].x : inside[i].x) + dx;
		to.y = inside[i].y + dy;
		int number = room.style;
		int there = editor.RoomAt(deck, to.x, to.y);
		if(there >= 0 && design.rooms[there].type == room.type)
		{
			bool isMoved = false;
			for(size_t k = 0; k < moved.size(); k++)
				if((moved[k].id & 0xffff) == (design.rooms[there].id & 0xffff))
					isMoved = true;
			if(!isMoved)
				number = design.rooms[there].style;
		}
		std::string msg;
		bool done = editor.PaintCell(deck, outline, room.type, number, msg);
		if(!done && editor.LastReason() == REASON_CellAlreadyInRoom)
			done = true;
		if(!done && editor.LastReason() == REASON_CellApartFromRoom)
		{
			number = editor.NextRoomNumber(deck, room.type);
			done = number > 0 && number <= RoomNumberMax && editor.PaintCell(deck, outline, room.type, number, msg);
		}
		if(!done)
		{
			design = before;
			reason = RoomLabel(room, rules != 0) + ": " + msg;
			return false;
		}
		dest.push_back(to);
	}

	int nLost = 0;
	for(size_t i = 0; i < own.size(); i++)
	{
		const Detail& d = own[i];
		DetailTwin twin;
		twin.type = d.type;
		twin.dx = twin.dy = 0;
		if(flip)
			twin = MirrorDetail(d.type, d.extra);
		std::string msg;
		if(!editor.AddDetail(deck, (flip ? -d.x + twin.dx : d.x) + dx, d.y + twin.dy + dy, twin.type, 0, msg, d.extra)
				&& editor.LastReason() != REASON_AlreadyThere)
			nLost++;
	}
	editor.VerifyDetails();
	if(lost)
		*lost = nLost;
	if(placed)
		*placed = dest;
	return true;
}

bool EraseRooms(Design& design, const BuildingRules* rules, int deck, const std::vector<int>& rooms)
{
	std::vector<FootPoint> inside;
	for(size_t i = 0; i < rooms.size(); i++)
		if(rooms[i] >= 0 && rooms[i] < (int)design.rooms.size() && design.rooms[rooms[i]].deck == deck)
		{
			FootPoint p;
			RoomInsidePoint(design.rooms[rooms[i]], p.x, p.y);
			inside.push_back(p);
		}
	Editor editor(design, rules);
	bool done = false;
	for(size_t i = 0; i < inside.size(); i++)
	{
		std::string ignored;
		if(editor.EraseRoom(deck, FillShapeAt(inside[i].x, inside[i].y, GRID_All), ignored))
			done = true;
	}
	return done;
}

Lopsided LopsidedRooms(const Design& design, int deck)
{
	Lopsided out;
	const std::vector<int> here = RoomsOnDeck(design, deck);
	std::set<std::string> have;
	char type[24];
	for(size_t i = 0; i < here.size(); i++)
	{
		snprintf(type, sizeof(type), "%d|", design.rooms[here[i]].type);
		have.insert(type + OutlineKey(design.rooms[here[i]].points, false));
	}
	for(size_t i = 0; i < here.size(); i++)
	{
		snprintf(type, sizeof(type), "%d|", design.rooms[here[i]].type);
		if(!have.count(type + OutlineKey(design.rooms[here[i]].points, true)))
			out.noTwin.push_back(here[i]);
	}

	std::set<std::string> there, kind;
	for(size_t i = 0; i < design.details.size(); i++)
	{
		const Detail& d = design.details[i];
		if(d.deck != deck)
			continue;
		there.insert(SpotKey(d.type, d.x, d.y));
		kind.insert(SpotKey(DetailBase(d.type), d.x, d.y));
	}
	for(size_t i = 0; i < design.details.size(); i++)
	{
		const Detail& d = design.details[i];
		if(d.deck != deck)
			continue;
		const DetailTwin twin = MirrorDetail(d.type, d.extra);
		if(there.count(SpotKey(twin.type, -d.x + twin.dx, d.y + twin.dy)) || kind.count(SpotKey(DetailBase(d.type), -d.x, d.y)))
			continue;
		for(size_t k = 0; k < here.size(); k++)
		{
			const Room& room = design.rooms[here[k]];
			if(!OwnsDetail(room, d))
				continue;
			if(std::find(out.noTwin.begin(), out.noTwin.end(), here[k]) != out.noTwin.end())
				break;
			bool own = OutlineKey(room.points, false) == OutlineKey(room.points, true);
			std::vector<int>& list = own ? out.centerDiffers : out.fittedDifferently;
			if(std::find(list.begin(), list.end(), here[k]) == list.end())
				list.push_back(here[k]);
			break;
		}
	}
	return out;
}

bool GrabStamp(const Design& design, int deck, const std::vector<int>& rooms, Stamp& stamp, int& x0, int& y0)
{
	std::vector<const Room*> sel;
	for(size_t i = 0; i < rooms.size(); i++)
		if(rooms[i] >= 0 && rooms[i] < (int)design.rooms.size() && design.rooms[rooms[i]].deck == deck
				&& !IsRoofType(design.rooms[rooms[i]].type) && !design.rooms[rooms[i]].points.empty())
			sel.push_back(&design.rooms[rooms[i]]);
	if(sel.empty())
		return false;
	int x1 = -100000, y1 = -100000;
	x0 = y0 = 100000;
	for(size_t i = 0; i < sel.size(); i++)
		for(size_t p = 0; p < sel[i]->points.size(); p++)
		{
			x0 = MIN(sel[i]->points[p].x, x0);
			x1 = MAX(sel[i]->points[p].x, x1);
			y0 = MIN(sel[i]->points[p].y, y0);
			y1 = MAX(sel[i]->points[p].y, y1);
		}
	x0 = (int)floor(x0 / 2.0) * 2;
	y0 = (int)floor(y0 / 2.0) * 2;
	stamp.w = x1 - x0;
	stamp.h = y1 - y0;
	stamp.rooms.clear();
	stamp.details.clear();
	for(size_t i = 0; i < sel.size(); i++)
	{
		StampRoom room;
		room.type = sel[i]->type;
		room.points = Shifted(sel[i]->points, -x0, -y0, false);
		stamp.rooms.push_back(room);
	}
	for(size_t i = 0; i < design.details.size(); i++)
		for(size_t k = 0; k < sel.size(); k++)
			if(OwnsDetail(*sel[k], design.details[i]))
			{
				StampDetail d;
				d.type = design.details[i].type;
				d.x = design.details[i].x - x0;
				d.y = design.details[i].y - y0;
				d.commodity = design.details[i].extra;
				stamp.details.push_back(d);
				break;
			}
	return true;
}

Stamp TurnStamp(const Stamp& stamp, int quarterTurns)
{
	Stamp now(stamp);
	for(int turn = quarterTurns & 3; turn > 0; turn--)
	{
		Stamp next;
		next.name = now.name;
		next.w = now.h;
		next.h = now.w;
		for(size_t i = 0; i < now.rooms.size(); i++)
		{
			StampRoom room;
			room.type = now.rooms[i].type;
			for(size_t p = 0; p < now.rooms[i].points.size(); p++)
				room.points.push_back(Pt(now.rooms[i].points[p].y, now.w - now.rooms[i].points[p].x));
			next.rooms.push_back(room);
		}
		for(size_t i = 0; i < now.details.size(); i++)
		{
			const DetailTwin twin = TurnDetail(now.details[i].type, now.details[i].commodity);
			StampDetail d;
			d.type = twin.type;
			d.x = now.details[i].y + twin.dx;
			d.y = now.w - now.details[i].x + twin.dy;
			d.commodity = now.details[i].commodity;
			next.details.push_back(d);
		}
		now = next;
	}
	return now;
}

void StampOrigin(const Stamp& stamp, double gx, double gy, int& ox, int& oy)
{
	ox = (int)floor(gx / 2.0) * 2 - (stamp.w / 4) * 2;
	oy = (int)floor(gy / 2.0) * 2 - (stamp.h / 4) * 2;
}

bool StampPlacedTwice(const Stamp& stamp, int ox, bool mirror)
{
	return mirror && !(ox < 0 && ox + stamp.w > 0) && !(ox == 0 && stamp.w == 0);
}

std::vector<std::vector<GridPoint> > StampOutlines(const Stamp& stamp, int ox, int oy, bool mirror)
{
	std::vector<std::vector<GridPoint> > out;
	for(size_t i = 0; i < stamp.rooms.size(); i++)
		out.push_back(Shifted(stamp.rooms[i].points, ox, oy, false));
	if(StampPlacedTwice(stamp, ox, mirror))
		for(size_t i = 0; i < stamp.rooms.size(); i++)
			out.push_back(MirrorOutline(Shifted(stamp.rooms[i].points, ox, oy, false)));
	return out;
}

bool PlaceStamp(Design& design, const BuildingRules* rules, const Stamp& stamp, int ox, int oy, int deck, bool mirror,
		int* lost, std::string& reason)
{
	if(lost)
		*lost = 0;
	if(abs(ox) > GridLimit || abs(ox + stamp.w) > GridLimit || abs(oy) > GridLimit || abs(oy + stamp.h) > GridLimit)
	{
		reason = "That is beyond the edge of the design grid.";
		return false;
	}
	const Design before(design);
	Editor editor(design, rules);
	int nLost = 0;
	int sides = StampPlacedTwice(stamp, ox, mirror) ? 2 : 1;
	for(int side = 0; side < sides; side++)
	{
		bool flip = side == 1;
		for(size_t i = 0; i < stamp.rooms.size(); i++)
		{
			const StampRoom& room = stamp.rooms[i];
			std::vector<GridPoint> outline = Shifted(room.points, ox, oy, false);
			if(flip)
				outline = MirrorOutline(outline);
			int number = editor.NextRoomNumber(deck, room.type);
			std::string msg;
			if(number <= 0 || number > RoomNumberMax)
				msg = "No room numbers are left.";
			else if(editor.PaintCell(deck, outline, room.type, number, msg))
				continue;
			design = before;
			reason = msg;
			return false;
		}
		for(size_t i = 0; i < stamp.details.size(); i++)
		{
			const StampDetail& d = stamp.details[i];
			DetailTwin twin;
			twin.type = d.type;
			twin.dx = twin.dy = 0;
			if(flip)
				twin = MirrorDetail(d.type, d.commodity);
			std::string msg;
			if(!editor.AddDetail(deck, flip ? -(d.x + ox) + twin.dx : d.x + ox, d.y + oy + twin.dy, twin.type, 0, msg,
						d.commodity) && editor.LastReason() != REASON_AlreadyThere)
				nLost++;
		}
	}
	editor.VerifyDetails();
	if(lost)
		*lost = nLost;
	return true;
}

bool StampIsSound(const Stamp& stamp)
{
	if(stamp.name.empty() || stamp.rooms.empty() || stamp.rooms.size() > 200 || stamp.details.size() > 2000)
		return false;
	for(size_t i = 0; i < stamp.rooms.size(); i++)
	{
		const StampRoom& room = stamp.rooms[i];
		if(!RoomTypeInfoOf(room.type) || IsRoofType(room.type) || room.points.size() < 3 || room.points.size() > 200)
			return false;
		for(size_t p = 0; p < room.points.size(); p++)
			if(room.points[p].x < 0 || room.points[p].x > 2 * GridLimit || room.points[p].y < 0
					|| room.points[p].y > 2 * GridLimit)
				return false;
	}
	for(size_t i = 0; i < stamp.details.size(); i++)
	{
		const StampDetail& d = stamp.details[i];
		if(!DetailTypeInfoOf(d.type) || !(fabs(d.x) <= 2 * GridLimit) || !(fabs(d.y) <= 2 * GridLimit))
			return false;
	}
	return true;
}

namespace
{

#include "oldshipstamps.inc"

std::vector<Stamp> MakeStandardStamps()
{
	std::vector<Stamp> stamps;
	for(size_t s = 0; s < sizeof(g_StandardStamps) / sizeof(g_StandardStamps[0]); s++)
	{
		const StandardStamp_t& from = g_StandardStamps[s];
		Stamp stamp;
		stamp.name = from.name;
		stamp.w = from.w;
		stamp.h = from.h;
		StampRoom room;
		room.type = from.roomType;
		for(int p = 0; p < from.pointCount; p++)
			room.points.push_back(Pt(g_StandardPoints[from.pointAt + p][0], g_StandardPoints[from.pointAt + p][1]));
		stamp.rooms.push_back(room);
		for(int d = 0; d < from.detailCount; d++)
		{
			StampDetail detail;
			detail.type = g_StandardDetails[from.detailAt + d][0];
			detail.x = g_StandardDetails[from.detailAt + d][1];
			detail.y = g_StandardDetails[from.detailAt + d][2];
			detail.commodity = g_StandardDetails[from.detailAt + d][3];
			stamp.details.push_back(detail);
		}
		stamps.push_back(stamp);
	}
	return stamps;
}

const std::vector<Stamp>& StandardStamps()
{
	static const std::vector<Stamp> stamps = MakeStandardStamps();
	return stamps;
}

}

int StandardStampCount()
{
	return (int)StandardStamps().size();
}

const Stamp& StandardStamp(int index)
{
	return StandardStamps()[index];
}

}
