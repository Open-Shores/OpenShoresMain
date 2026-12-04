// Copyright (c) 2026 OpenShores

#include "aubasegen.h"
#include "aumath.h"

#include <algorithm>
#include <QMap>
#include <qnumeric.h>
#include <queue>
#include <random>
#include <vector>

namespace AuBaseGen {

QString RoleName(Role role)
{
	switch(role)
	{
	case Headquarters: return "Headquarters";
	case Barracks: return "Barracks";
	case GuardPost: return "Guard Post";
	case MotorPool: return "Motor Pool";
	case AirTerminal: return "Air Terminal";
	case GunTower: return "Gun Tower";
	case WeaponSystem: return "Weapon System";
	case Radar: return "Radar";
	case Generator: return "Generator";
	case FloodLight: return "Flood Light";
	case Wall: return "Wall";
	}
	return "?";
}

QString SurfaceName(Surface surface)
{
	switch(surface)
	{
	case Grade: return "Grade";
	case Dirt: return "Dirt";
	case Asphalt: return "Asphalt";
	case Concrete: return "Concrete";
	}
	return "?";
}

static const double BIG = 1e18;

typedef std::mt19937 Rng;

static double Uniform(Rng& rng, double a, double b)
{
	return std::uniform_real_distribution<double>(a, b)(rng);
}

static int Int(Rng& rng, int a, int b)
{
	return std::uniform_int_distribution<int>(a, MAX(b, a))(rng);
}

static double WrapAngle(double a)
{
	while(a > PI) a -= 2 * PI;
	while(a < -PI) a += 2 * PI;
	return a;
}

struct Quad
{
	V2 p[4];
};

static V2 SitePoint(V2 at, double c, double s, double x, double y)
{
	return V2(at.x + c * x - s * y, at.y + s * x + c * y);
}

static Quad SiteQuad(const Blueprint& bp, V2 at, double yaw, double margin = 0)
{
	double c = cos(yaw), s = sin(yaw);
	double x0 = bp.minX - margin, x1 = bp.maxX + margin, y0 = bp.minY - margin, y1 = bp.maxY + margin;
	Quad q;
	q.p[0] = SitePoint(at, c, s, x0, y0);
	q.p[1] = SitePoint(at, c, s, x1, y0);
	q.p[2] = SitePoint(at, c, s, x1, y1);
	q.p[3] = SitePoint(at, c, s, x0, y1);
	return q;
}

static V2 SiteCenterLocal(const Blueprint& bp)
{
	return V2((bp.minX + bp.maxX) / 2, (bp.minY + bp.maxY) / 2);
}

static V2 Rotate(V2 v, double yaw)
{
	double c = cos(yaw), s = sin(yaw);
	return V2(c * v.x - s * v.y, s * v.x + c * v.y);
}

static double YawFacing(V2 dir)
{
	return atan2(dir.y, dir.x) - PI / 2;
}

static bool Overlap(const Quad& a, const Quad& b)
{
	const Quad* qs[2] = {&a, &b};
	for(int n = 0; n < 2; n++)
		for(int i = 0; i < 4; i++)
		{
			const V2 axis = (qs[n]->p[(i + 1) % 4] - qs[n]->p[i]).Left();
			double a0 = BIG, a1 = -BIG, b0 = BIG, b1 = -BIG;
			for(int k = 0; k < 4; k++)
			{
				double pa = a.p[k].Dot(axis), pb = b.p[k].Dot(axis);
				a0 = MIN(a0, pa); a1 = MAX(pa, a1); b0 = MIN(b0, pb); b1 = MAX(pb, b1);
			}
			if(a1 < b0 || b1 < a0)
				return false;
		}
	return true;
}

static bool Inside(const Quad& q, V2 p)
{
	for(int i = 0; i < 4; i++)
		if((q.p[(i + 1) % 4] - q.p[i]).Cross(p - q.p[i]) < 0)
			return false;
	return true;
}

static double PointSegDist(V2 p, V2 a, V2 b, V2* closest = 0)
{
	const V2 ab = b - a;
	double l2 = ab.Dot(ab);
	double t = l2 > 0 ? MAX(MIN(1.0, (p - a).Dot(ab) / l2), 0.0) : 0;
	const V2 c = a + ab * t;
	if(closest)
		*closest = c;
	return (p - c).Length();
}

static bool SegsCross(V2 a, V2 b, V2 c, V2 d, V2* at = 0)
{
	const V2 r = b - a, s = d - c;
	double den = r.Cross(s);
	if(fabs(den) < .000000000001)
		return false;
	double t = (c - a).Cross(s) / den, u = (c - a).Cross(r) / den;
	if(t < 0 || t > 1 || u < 0 || u > 1)
		return false;
	if(at)
		*at = a + r * t;
	return true;
}

static double SegQuadDist(V2 a, V2 b, const Quad& q)
{
	if(Inside(q, a) || Inside(q, b))
		return 0;
	double d = BIG;
	for(int i = 0; i < 4; i++)
	{
		const V2 c = q.p[i], e = q.p[(i + 1) % 4];
		if(SegsCross(a, b, c, e))
			return 0;
		d = MIN(d, PointSegDist(c, a, b));
		d = MIN(d, PointSegDist(a, c, e));
		d = MIN(d, PointSegDist(b, c, e));
	}
	return d;
}

static bool HullLess(const V2& a, const V2& b)
{
	return a.x < b.x || (a.x == b.x && a.y < b.y);
}

static QVector<V2> Hull(QVector<V2> pts)
{
	std::sort(pts.begin(), pts.end(), HullLess);
	if(pts.size() < 3)
		return pts;
	QVector<V2> h(2 * pts.size());
	int k = 0;
	for(int i = 0; i < pts.size(); i++)
	{
		while(k >= 2 && (h[k - 1] - h[k - 2]).Cross(pts[i] - h[k - 2]) <= 0) k--;
		h[k++] = pts[i];
	}
	for(int i = pts.size() - 2, t = k + 1; i >= 0; i--)
	{
		while(k >= t && (h[k - 1] - h[k - 2]).Cross(pts[i] - h[k - 2]) <= 0) k--;
		h[k++] = pts[i];
	}
	h.resize(k - 1);
	return h;
}

static bool InsidePolygon(const QVector<V2>& poly, V2 p)
{
	bool in = false;
	for(int i = 0, j = poly.size() - 1; i < poly.size(); j = i++)
		if((poly[i].y > p.y) != (poly[j].y > p.y) &&
				p.x < (poly[j].x - poly[i].x) * (p.y - poly[i].y) / (poly[j].y - poly[i].y) + poly[i].x)
			in = !in;
	return in;
}

static bool ScoreLess(const QPair<double, V2>& a, const QPair<double, V2>& b)
{
	return a.first < b.first;
}

struct Grid
{
	V2 origin;
	double cell;
	int n;
	QVector<double> h;
	QVector<bool> water;

