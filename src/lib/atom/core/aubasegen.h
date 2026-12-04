// Copyright (c) 2026 OpenShores

#ifndef AuBaseGen_H
#define AuBaseGen_H

#include <QList>
#include <QString>
#include <QStringList>
#include <QVector>
#include <cmath>

namespace AuBaseGen {

struct V2
{
	double x, y;
	V2() : x(0), y(0) {}
	V2(double xx, double yy) : x(xx), y(yy) {}
	V2 operator+(const V2& o) const { return V2(x + o.x, y + o.y); }
	V2 operator-(const V2& o) const { return V2(x - o.x, y - o.y); }
	V2 operator*(double s) const { return V2(x * s, y * s); }
	double Dot(const V2& o) const { return x * o.x + y * o.y; }
	double Cross(const V2& o) const { return x * o.y - y * o.x; }
	double Length() const { return sqrt(x * x + y * y); }
	V2 Unit() const { double l = Length(); return l > 0 ? V2(x / l, y / l) : V2(); }
	V2 Left() const { return V2(-y, x); }
	static V2 Dir(double angle) { return V2(cos(angle), sin(angle)); }
};

class Terrain
{
public:
	virtual ~Terrain() {}
	virtual double Height(double x, double y) const = 0;
	virtual bool IsWater(double x, double y) const { return Height(x, y) < 0; }
};

enum Role { Headquarters, Barracks, GuardPost, MotorPool, AirTerminal, GunTower, WeaponSystem, Radar, Generator, FloodLight,
	Wall };
QString RoleName(Role role);

struct Blueprint
{
	Role role;
	QString name;
	int industry;
	double minX, minY, maxX, maxY;
	double sectionLength;

	double lightHeight, lightKL, lightKQ, lightCosOuter;

	Blueprint()
		: role(Headquarters), industry(0), minX(0), minY(0), maxX(0), maxY(0), sectionLength(8), lightHeight(0), lightKL(0),
		lightKQ(0), lightCosOuter(-1) {}
};

enum Surface { Grade, Dirt, Asphalt, Concrete };
QString SurfaceName(Surface surface);

struct Placement
{
	const Blueprint* bp;
	V2 at;
	double z;
	double yaw;
	V2 corners[4];
	double gradeRange;

	Placement() : bp(0), z(0), yaw(0), gradeRange(0) {}
	V2 Front() const { return V2(-sin(yaw), cos(yaw)); }
};

struct Road
{
	V2 a, b;
	double za, zb;
	double width;
	bool slab;
	QString kind;

	Road() : za(0), zb(0), width(0), slab(false) {}
};

struct WallRun
{
	V2 a, b;
	double za, zb;

	WallRun() : za(0), zb(0) {}
};

struct Recipe
{
	double radius;
	int barracksMin, barracksMax;
	int weaponMin, weaponMax;
	int airTerminalChance;
	int towersMin, towersMax;
	int gatesMax;
	double lightLevel;
	double lightOverlap;
	double lightSpread;

	int floodLightsMax;
	double maxGrade;
	double roadMaxSlope;
	double roadMaxCut;
	double wallSink;
	double wallLift;

	Recipe()
		: radius(85), barracksMin(1), barracksMax(2), weaponMin(1), weaponMax(2), airTerminalChance(75), towersMin(4),
		towersMax(6), gatesMax(2), lightLevel(0.25), lightOverlap(1.25), lightSpread(4), floodLightsMax(90), maxGrade(2.5),
		roadMaxSlope(0.14), roadMaxCut(2.5), wallSink(1.8), wallLift(0.8) {}
};

struct Plan
{
	bool ok;
	quint32 seed;
	Surface surface;
	V2 centre;
	QList<Placement> buildings;
	QList<Road> roads;
	QList<WallRun> walls;
	QVector<V2> perimeter;
	QList<V2> gates;
	double lightPool;
	QStringList log;

	Plan() : ok(false), seed(0), surface(Concrete), lightPool(0) {}
};

Plan Generate(const Terrain& terrain, const QList<Blueprint>& catalog, quint32 seed, const Recipe& recipe = Recipe(),
	V2 nearPt = V2(), double searchRadius = 400, double minDistance = 0);
}

#endif
