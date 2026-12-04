// Copyright (c) 2026 OpenShores

#ifndef OLDSHIPTOOLS_H
#define OLDSHIPTOOLS_H

#include "oldshipedit.h"

#include <map>
#include <string>
#include <vector>

namespace OldShip
{

const int CornerCutMax = 12;

std::vector<GridPoint> BoxOutline(int i0, int j0, int i1, int j1, int cut);
int RoundCut(int cellsWide, int cellsLong);
std::vector<GridPoint> MirrorOutline(const std::vector<GridPoint>& outline);
bool SameOutline(const std::vector<GridPoint>& a, const std::vector<GridPoint>& b);
bool RoomInsidePoint(const Room& room, double& gx, double& gy);

const int* DetailFamily(int detailType);
int DetailBase(int detailType);

struct DetailTwin
{
	int		type;
	double	dx, dy;
};
DetailTwin MirrorDetail(int detailType, int commodity);
DetailTwin TurnDetail(int detailType, int commodity);

struct ToolState
{
	bool				mirror;
	bool				autoNumber;
	std::map<int, int>	mirrorNumbers;
	ToolState() : mirror(false), autoNumber(true) {}
};

bool ToolPaint(Design& design, const BuildingRules* rules, ToolState& state, int deck, const std::vector<GridPoint>& outline,
		int roomType, int& roomNumber, bool firstOfStroke, std::string& reason);
bool ToolEraseCells(Design& design, const BuildingRules* rules, const ToolState& state, int deck,
		const std::vector<GridPoint>& outline, std::string& reason);
bool ToolEraseRoom(Design& design, const BuildingRules* rules, const ToolState& state, int deck, double gx, double gy,
		int gridLines, std::string& reason);
bool ToolRetype(Design& design, const BuildingRules* rules, const ToolState& state, int deck, double gx, double gy,
		int roomType, std::string& reason);
bool ToolAddDetail(Design& design, const BuildingRules* rules, const ToolState& state, int deck, double gx, double gy,
		int detailType, int brush, int commodity, std::string& reason);
bool ToolEraseDetail(Design& design, const BuildingRules* rules, const ToolState& state, int deck, double gx, double gy,
		int brush, std::string& reason);

std::vector<int> RoomsAtPoints(const Design& design, const BuildingRules* rules, int deck, const std::vector<FootPoint>& points);
std::vector<int> RoomsOnDeck(const Design& design, int deck);
bool MoveRooms(Design& design, const BuildingRules* rules, int deck, const std::vector<int>& rooms, int dx, int dy, bool flip,
		bool keep, std::vector<FootPoint>* placed, int* lost, std::string& reason);
bool EraseRooms(Design& design, const BuildingRules* rules, int deck, const std::vector<int>& rooms);

struct Lopsided
{
	std::vector<int>	noTwin;
	std::vector<int>	fittedDifferently;
	std::vector<int>	centerDiffers;
};
Lopsided LopsidedRooms(const Design& design, int deck);

struct StampRoom
{
	int						type;
	std::vector<GridPoint>	points;
};

struct StampDetail
{
	int		type;
	double	x, y;
	int		commodity;
};

struct Stamp
{
	std::string					name;
	int							w, h;
	std::vector<StampRoom>		rooms;
	std::vector<StampDetail>	details;
	Stamp() : w(0), h(0) {}
};

bool GrabStamp(const Design& design, int deck, const std::vector<int>& rooms, Stamp& stamp, int& x0, int& y0);
Stamp TurnStamp(const Stamp& stamp, int quarterTurns);
void StampOrigin(const Stamp& stamp, double gx, double gy, int& ox, int& oy);
bool StampPlacedTwice(const Stamp& stamp, int ox, bool mirror);
std::vector<std::vector<GridPoint> > StampOutlines(const Stamp& stamp, int ox, int oy, bool mirror);
bool PlaceStamp(Design& design, const BuildingRules* rules, const Stamp& stamp, int ox, int oy, int deck, bool mirror,
		int* lost, std::string& reason);
bool StampIsSound(const Stamp& stamp);
int StandardStampCount();
const Stamp& StandardStamp(int index);

}

#endif