	Grid() : cell(3), n(0) {}
	bool Cell(V2 p, int& i, int& j) const
	{
		i = (int)floor((p.x - origin.x) / cell);
		j = (int)floor((p.y - origin.y) / cell);
		return i >= 0 && j >= 0 && i < n && j < n;
	}
	V2 Center(int i, int j) const { return V2(origin.x + (i + 0.5) * cell, origin.y + (j + 0.5) * cell); }
};

struct Cand
{
	Placement pl;
	double s;
};

static bool CandLess(const Cand& a, const Cand& b)
{
	return a.s < b.s;
}

struct Gap
{
	double s0, s1;
};

static bool GapLess(const Gap& p, const Gap& q)
{
	return p.s0 < q.s0;
}

struct Spot
{
	V2 p;
	double w;
	bool lit;
};

struct Option
{
	Placement pl;
	QVector<int> covers;
};

enum { ScoreAirTerminal, ScoreMotorPool, ScoreBarracks, ScoreGenerator, ScoreRadar, ScoreWeapon };

class Builder
{
public:
	Builder(const Terrain& t, const QList<Blueprint>& cat, quint32 seed, const Recipe& rc)
		: m_Terrain(t), m_Catalog(cat), m_Recipe(rc), m_GateAngle(0)
	{
		quint32 seeds[3] = {seed, 0x9e3779b9u, seed ^ 0x85ebca6bu};
		std::seed_seq seq(seeds, seeds + 3);
		m_Rng.seed(seq);
		m_Plan.seed = seed;
	}

	Plan Run(V2 nearPt, double searchRadius, double minDistance);

private:
	const Terrain& m_Terrain;
	const QList<Blueprint>& m_Catalog;
	Recipe m_Recipe;
	Rng m_Rng;
	Plan m_Plan;
	V2 m_Center;
	double m_GateAngle;
	QList<Quad> m_Sites;
	Grid m_Grid;
	QVector<V2> m_Perimeter;

	const Blueprint* Pick(Role role)
	{
		QList<const Blueprint*> c;
		for(QList<Blueprint>::const_iterator bi = m_Catalog.cbegin(); bi != m_Catalog.cend(); bi++)
			if(bi->role == role)
				c << &*bi;
		return c.isEmpty() ? 0 : c[Int(m_Rng, 0, c.size() - 1)];
	}

	void Log(const QString& s) { m_Plan.log << s; }

	double H(V2 p) const { return m_Terrain.Height(p.x, p.y); }

	void Ground(const Quad& q, double& lo, double& hi, bool& wet) const
	{
		lo = BIG; hi = -BIG; wet = false;
		int N = 6;
		for(int a = 0; a <= N; a++)
			for(int b = 0; b <= N; b++)
			{
				double u = (double)a / N, v = (double)b / N;
				const V2 p = q.p[0] * ((1 - u) * (1 - v)) + q.p[1] * (u * (1 - v)) + q.p[2] * (u * v) + q.p[3] * ((1 - u) * v);
				double z = H(p);
				lo = MIN(lo, z); hi = MAX(z, hi);
				if(m_Terrain.IsWater(p.x, p.y))
					wet = true;
			}
	}

	double Roughness(V2 c, double r, double& slope, bool& wet) const
	{
		QVector<V2> ps; QVector<double> zs;
		wet = false;
		for(int ring = 0; ring <= 4; ring++)
		{
			double rr = r * ring / 4;
			int k = ring ? 6 * ring : 1;
			for(int i = 0; i < k; i++)
			{
				const V2 p = c + V2::Dir(2 * PI * i / k) * rr;
				ps << p - c; zs << H(p);
				if(m_Terrain.IsWater(p.x, p.y))
					wet = true;
			}
		}

		double sz = 0, sxz = 0, syz = 0, sxx = 0, syy = 0;
		for(int i = 0; i < ps.size(); i++)
		{
			sz += zs[i]; sxz += ps[i].x * zs[i]; syz += ps[i].y * zs[i];
			sxx += ps[i].x * ps[i].x; syy += ps[i].y * ps[i].y;
		}
		double a = sz / ps.size(), b = sxx > 0 ? sxz / sxx : 0, cc = syy > 0 ? syz / syy : 0;
		double e = 0;
		for(int i = 0; i < ps.size(); i++)
		{
			double d = zs[i] - (a + b * ps[i].x + cc * ps[i].y);
			e += d * d;
		}
		slope = sqrt(b * b + cc * cc);
		return sqrt(e / ps.size());
	}

	void BuildGrid()
	{
		double ext = m_Recipe.radius + 110;
		m_Grid.cell = 3;
		m_Grid.n = (int)ceil(2 * ext / m_Grid.cell);
		m_Grid.origin = m_Center - V2(ext, ext);
		m_Grid.h.resize(m_Grid.n * m_Grid.n);
		m_Grid.water.resize(m_Grid.n * m_Grid.n);
		for(int j = 0; j < m_Grid.n; j++)
			for(int i = 0; i < m_Grid.n; i++)
			{
				const V2 p = m_Grid.Center(i, j);
				m_Grid.h[j * m_Grid.n + i] = H(p);
				m_Grid.water[j * m_Grid.n + i] = m_Terrain.IsWater(p.x, p.y);
			}
	}

	bool RoadClash(const Quad& q, double clearance) const
	{
		for(QList<Road>::const_iterator ri = m_Plan.roads.cbegin(); ri != m_Plan.roads.cend(); ri++)
			if(SegQuadDist(ri->a, ri->b, q) < ri->width / 2 + clearance)
				return true;
		return false;
	}

	bool SiteClash(const Quad& grown) const
	{
		for(QList<Quad>::const_iterator si = m_Sites.cbegin(); si != m_Sites.cend(); si++)
			if(Overlap(grown, *si))
				return true;
		return false;
	}

	V2 NearestRoadPoint(V2 p, double* dist = 0, double withinRadius = BIG) const
	{
		double best = BIG;
		V2 bestP = m_Center;
		for(QList<Road>::const_iterator ri = m_Plan.roads.cbegin(); ri != m_Plan.roads.cend(); ri++)
		{
			V2 c;
			double d = PointSegDist(p, ri->a, ri->b, &c);
			if((c - m_Center).Length() > withinRadius)
				continue;
			if(d < best) { best = d; bestP = c; }
		}
		if(dist) *dist = best;
		return bestP;
	}

