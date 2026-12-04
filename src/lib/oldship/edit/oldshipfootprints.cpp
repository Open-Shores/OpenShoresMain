// Copyright (c) 2026 OpenShores

#include "oldshipedit.h"

#include "model.h"
#include "oldbuildingspots.h"
#include <cmath>

namespace OldShip
{

struct Shape
{
	int	outlineCount;
	int	outline[6][2];
	int	test[7][2];
};

static const Shape Shapes[5][2] =
{
	{
		{ 4, { { 0, 0 }, { 0, 4 }, { 8, 4 }, { 8, 0 } },
			{ { 0, 4 }, { 0, 0 }, { 8, 4 }, { 8, 0 }, { 4, 4 }, { 4, 0 }, { 4, 2 } } },
		{ 4, { { 0, 0 }, { -2, 2 }, { 4, 8 }, { 6, 6 } },
			{ { -2, 2 }, { 0, 0 }, { 4, 8 }, { 6, 6 }, { 1, 5 }, { 3, 3 }, { 2, 4 } } }
	},
	{
		{ 6, { { 0, 0 }, { 0, 4 }, { 4, 4 }, { 4, 8 }, { 8, 8 }, { 8, 0 } },
			{ { 0, 4 }, { 0, 0 }, { 4, 8 }, { 8, 8 }, { 4, 4 }, { 8, 0 }, { 6, 2 } } },
		{ 6, { { 0, 0 }, { -2, 2 }, { 2, 6 }, { -2, 10 }, { 0, 12 }, { 6, 6 } },
			{ { -2, 2 }, { 0, 0 }, { -2, 10 }, { 0, 12 }, { 2, 6 }, { 6, 6 }, { 4, 6 } } }
	},
	{
		{ 6, { { 0, 0 }, { 8, 0 }, { 8, -8 }, { 4, -8 }, { 4, -4 }, { 0, -4 } },
			{ { 0, 0 }, { 0, -4 }, { 8, -8 }, { 4, -8 }, { 8, 0 }, { 4, -4 }, { 6, -2 } } },
		{ 6, { { 0, 0 }, { 6, 6 }, { 12, 0 }, { 10, -2 }, { 6, 2 }, { 2, -2 } },
			{ { 0, 0 }, { 2, -2 }, { 12, 0 }, { 10, -2 }, { 6, 6 }, { 6, 2 }, { 6, 4 } } }
	},
	{
		{ 4, { { 0, 0 }, { 0, 8 }, { 8, 8 }, { 8, 0 } },
			{ { 0, 8 }, { 0, 0 }, { 8, 8 }, { 8, 0 }, { 4, 8 }, { 4, 0 }, { 4, 4 } } },
		{ 4, { { 0, 0 }, { -6, 6 }, { 0, 12 }, { 6, 6 } },
			{ { -6, 6 }, { 0, 0 }, { 0, 12 }, { 6, 6 }, { -3, 9 }, { 3, 3 }, { 0, 6 } } }
	},
	{
		{ 4, { { 0, 0 }, { 8, 0 }, { 8, -8 }, { 0, -8 } },
			{ { 0, 0 }, { 0, -8 }, { 8, 0 }, { 8, -8 }, { 4, 0 }, { 4, -8 }, { 4, -4 } } },
		{ 4, { { 0, 0 }, { 6, 6 }, { 12, 0 }, { 6, -6 } },
			{ { 0, 0 }, { 6, -6 }, { 6, 6 }, { 12, 0 }, { 3, 3 }, { 9, -3 }, { 6, 0 } } }
	}
};

static FootPoint Turned(const int p[2], int quarters)
{
	int x = p[0], y = p[1];
	for(int i = 0; i < quarters; i++)
	{
		int was = x;
		x = -y;
		y = was;
	}
	FootPoint out;
	out.x = x / 2.0;
	out.y = y / 2.0;
	return out;
}

std::vector<FootPoint> StairFootprint(int detailType)
{
	std::vector<FootPoint> out;
	if(!DetailType::IsStairs(detailType))
		return out;
	int kind = (detailType - DETAILTYPE_FirstStairs) / DetailTurns;
	int turn = (detailType - DETAILTYPE_FirstStairs) % DetailTurns;
	const Shape& shape = Shapes[kind][turn & 1];
	for(int i = 0; i < shape.outlineCount; i++)
		out.push_back(Turned(shape.outline[i], turn / 2));
	return out;
}

std::vector<FootPoint> StairTestPoints(int detailType)
{
	std::vector<FootPoint> out;
	if(!DetailType::IsStairs(detailType))
		return out;
	int kind = (detailType - DETAILTYPE_FirstStairs) / DetailTurns;
	int turn = (detailType - DETAILTYPE_FirstStairs) % DetailTurns;
	const Shape& shape = Shapes[kind][turn & 1];
	for(int i = 0; i < 7; i++)
		out.push_back(Turned(shape.test[i], turn / 2));
	return out;
}

bool StairOnTiles(int detailType, int x, int y)
{
	if(!DetailType::IsStairs(detailType))
		return true;
	if((detailType - DETAILTYPE_FirstStairs) & 1)
		return ((x + y) & 1) == 0;
	return (x & 1) == 0 && (y & 1) == 0;
}

void StairSnap(int detailType, double gx, double gy, int& x, int& y)
{
	if(DetailType::IsStairs(detailType) && !((detailType - DETAILTYPE_FirstStairs) & 1))
	{
		x = 2 * (int)floor(gx / 2 + 0.5);
		y = 2 * (int)floor(gy / 2 + 0.5);
		return;
	}
	x = (int)floor(gx + 0.5);
	y = (int)floor(gy + 0.5);
	if(DetailType::IsStairs(detailType) && ((x + y) & 1))
	{
		double dx = gx - x, dy = gy - y;
		if(fabs(dx) >= fabs(dy))
			x += dx >= 0 ? 1 : -1;
		else
			y += dy >= 0 ? 1 : -1;
	}
}

bool VehicleHalfSize(int commodity, double& halfLength, double& halfWidth)
{
	switch(commodity)
	{
	case VEHICLE_SpaceFighter:
		halfLength = 16;
		halfWidth = 15;
		return true;
	case VEHICLE_SpaceFighter2:
		halfLength = 17;
		halfWidth = 14;
		return true;
	case VEHICLE_SpaceTransport:
		halfLength = 14.5;
		halfWidth = 19.5;
		return true;
	case VEHICLE_Suv:
		halfLength = 10;
		halfWidth = 9;
		return true;
	case VEHICLE_Apc:
		halfLength = 9.5;
		halfWidth = 7;
		return true;
	case VEHICLE_MotorBike:
		halfLength = 5.5;
		halfWidth = 2.5;
		return true;
	}
	halfLength = halfWidth = 0;
	return false;
}

std::vector<FootPoint> VehicleFootprint(int detailType, int commodity)
{
	double halfLength, halfWidth;
	VehicleHalfSize(commodity, halfLength, halfWidth);
	double a = DetailType::Rotation(detailType), c = cos(a), s = sin(a);
	double cx[4] = { -halfLength, -halfLength, halfLength, halfLength };
	double cy[4] = { -halfWidth, halfWidth, halfWidth, -halfWidth };
	std::vector<FootPoint> out;
	for(int i = 0; i < 4; i++)
	{
		FootPoint p;
		p.x = (cx[i] * c - cy[i] * s) / GridUnit;
		p.y = (cx[i] * s + cy[i] * c) / GridUnit;
		out.push_back(p);
	}
	return out;
}

bool PointInFootprint(const std::vector<FootPoint>& outline, double px, double py, bool orOnEdge)
{
	return PointInPolygon(outline, px, py, orOnEdge);
}

}