	bool RouteRoad(V2 from, const V2* to, double width, const QString& kind, double goalRadius, bool keepInside,
		double fromZ = qQNaN(), int* steepOut = 0);

	bool SegmentOk(const QVector<V2>& pts, const QVector<double>& zp, const QVector<bool>& blocked, int ia, int ib,
		double cutLimit) const;

	double RoadZ(V2 p) const
	{
		double best = BIG, z = H(p);
		for(QList<Road>::const_iterator ri = m_Plan.roads.cbegin(); ri != m_Plan.roads.cend(); ri++)
		{
			const Road& r = *ri;
			V2 c;
			double d = PointSegDist(p, r.a, r.b, &c);
			if(d < best)
			{
				double len = (r.b - r.a).Length();
				best = d;
				z = len > 0 ? r.za + (r.zb - r.za) * (c - r.a).Length() / len : r.za;
			}
		}
		return z;
	}

	double CenterDistance(const Placement& p) const
	{
		return (p.at - m_Center).Length() / m_Recipe.radius;
	}

	double Bearing(const Placement& p) const
	{
		return cos(WrapAngle(atan2(p.at.y - m_Center.y, p.at.x - m_Center.x) - m_GateAngle));
	}

	double Score(int kind, const Placement& p) const;

	const Placement* Place(Role role, double rin, double rout, int scoreKind, double spurWidth, const QString& spurKind,
		int samples = 260);

	bool Accept(Placement& pl, bool insideRadius, double margin = 4, bool insidePerimeter = true, double roadClear = 1.0)
	{
		const Quad q = SiteQuad(*pl.bp, pl.at, pl.yaw);
		if(insideRadius)
			for(int k = 0; k < 4; k++)
				if((q.p[k] - m_Center).Length() > m_Recipe.radius)
					return false;
		if(insidePerimeter && !m_Perimeter.isEmpty())
			for(int k = 0; k < 4; k++)
				if(!InsidePolygon(m_Perimeter, q.p[k]))
					return false;
		if(SiteClash(SiteQuad(*pl.bp, pl.at, pl.yaw, margin)))
			return false;
		if(RoadClash(q, roadClear))
			return false;
		double lo, hi; bool wet;
		Ground(q, lo, hi, wet);
		if(wet)
			return false;
		pl.gradeRange = hi - lo;
		if(pl.gradeRange > m_Recipe.maxGrade)
			return false;
		for(int k = 0; k < 4; k++)
			pl.corners[k] = q.p[k];
		pl.z = H(pl.at);
		return true;
	}

	void Commit(const Placement& pl)
	{
		m_Plan.buildings << pl;
		m_Sites << SiteQuad(*pl.bp, pl.at, pl.yaw);
	}

	V2 Driveway(const Placement& pl) const
	{
		return pl.at + pl.Front() * (pl.bp->maxY + 1.5);
	}

	bool TakeLight(const Placement& pl0, const Blueprint* bp, QVector<Spot>& ground, double reach);

	QList<V2> ChooseCenters(V2 nearPt, double searchRadius, double minDistance);
	void SetCenter(V2 c);
	void ChooseGate();
	bool PlaceHeadquarters();
	void BuildPerimeter();
	void BuildWalls();
	void PlaceGuardPosts();
	void PlaceFloodLights();
	void EmitWall(V2 a, V2 b, int depth = 0);
};

QList<V2> Builder::ChooseCenters(V2 nearPt, double searchRadius, double minDistance)
{
	QList<QPair<double, V2> > scored;
	double step = MAX(searchRadius / 14, 20.0);
	for(double y = -searchRadius; y <= searchRadius; y += step)
		for(double x = -searchRadius; x <= searchRadius; x += step)
		{
			const V2 c = nearPt + V2(x, y) + V2(Uniform(m_Rng, -step / 3, step / 3), Uniform(m_Rng, -step / 3, step / 3));
			if((c - nearPt).Length() > searchRadius || (c - nearPt).Length() < minDistance)
				continue;
			double slope; bool wet;
			double rough = Roughness(c, m_Recipe.radius + 20, slope, wet);
			if(wet)
				continue;
			scored << qMakePair(rough * 4 + slope * 60 + (c - nearPt).Length() * 0.004, c);
		}
	std::sort(scored.begin(), scored.end(), ScoreLess);
	QList<V2> out;
	for(QList<QPair<double, V2> >::const_iterator si = scored.cbegin(); si != scored.cend(); si++)
	{
		bool apart = true;
		for(QList<V2>::const_iterator oi = out.cbegin(); oi != out.cend(); oi++)
			if((*oi - si->second).Length() < m_Recipe.radius)
				apart = false;
		if(apart)
			out << si->second;
		if(out.size() >= 8)
			break;
	}
	return out;
}

void Builder::SetCenter(V2 c)
{
	m_Center = c;
	m_Plan.centre = m_Center;
	double slope; bool wet;
	double rough = Roughness(m_Center, m_Recipe.radius + 20, slope, wet);
	Log(QString("center %1, %2 height %3 m roughness %4 m slope %5%")
		.arg(m_Center.x, 0, 'f', 0).arg(m_Center.y, 0, 'f', 0).arg(H(m_Center), 0, 'f', 1).arg(rough, 0, 'f', 2)
		.arg(slope * 100, 0, 'f', 1));
}

void Builder::ChooseGate()
{
	double best = BIG;
	int N = 24;
	double jitter = Uniform(m_Rng, 0, 2 * PI / N);
	for(int k = 0; k < N; k++)
	{
		double a = jitter + 2 * PI * k / N;
		double worst = 0, climb = 0, prev = H(m_Center + V2::Dir(a) * (m_Recipe.radius * 0.3));
		bool wet = false;
		for(double r = m_Recipe.radius * 0.3 + 5; r <= m_Recipe.radius + 45; r += 5)
		{
			const V2 p = m_Center + V2::Dir(a) * r;
			double z = H(p);
			worst = MAX(fabs(z - prev) / 5, worst);
			climb += fabs(z - prev);
			prev = z;
			wet = wet || m_Terrain.IsWater(p.x, p.y);
		}
		double s = (wet ? 1000000. : 0) + worst * 100 + climb * 0.5 + Uniform(m_Rng, 0, 2);
		if(s < best) { best = s; m_GateAngle = a; }
	}
}

bool Builder::PlaceHeadquarters()
{
	const Blueprint* bp = Pick(Headquarters);
	if(!bp)
	{
		Log("no headquarters blueprint");
		return false;
	}
	Placement bestPl;
	double best = BIG;
	for(int i = 0; i < 300; i++)
	{
		Placement pl;
		pl.bp = bp;
		pl.yaw = YawFacing(V2::Dir(m_GateAngle)) + Uniform(m_Rng, -0.08, 0.08);

		const V2 c = m_Center + V2::Dir(Uniform(m_Rng, 0, 2 * PI)) * Uniform(m_Rng, 0, m_Recipe.radius * 0.3);
		pl.at = c - Rotate(SiteCenterLocal(*bp), pl.yaw);
		if(!Accept(pl, true))
			continue;
		double s = pl.gradeRange * 5 + (c - m_Center).Length() * 0.05;
		if(s < best) { best = s; bestPl = pl; }
	}
	if(!bestPl.bp)
	{
		Log("headquarters: no flat plot");
		return false;
	}
	Commit(bestPl);
	return true;
}

bool Builder::SegmentOk(const QVector<V2>& pts, const QVector<double>& zp, const QVector<bool>& blocked, int ia, int ib,
	double cutLimit) const
{
	const V2 a = pts[ia], b = pts[ib];
	bool lastLeg = ib == pts.size() - 1;
	double len = (b - a).Length();
	if(len < 0.1) return true;
	double za = zp[ia], zb = zp[ib];
	if(fabs(zb - za) / len > m_Recipe.roadMaxSlope) return false;
	for(double s = 1.0; s < len; s += 1.5)
	{
		const V2 p = a + (b - a) * (s / len);
		if(fabs(H(p) - (za + (zb - za) * s / len)) > cutLimit) return false;
		if(s > 3 && (len - s) > (lastLeg ? 3 : 0))
		{
			int i, j;
			if(m_Grid.Cell(p, i, j) && blocked[j * m_Grid.n + i]) return false;
		}
	}
	return true;
}

bool Builder::RouteRoad(V2 from, const V2* to, double width, const QString& kind, double goalRadius, bool keepInside,
	double fromZ, int* steepOut)
{
	int n = m_Grid.n;

	QVector<bool> blocked(n * n, false);
	for(int j = 0; j < n; j++)
		for(int i = 0; i < n; i++)
		{
			int id = j * n + i;
			const V2 p = m_Grid.Center(i, j);
			if(m_Grid.water[id]) { blocked[id] = true; continue; }
			if(keepInside && !m_Perimeter.isEmpty() && !InsidePolygon(m_Perimeter, p)) { blocked[id] = true; continue; }
			for(QList<Quad>::const_iterator si = m_Sites.cbegin(); si != m_Sites.cend(); si++)
			{
				const Quad& s = *si;
				const V2 m = (s.p[0] + s.p[2]) * 0.5;
				if((p - m).Length() > (s.p[2] - s.p[0]).Length() / 2 + width / 2 + 1.5)
					continue;
				Quad g = s;
				const V2 mid = m;
				for(int k = 0; k < 4; k++)
					g.p[k] = g.p[k] + (g.p[k] - mid).Unit() * (width / 2 + 1.0) * 1.42;
				if(Inside(g, p)) { blocked[id] = true; break; }
			}
		}
	int si, sj;
	if(!m_Grid.Cell(from, si, sj))
		return false;

	for(int dj = -1; dj <= 1; dj++)
		for(int di = -1; di <= 1; di++)
		{
			int i = si + di, j = sj + dj;
			if(i >= 0 && j >= 0 && i < n && j < n && !m_Grid.water[j * n + i])
				blocked[j * n + i] = false;
		}

	QVector<bool> goal(n * n, false);
	bool anyGoal = false;
	if(to)
	{
		int gi, gj;
		if(m_Grid.Cell(*to, gi, gj)) { goal[gj * n + gi] = true; blocked[gj * n + gi] = false; anyGoal = true; }
	}
	else
		for(int j = 0; j < n; j++)
			for(int i = 0; i < n; i++)
			{
				const V2 p = m_Grid.Center(i, j);
				if((p - m_Center).Length() > goalRadius)
					continue;
				for(QList<Road>::const_iterator ri = m_Plan.roads.cbegin(); ri != m_Plan.roads.cend(); ri++)
					if(PointSegDist(p, ri->a, ri->b) <= ri->width / 2)
					{
						goal[j * n + i] = true; anyGoal = true;
						break;
					}
			}
	if(!anyGoal)
		return false;

	QVector<double> dist(n * n, BIG);
	QVector<int> prev(n * n, -1);
	typedef std::pair<double, int> Item;
	std::priority_queue<Item, std::vector<Item>, std::greater<Item> > q;
	int start = sj * n + si;
	dist[start] = 0;
	q.push(Item(0, start));
	int reached = -1;
	while(!q.empty())
	{
		const Item it = q.top(); q.pop();
		if(it.first > dist[it.second]) continue;
		int ci = it.second % n, cj = it.second / n;
		if(goal[it.second] && it.second != start) { reached = it.second; break; }
		for(int dj = -1; dj <= 1; dj++)
			for(int di = -1; di <= 1; di++)
			{
				if(!di && !dj) continue;
				int i = ci + di, j = cj + dj;
				if(i < 0 || j < 0 || i >= n || j >= n) continue;
				int id = j * n + i;
				if(blocked[id]) continue;
				double d = m_Grid.cell * ((di && dj) ? 1.41421356 : 1.0);
				double slope = fabs(m_Grid.h[id] - m_Grid.h[it.second]) / d;
				double c = d * (1 + 25 * slope * slope);
				if(slope > m_Recipe.roadMaxSlope)
					c += d * 40 * (slope - m_Recipe.roadMaxSlope) / m_Recipe.roadMaxSlope;
				if(dist[it.second] + c < dist[id])
				{
					dist[id] = dist[it.second] + c;
					prev[id] = it.second;
					q.push(Item(dist[id], id));
				}
			}
	}
	if(reached < 0)
		return false;
	QVector<V2> pts;
	for(int id = reached; id != -1; id = prev[id])
		pts.prepend(m_Grid.Center(id % n, id / n));
	pts[0] = from;
	if(to)
		pts.last() = *to;
	else
	{
		const V2 join = NearestRoadPoint(pts.last(), 0, goalRadius + 10);
		if(pts.size() > 2)
			pts.last() = join;
		else
			pts << join;
	}

	double endZ = to ? H(*to) : RoadZ(pts.last());
	int last = pts.size() - 1;

	QVector<double> zp(pts.size()), along(pts.size(), 0);
	for(int k = 0; k <= last; k++)
	{
		zp[k] = H(pts[k]);
		if(k) along[k] = along[k - 1] + (pts[k] - pts[k - 1]).Length();
	}
	if(!qIsNaN(fromZ)) zp[0] = fromZ;
	zp[last] = endZ;
	for(int pass = 0; pass < 4; pass++)
	{
		for(int k = 1; k <= last; k++)
		{
			double m = m_Recipe.roadMaxSlope * (along[k] - along[k - 1]);
			if(k < last || pass) zp[k] = MAX(MIN(zp[k - 1] + m, zp[k]), zp[k - 1] - m);
		}
		zp[last] = endZ;
		for(int k = last - 1; k >= 0; k--)
		{
			double m = m_Recipe.roadMaxSlope * (along[k + 1] - along[k]);
			zp[k] = MAX(MIN(zp[k + 1] + m, zp[k]), zp[k + 1] - m);
		}
		if(!qIsNaN(fromZ)) zp[0] = fromZ;
	}

	int i = 0;
	int steep = 0;
	while(i < pts.size() - 1)
	{
		int j = pts.size() - 1;
		while(j > i + 1 && !SegmentOk(pts, zp, blocked, i, j, m_Recipe.roadMaxCut))
			j--;
		if(j == i + 1 && !SegmentOk(pts, zp, blocked, i, j, m_Recipe.roadMaxCut))
		{
			int k = pts.size() - 1;
			while(k > i + 1 && !SegmentOk(pts, zp, blocked, i, k, m_Recipe.roadMaxCut * 3))
				k--;
			j = k;
		}
		Road r;
		r.a = pts[i]; r.b = pts[j];
		r.za = zp[i]; r.zb = zp[j];
		r.width = width;
		r.kind = kind;
		double len = (r.b - r.a).Length();
		if(len > 0.5)
		{
			if(fabs(r.zb - r.za) / len > m_Recipe.roadMaxSlope) steep++;
			m_Plan.roads << r;
		}
		i = j;
	}
	if(steepOut)
		*steepOut = steep;
	else if(steep)
		Log(QString("%1 road: %2 steep segments over %3%").arg(kind).arg(steep)
			.arg(m_Recipe.roadMaxSlope * 100, 0, 'f', 0));
	return true;
}

double Builder::Score(int kind, const Placement& p) const
{
	switch(kind)
	{
	case ScoreAirTerminal:
		return p.gradeRange * 8 - CenterDistance(p) * 3;
	case ScoreMotorPool:
	{
		double d; NearestRoadPoint(p.at, &d); return d * 0.15 + Bearing(p) * -3;
	}
	case ScoreBarracks:
		return CenterDistance(p) * 6;
	case ScoreGenerator:
		return Bearing(p) * 8;
	case ScoreRadar:
		return -p.z * 1.5;
	case ScoreWeapon:
	{
		double s = -p.z * 0.8 - Bearing(p) * 4;
		for(QList<Placement>::const_iterator oi = m_Plan.buildings.cbegin(); oi != m_Plan.buildings.cend(); oi++)
			if(oi->bp->role == WeaponSystem && (oi->at - p.at).Length() < 45)
				s += 40;
		return s;
	}
	}
	return 0;
}

const Placement* Builder::Place(Role role, double rin, double rout, int scoreKind, double spurWidth, const QString& spurKind,
	int samples)
{
	const Blueprint* bp = Pick(role);
	if(!bp)
	{
		Log(RoleName(role) + ": no blueprint");
		return 0;
	}
	QList<Cand> cands;
	for(int k = 0; k < samples; k++)
	{
		Placement pl;
		pl.bp = bp;
		const V2 c = m_Center + V2::Dir(Uniform(m_Rng, 0, 2 * PI)) * (m_Recipe.radius * Uniform(m_Rng, rin, rout));

		const V2 road = NearestRoadPoint(c, 0, m_Recipe.radius);
		const V2 dir = (road - c).Length() > 1 ? (road - c).Unit() : (m_Center - c).Unit();
		pl.yaw = YawFacing(dir);
		pl.at = c - Rotate(SiteCenterLocal(*bp), pl.yaw);
		if(!Accept(pl, true))
			continue;
		Cand cd;
		cd.pl = pl;
		cd.s = Score(scoreKind, pl) + pl.gradeRange * 4 + Uniform(m_Rng, 0, 3);
		cands << cd;
	}
	std::sort(cands.begin(), cands.end(), CandLess);
	int tries = MIN(8, cands.size());
	for(int k = 0; k < tries; k++)
	{
		const Placement& pl = cands[k].pl;
		Commit(pl);
		int roadsBefore = m_Plan.roads.size();
		int steep = 0;
		if(RouteRoad(Driveway(pl), 0, spurWidth, spurKind, m_Recipe.radius + 5, !m_Perimeter.isEmpty(), pl.z, &steep) &&
				(!steep || k == tries - 1))
		{
			if(steep)
				Log(QString("%1 spur: %2 steep segments over %3%").arg(RoleName(role)).arg(steep)
					.arg(m_Recipe.roadMaxSlope * 100, 0, 'f', 0));
			return &m_Plan.buildings.last();
		}

		while(m_Plan.roads.size() > roadsBefore) m_Plan.roads.removeLast();
		m_Plan.buildings.removeLast();
		m_Sites.removeLast();
	}
	Log(QString("%1: no plot, %2 candidates").arg(RoleName(role)).arg(cands.size()));
	return 0;
}

void Builder::BuildPerimeter()
{
	QVector<V2> pts;
	for(QList<Quad>::const_iterator si = m_Sites.cbegin(); si != m_Sites.cend(); si++)
		for(int k = 0; k < 4; k++)
			pts << si->p[k];
	const QVector<V2> hull = Hull(pts);
	int k = Int(m_Rng, m_Recipe.towersMin, m_Recipe.towersMax);
	double phase = m_GateAngle + PI / k + Uniform(m_Rng, -0.15, 0.15);
	double margin = 14;
	QVector<V2> normals;
	QVector<double> offsets;
	for(int i = 0; i < k; i++)
	{
		const V2 nrm = V2::Dir(phase + 2 * PI * i / k + Uniform(m_Rng, -0.12, 0.12));
		double h = -BIG;
		for(QVector<V2>::const_iterator hi = hull.cbegin(); hi != hull.cend(); hi++)
			h = MAX((*hi - m_Center).Dot(nrm), h);
		normals << nrm;
		offsets << h + margin;
	}
	m_Perimeter.clear();
	for(int i = 0; i < k; i++)
	{
		const V2 n1 = normals[i], n2 = normals[(i + 1) % k];
		double d1 = offsets[i], d2 = offsets[(i + 1) % k];
		double den = n1.Cross(n2);

		const V2 p((d1 * n2.y - d2 * n1.y) / den, (n1.x * d2 - n2.x * d1) / den);
		m_Perimeter << m_Center + p;
	}
	m_Plan.perimeter = m_Perimeter;
}

void Builder::EmitWall(V2 a, V2 b, int depth)
{
	double len = (b - a).Length();
	if(len < 2)
		return;
	double za = H(a), zb = H(b);
	double worst = 0;
	V2 worstP;
	bool wet = false;
	for(double s = 1; s < len; s += 1.5)
	{
		const V2 p = a + (b - a) * (s / len);
		double dev = H(p) - (za + (zb - za) * s / len);
		double over = dev > 0 ? dev / m_Recipe.wallLift : -dev / m_Recipe.wallSink;
		if(over > worst) { worst = over; worstP = p; }
		wet = wet || m_Terrain.IsWater(p.x, p.y);
	}
	if(wet && depth > 6)
		return;
	if((worst > 1 || wet || len > 200) && len > 6 && depth < 12)
	{
		const V2 m = (worst > 1) ? worstP : (a + b) * 0.5;
		EmitWall(a, m, depth + 1);
		EmitWall(m, b, depth + 1);
		return;
	}
	WallRun w;
	w.a = a; w.b = b; w.za = za; w.zb = zb;
	m_Plan.walls << w;
}

void Builder::BuildWalls()
{
	const Blueprint* tower = Pick(GunTower);
	QVector<double> trim(m_Perimeter.size(), 0);
	if(tower)
		for(int i = 0; i < m_Perimeter.size(); i++)
		{
			const V2 v = m_Perimeter[i];
			Placement best;
			double bestS = BIG;

			double was = m_Recipe.maxGrade;
			m_Recipe.maxGrade *= 1.5;
			for(double dy = -18; dy <= 18; dy += 2)
				for(double dx = -18; dx <= 18; dx += 2)
				{
					double d = sqrt(dx * dx + dy * dy);
					if(d > 18)
						continue;
					Placement pl;
					pl.bp = tower;
					const V2 c = v + V2(dx, dy);
					pl.yaw = YawFacing((m_Center - c).Unit());
					pl.at = c - Rotate(SiteCenterLocal(*tower), pl.yaw);
					if(!Accept(pl, false, 2, false))
						continue;
					double s = d + pl.gradeRange * 3;
					if(s < bestS) { bestS = s; best = pl; }
				}
			m_Recipe.maxGrade = was;
			if(!best.bp)
			{
				Log(QString("gun tower %1: no ground").arg(i));
				continue;
			}
			m_Perimeter[i] = best.at + Rotate(SiteCenterLocal(*tower), best.yaw);
			Commit(best);

			trim[i] = 0;
		}
	m_Plan.perimeter = m_Perimeter;

	for(int i = 0; i < m_Perimeter.size(); i++)
	{
		const V2 a = m_Perimeter[i], b = m_Perimeter[(i + 1) % m_Perimeter.size()];
		double len = (b - a).Length();
		const V2 u = (b - a).Unit();
		QList<Gap> gaps;
		for(QList<Road>::const_iterator ri = m_Plan.roads.cbegin(); ri != m_Plan.roads.cend(); ri++)
		{
			const Road& r = *ri;
			V2 x;
			if(!SegsCross(a, b, r.a, r.b, &x))
				continue;

			double sinA = MAX(fabs((r.b - r.a).Unit().Cross(u)), 0.3);
			double half = r.width / 2 / sinA + 2;
			double s = (x - a).Dot(u);
			Gap gp;
			gp.s0 = s - half;
			gp.s1 = s + half;
			gaps << gp;
			if(r.kind == "main")
				m_Plan.gates << x;
		}
		std::sort(gaps.begin(), gaps.end(), GapLess);
		double s = trim[i];
		for(QList<Gap>::const_iterator gi = gaps.cbegin(); gi != gaps.cend(); gi++)
		{
			if(gi->s0 > s)
				EmitWall(a + u * s, a + u * gi->s0);
			s = MAX(gi->s1, s);
		}
		double end = len - trim[(i + 1) % m_Perimeter.size()];
		if(end > s)
			EmitWall(a + u * s, a + u * end);
	}

	const QList<Placement> towers = m_Plan.buildings;
	for(QList<Placement>::const_iterator pi = towers.cbegin(); pi != towers.cend(); pi++)
		if(pi->bp->role == GunTower)
			RouteRoad(Driveway(*pi), 0, 3, "path", BIG, true, pi->z);
}

void Builder::PlaceGuardPosts()
{
	const Blueprint* bp = Pick(GuardPost);
	if(!bp)
		return;
	for(QList<V2>::const_iterator gi = m_Plan.gates.cbegin(); gi != m_Plan.gates.cend(); gi++)
	{
		const V2& gate = *gi;
		const V2 in = (m_Center - gate).Unit();
		Placement best;
		double bestS = BIG;
		for(int k = 0; k < 300; k++)
		{
			const V2 c = gate + in * Uniform(m_Rng, 7, 28) + in.Left() * (Uniform(m_Rng, 6, 22) * (k % 2 ? 1 : -1));
			Placement pl;
			pl.bp = bp;
			const V2 r = NearestRoadPoint(c);
			pl.yaw = YawFacing((r - c).Unit());
			pl.at = c - Rotate(SiteCenterLocal(*bp), pl.yaw);
			if(!Accept(pl, false, 2))
				continue;
			double s = (c - gate).Length() + pl.gradeRange * 4;
			if(s < bestS) { bestS = s; best = pl; }
		}
		if(!best.bp)
		{
			Log("guard post: no plot");
			continue;
		}
		Commit(best);
		RouteRoad(Driveway(best), 0, 3, "path", BIG, true, best.z);
	}
}

static double PoolRadius(const Blueprint& bp, double level)
{
	if(bp.lightKQ <= 0 && bp.lightKL <= 0)
		return 20;
	double target = 1 / level;
	double d = bp.lightKQ > 0 ? (-bp.lightKL + sqrt(bp.lightKL * bp.lightKL + 4 * bp.lightKQ * target)) / (2 * bp.lightKQ)
		: target / bp.lightKL;
	double r = d > bp.lightHeight ? sqrt(d * d - bp.lightHeight * bp.lightHeight) : 0;
	if(bp.lightCosOuter > -1 && bp.lightCosOuter < 1)
	{
		double half = acos(MAX(MIN(1.0, bp.lightCosOuter), -1.0));
		if(half < PI / 2)
			r = MIN(r, bp.lightHeight * tan(half));
	}
	return r;
}

bool Builder::TakeLight(const Placement& pl0, const Blueprint* bp, QVector<Spot>& ground, double reach)
{
	Placement pl = pl0;
	if(!Accept(pl, false, 0.5, true, 0.3))
		return false;
	Commit(pl);
	const V2 c = pl.at + Rotate(SiteCenterLocal(*bp), pl.yaw);
	for(int k = 0; k < ground.size(); k++)
		if((ground[k].p - c).Length() <= reach)
			ground[k].lit = true;
	return true;
}

void Builder::PlaceFloodLights()
{
	const Blueprint* bp = Pick(FloodLight);
	if(!bp || m_Perimeter.isEmpty())
		return;
	double pool = PoolRadius(*bp, m_Recipe.lightLevel);
	m_Plan.lightPool = pool;
	double reach = pool / m_Recipe.lightOverlap * m_Recipe.lightSpread;
	double half = MAX(MAX(fabs(bp->maxY), fabs(bp->minY)), MAX(fabs(bp->maxX), fabs(bp->minX)));

	QVector<Spot> ground;
	double xmin = BIG, xmax = -BIG, ymin = BIG, ymax = -BIG;
	for(QVector<V2>::const_iterator vi = m_Perimeter.cbegin(); vi != m_Perimeter.cend(); vi++)
	{
		const V2& v = *vi;
		xmin = MIN(xmin, v.x); xmax = MAX(v.x, xmax); ymin = MIN(ymin, v.y); ymax = MAX(v.y, ymax);
	}
	for(double y = ymin; y <= ymax; y += 3)
		for(double x = xmin; x <= xmax; x += 3)
		{
			const V2 p(x, y);
			if(!InsidePolygon(m_Perimeter, p) || m_Terrain.IsWater(x, y))
				continue;
			bool inSite = false, nearSite = false;
			for(QList<Quad>::const_iterator qi = m_Sites.cbegin(); qi != m_Sites.cend(); qi++)
			{
				if(Inside(*qi, p)) { inSite = true; break; }
				if(SegQuadDist(p, p, *qi) < 6) nearSite = true;
			}
			if(inSite)
				continue;
			bool onRoad = false;
			for(QList<Road>::const_iterator ri = m_Plan.roads.cbegin(); ri != m_Plan.roads.cend(); ri++)
				if(PointSegDist(p, ri->a, ri->b) <= ri->width / 2 + 1.5) { onRoad = true; break; }
			Spot sp;
			sp.p = p;
			sp.w = onRoad ? 3.0 : nearSite ? 2.0 : 1.0;
			sp.lit = false;
			ground << sp;
		}
	double total = 0;
	for(QVector<Spot>::const_iterator gi = ground.cbegin(); gi != ground.cend(); gi++)
		total += gi->w;

	QVector<V2> cand;
	for(QList<Road>::const_iterator ri = m_Plan.roads.cbegin(); ri != m_Plan.roads.cend(); ri++)
	{
		const Road& r = *ri;
		double len = (r.b - r.a).Length();
		const V2 u = len > 0 ? (r.b - r.a).Unit() : V2(1, 0);
		for(double s = 0; s <= len; s += 4)
			for(int side = 1; side >= -1; side -= 2)
				cand << r.a + u * s + u.Left() * ((r.width / 2 + half + 0.5) * side);
	}

	QVector<Option> options;
	for(QVector<V2>::const_iterator ci = cand.cbegin(); ci != cand.cend(); ci++)
	{
		const V2& c = *ci;
		if(!InsidePolygon(m_Perimeter, c))
			continue;
		Placement pl;
		pl.bp = bp;
		const V2 r = NearestRoadPoint(c);
		pl.yaw = YawFacing((r - c).Length() > 0.5 ? (r - c).Unit() : V2(0, 1));
		pl.at = c - Rotate(SiteCenterLocal(*bp), pl.yaw);
		if(!Accept(pl, false, 0.5, true, 0.3))
			continue;
		Option o;
		o.pl = pl;
		for(int k = 0; k < ground.size(); k++)
			if((ground[k].p - c).Length() <= reach)
				o.covers << k;
		options << o;
	}

	int placed = 0;
	for(QList<V2>::const_iterator gi = m_Plan.gates.cbegin(); gi != m_Plan.gates.cend(); gi++)
	{
		const V2& g = *gi;
		const V2 in = (m_Center - g).Unit();
		for(int sd = 1; sd >= -1; sd -= 2)
		{
			const V2 c = g + in * (half + 4) + in.Left() * ((7 + half) * sd);
			Placement pl;
			pl.bp = bp;
			pl.yaw = YawFacing((g - c).Unit());
			pl.at = c - Rotate(SiteCenterLocal(*bp), pl.yaw);
			if(InsidePolygon(m_Perimeter, c) && TakeLight(pl, bp, ground, reach))
				placed++;
		}
	}

	while(placed < m_Recipe.floodLightsMax)
	{
		int best = -1;
		double bestGain = 0;
		for(int k = 0; k < options.size(); k++)
		{
			double gain = 0;
			const QVector<int>& covers = options[k].covers;
			for(QVector<int>::const_iterator ci = covers.cbegin(); ci != covers.cend(); ci++)
				if(!ground[*ci].lit && ground[*ci].w >= 3)
					gain += ground[*ci].w;
			if(gain > bestGain) { bestGain = gain; best = k; }
		}
		if(best < 0 || bestGain < 6)
			break;
		const Placement pl = options[best].pl;
		options.remove(best);
		if(TakeLight(pl, bp, ground, reach))
			placed++;
	}

	QList<V2> posts;
	for(QList<Placement>::const_iterator pi = m_Plan.buildings.cbegin(); pi != m_Plan.buildings.cend(); pi++)
		if(pi->bp->role == FloodLight)
			posts << pi->at + Rotate(SiteCenterLocal(*bp), pi->yaw);
	double litW = 0, roadW = 0, roadLit = 0;
	for(QVector<Spot>::const_iterator gi = ground.cbegin(); gi != ground.cend(); gi++)
	{
		bool inPool = false;
		for(QList<V2>::const_iterator pi = posts.cbegin(); pi != posts.cend(); pi++)
			if((gi->p - *pi).Length() <= pool) { inPool = true; break; }
		if(inPool) litW += gi->w;
		if(gi->w >= 3) { roadW += gi->w; if(inPool) roadLit += gi->w; }
	}
	Log(QString("flood lights: pool %1 m level %2, %3 posts, roads %4% lit, ground %5% lit").arg(pool, 0, 'f', 1).arg(m_Recipe.lightLevel).arg(placed)
		.arg(roadW > 0 ? 100 * roadLit / roadW : 0, 0, 'f', 0).arg(total > 0 ? 100 * litW / total : 0, 0, 'f', 0));
}

Plan Builder::Run(V2 nearPt, double searchRadius, double minDistance)
{
	int pick = Int(m_Rng, 0, 99);
	m_Plan.surface = pick < 35 ? Concrete : pick < 60 ? Asphalt : pick < 85 ? Dirt : Grade;

	const QList<V2> centers = ChooseCenters(nearPt, searchRadius, minDistance);
	bool placed = false;
	for(int k = 0; k < centers.size() && !placed; k++)
	{
		m_Plan.log.clear();
		SetCenter(centers[k]);
		ChooseGate();
		placed = PlaceHeadquarters();
	}
	if(!placed)
	{
		m_Recipe.maxGrade *= 1.8;
		for(int k = 0; k < centers.size() && !placed; k++)
		{
			m_Plan.log.clear();
			SetCenter(centers[k]);
			ChooseGate();
			placed = PlaceHeadquarters();
		}
		if(placed)
			Log(QString("rough ground, grade up to %1 m").arg(m_Recipe.maxGrade, 0, 'f', 1));
	}
	if(!placed)
		return m_Plan;
	BuildGrid();
	const Placement hq = m_Plan.buildings.first();
	const V2 gateDir = V2::Dir(m_GateAngle);

	V2 mainStart = Driveway(hq);
	{
		const V2 f = hq.Front();
		const V2 a = Driveway(hq), b = a + f * 18;
		Quad sq;
		sq.p[0] = a + f.Left() * 10;
		sq.p[1] = a - f.Left() * 10;
		sq.p[2] = b - f.Left() * 10;
		sq.p[3] = b + f.Left() * 10;
		double lo, hi; bool wet;
		Ground(sq, lo, hi, wet);
		if(!wet && hi - lo < m_Recipe.maxGrade)
		{
			Road r;
			r.a = a; r.b = b; r.za = r.zb = hq.z; r.width = 20; r.slab = true; r.kind = "square";
			m_Plan.roads << r;
			mainStart = b;
		}
	}
	const V2 outside = m_Center + gateDir * (m_Recipe.radius + 45);
	if(!RouteRoad(mainStart, &outside, 10, "main", BIG, false, m_Plan.roads.isEmpty() ? hq.z : m_Plan.roads.last().zb))
		Log("main road: no route out");

	if(m_Recipe.gatesMax > 1 && Int(m_Rng, 0, 99) < 55)
	{
		double best = BIG, bestA = 0;
		for(int k = 0; k < 16; k++)
		{
			double a = m_GateAngle + PI * 2 / 3 + (PI * 2 / 3) * k / 15;
			double worst = 0, prev = H(m_Center + V2::Dir(a) * (m_Recipe.radius * 0.5));
			bool wet = false;
			for(double r = m_Recipe.radius * 0.5 + 5; r <= m_Recipe.radius + 45; r += 5)
			{
				const V2 p = m_Center + V2::Dir(a) * r;
				worst = MAX(fabs(H(p) - prev) / 5, worst);
				prev = H(p);
				wet = wet || m_Terrain.IsWater(p.x, p.y);
			}
			double s = (wet ? 1000000. : 0) + worst * 100 + Uniform(m_Rng, 0, 3);
			if(s < best) { best = s; bestA = a; }
		}
		if(best < 1000000.)
		{
			const V2 out2 = m_Center + V2::Dir(bestA) * (m_Recipe.radius + 45);
			if(!RouteRoad(out2, 0, 10, "main", m_Recipe.radius * 0.6, false))
				Log("second gate: no route in");
		}
	}

	if(Int(m_Rng, 0, 99) < m_Recipe.airTerminalChance)
		Place(AirTerminal, 0.4, 0.95, ScoreAirTerminal, 10, "spur", 400);
	Place(MotorPool, 0.3, 0.85, ScoreMotorPool, 10, "spur");
	int barracks = Int(m_Rng, m_Recipe.barracksMin, m_Recipe.barracksMax);
	for(int i = 0; i < barracks; i++)
		Place(Barracks, 0.25, 0.75, ScoreBarracks, 6, "spur");
	Place(Generator, 0.3, 0.85, ScoreGenerator, 6, "spur");
	Place(Radar, 0.3, 0.9, ScoreRadar, 6, "spur");
	int weapons = Int(m_Rng, m_Recipe.weaponMin, m_Recipe.weaponMax);
	for(int i = 0; i < weapons; i++)
		Place(WeaponSystem, 0.45, 0.95, ScoreWeapon, 6, "spur");

	BuildPerimeter();
	BuildWalls();
	PlaceGuardPosts();
	PlaceFloodLights();

	QMap<QString, int> count;
	double worstGrade = 0;
	for(QList<Placement>::const_iterator pi = m_Plan.buildings.cbegin(); pi != m_Plan.buildings.cend(); pi++)
	{
		count[RoleName(pi->bp->role)]++;
		worstGrade = MAX(pi->gradeRange, worstGrade);
	}
	QStringList parts;
	for(QMap<QString, int>::const_iterator it = count.cbegin(); it != count.cend(); it++)
		parts << QString("%1 %2").arg(it.value()).arg(it.key());
	double roadLen = 0, steepest = 0;
	for(QList<Road>::const_iterator ri = m_Plan.roads.cbegin(); ri != m_Plan.roads.cend(); ri++)
	{
		double len = (ri->b - ri->a).Length();
		roadLen += len;
		if(!ri->slab && len > 1)
			steepest = MAX(fabs(ri->zb - ri->za) / len, steepest);
	}
	double wallLen = 0;
	for(QList<WallRun>::const_iterator wi = m_Plan.walls.cbegin(); wi != m_Plan.walls.cend(); wi++)
		wallLen += (wi->b - wi->a).Length();
	Log(QString("surface %1, %2").arg(SurfaceName(m_Plan.surface)).arg(parts.join(", ")));
	Log(QString("roads %1, %2 m, steepest %3%. walls %4, %5 m. gates %6. worst grade %7 m")
		.arg(m_Plan.roads.size()).arg(roadLen, 0, 'f', 0).arg(steepest * 100, 0, 'f', 1).arg(m_Plan.walls.size())
		.arg(wallLen, 0, 'f', 0).arg(m_Plan.gates.size()).arg(worstGrade, 0, 'f', 2));
	m_Plan.ok = true;
	return m_Plan;
}

Plan Generate(const Terrain& terrain, const QList<Blueprint>& catalog, quint32 seed, const Recipe& recipe, V2 nearPt,
	double searchRadius, double minDistance)
{
	Builder b(terrain, catalog, seed, recipe);
	return b.Run(nearPt, searchRadius, minDistance);
}
}
