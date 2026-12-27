// Copyright (c) 2026 OpenShores

#include "auroadnet.h"
#include "auscface.h"
#include <QMap>
#include <algorithm>
#include <cmath>
#include <cstring>

static const double FeetPerMeterRN = 3.2808398950131;

const double AuRoadNet::VergeFeet = 8;
const double AuRoadNet::VisualLiftFeet = 0.08;
const double AuRoadNet::BridgeGapFeet = 2 * FeetPerMeterRN;
const double AuRoadNet::TunnelCoverFeet = 7 * FeetPerMeterRN;
const double AuRoadNet::HeadroomFeet = 5 * FeetPerMeterRN;
const double AuRoadNet::JoinHeightFeet = 2 * FeetPerMeterRN;
const double AuRoadNet::GroundSinkFeet = 0.5;

static const QColor s_LineWhite(255, 255, 255, 200);
static const QColor s_LineYellow(243, 187, 64, 200);
static const QColor s_NoPaint(0, 0, 0, 0);

struct AuRoadV2
{
	double x;
	double y;
	AuRoadV2() : x(0), y(0) {}
	AuRoadV2(double a, double b) : x(a), y(b) {}
};

static inline AuRoadV2 operator+(const AuRoadV2& a, const AuRoadV2& b) { return AuRoadV2(a.x + b.x, a.y + b.y); }
static inline AuRoadV2 operator-(const AuRoadV2& a, const AuRoadV2& b) { return AuRoadV2(a.x - b.x, a.y - b.y); }
static inline AuRoadV2 operator*(const AuRoadV2& a, double s) { return AuRoadV2(a.x * s, a.y * s); }
static inline double Dot2(const AuRoadV2& a, const AuRoadV2& b) { return a.x * b.x + a.y * b.y; }
static inline double Cross2(const AuRoadV2& a, const AuRoadV2& b) { return a.x * b.y - a.y * b.x; }
static inline double Len2(const AuRoadV2& a) { return sqrt(a.x * a.x + a.y * a.y); }
static inline AuRoadV2 Norm2(const AuRoadV2& a) { double l = Len2(a); return l > .000000000001 ? AuRoadV2(a.x / l, a.y / l) : AuRoadV2(1, 0); }
static inline AuRoadV2 Perp2(const AuRoadV2& a) { return AuRoadV2(-a.y, a.x); }
static inline AuRoadV2 Lerp2(const AuRoadV2& a, const AuRoadV2& b, double t) { return AuRoadV2(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t); }

typedef AuRoadNet::Frame AuRoadFrame;

static AuRoadFrame MakeFrame(const AuRoadNetWorld& w, const AuGlobeLLF& ll, double msl)
{
	AuRoadFrame f;
	f.msl = msl;
	f.o = w.LocOfLL(ll, msl);
	f.up = -w.GravityDir(f.o);
	f.up.Unit();
	AuPoint ref(0, 0, 1);
	if(fabs(f.up.Dot(ref)) > 0.9)
		ref = AuPoint(1, 0, 0);
	f.e1 = f.up.Cross(ref);
	f.e1.Unit();
	f.e2 = f.up.Cross(f.e1);
	f.e2.Unit();
	return f;
}

static inline AuRoadV2 To2(const AuRoadFrame& f, const AuPoint& p)
{
	AuPoint r = p - f.o;
	return AuRoadV2(r.Dot(f.e1), r.Dot(f.e2));
}

static inline AuPoint From2(const AuRoadFrame& f, const AuRoadV2& v)
{
	return f.o + f.e1 * v.x + f.e2 * v.y;
}

static inline AuGlobeLLF PointLL(const AuRoadNetWorld& w, const AuPoint& p)
{
	AuGlobeLLF ll;
	w.LLOfLoc(ll, p);
	return ll;
}

static inline AuRoadV2 MapLL(const AuRoadNetWorld& w, const AuRoadFrame& f, const AuGlobeLLF& ll)
{
	return To2(f, w.LocOfLL(ll, f.msl));
}

static inline AuPoint Lift(const AuRoadNetWorld& w, const AuPoint& p, double msl)
{
	AuPoint q(p);
	w.ElevateLocMSL(q, msl);
	return q;
}

static inline AuPoint UpAt(const AuRoadNetWorld& w, const AuPoint& p)
{
	AuPoint u = -w.GravityDir(p);
	u.Unit();
	return u;
}

struct AuRoadEnd
{
	int edge;
	int node;
	int other;
	AuRoadV2 base;
	AuRoadV2 d;
	AuRoadV2 l;
	double hw;
	double len;
	double T;
	double ang;
	double farNeed;
	double baseH;
	double otherH;
	int kind;
	int partner;
	int junction;

	AuRoadEnd()
		: edge(0), node(0), other(0), hw(0), len(0), T(0), ang(0), farNeed(0), baseH(0), otherH(0), kind(AuRoadNet::KindDead),
		partner(-1), junction(-1) {}
};

struct AuRoadJunction
{
	QVector<int> members;
	QVector<int> inc;
	AuRoadFrame frame;
	double h;
	QVector<bool> hasCorner;
	QVector<AuRoadV2> corner;
	QVector<QVector<AuRoadV2> > outer;

	AuRoadJunction() : h(0) {}
};

struct AuRoadOutline
{
	AuRoadV2 p;
	double h;

	AuRoadOutline() : h(0) {}
	AuRoadOutline(const AuRoadV2& pp, double hh) : p(pp), h(hh) {}
};

struct AuRoadAngleLess
{
	const QVector<AuRoadEnd>* m_Ends;

	AuRoadAngleLess(const QVector<AuRoadEnd>& ends) : m_Ends(&ends) {}
	bool operator()(int a, int b) const { return (*m_Ends)[a].ang < (*m_Ends)[b].ang; }
};

static AuRoadV2 EndPoint(const QVector<AuRoadEnd>& ents, const AuRoadEnd& c, double o)
{
	if(c.kind == AuRoadNet::KindJunction || c.kind == AuRoadNet::KindArc)
		return c.base + c.d * c.T + c.l * o;
	if(c.kind == AuRoadNet::KindMitre && c.partner >= 0)
	{
		const AuRoadEnd& b = ents[c.partner];
		AuRoadV2 p = c.l * o;
		AuRoadV2 q = b.l * (-o);
		double den = Cross2(c.d, b.d);
		double t = 0;
		if(fabs(den) > .000000001)
			t = Cross2(q - p, b.d) / den;
		double lim = c.len * 0.45;
		t = MAX(MIN(t, lim), -lim);
		return c.base + p + c.d * t;
	}
	return c.base + c.l * o;
}

static double EndHeight(const AuRoadEnd& c)
{
	if(c.kind == AuRoadNet::KindJunction || c.kind == AuRoadNet::KindArc)
		return c.baseH + (c.otherH - c.baseH) * (c.T / c.len);
	return c.baseH;
}

static void SolveJunction(QVector<AuRoadEnd>& ents, AuRoadJunction& J, bool clamp)
{
	QVector<int>& inc = J.inc;
	for(int n = 0; n < inc.size(); n++)
	{
		AuRoadEnd& c = ents[inc[n]];
		AuRoadV2 ref = c.base + c.d * MAX(10.0, c.hw);
		c.ang = atan2(ref.y, ref.x);
	}
	std::sort(inc.begin(), inc.end(), AuRoadAngleLess(ents));
	int k = inc.size();
	double minHw = 1e30;
	for(int n = 0; n < inc.size(); n++)
		minHw = MIN(ents[inc[n]].hw, minHw);
	double margin = MAX(minHw * 0.35, 3.0);
	QVector<double> tL(k, 0), sR(k, 0);
	J.hasCorner = QVector<bool>(k, false);
	J.corner = QVector<AuRoadV2>(k);
	J.outer = QVector<QVector<AuRoadV2> >(k);
	for(int i = 0; i < k; i++)
	{
		const AuRoadEnd& a = ents[inc[i]];
		const AuRoadEnd& b = ents[inc[(i + 1) % k]];
		double gap = b.ang - a.ang;
		if(gap <= 0)
			gap += 2 * PI;
		if(k == 1)
			gap = 2 * PI;
		if(gap >= PI - 0.02)
		{
			AuRoadV2 p1 = a.base + a.l * a.hw;
			AuRoadV2 p2 = b.base + b.l * (-b.hw);
			QVector<AuRoadV2> pts;
			pts.append(p1);
			double den = Cross2(a.d, b.d);
			if(fabs(den) > .000001 && gap > PI + 0.02)
			{
				AuRoadV2 w = p2 - p1;
				double t = Cross2(w, b.d) / den;
				if(t < 0 && -t < 2 * MAX(b.hw, a.hw))
					pts.append(p1 + a.d * t);
			}
			pts.append(p2);
			J.outer[i] = pts;
			continue;
		}
		AuRoadV2 pA = a.base + a.l * a.hw;
		AuRoadV2 pB = b.base + b.l * (-b.hw);
		double den = Cross2(a.d, b.d);
		if(fabs(den) < .000001)
			continue;
		AuRoadV2 w = pB - pA;
		double t = Cross2(w, b.d) / den;
		double s = Cross2(w, a.d) / den;
		if(t > 0)
			tL[i] = t;
		if(s > 0)
			sR[(i + 1) % k] = s;
		if(t > 0 || s > 0)
		{
			J.hasCorner[i] = true;
			J.corner[i] = pA + a.d * t;
		}
	}
	for(int i = 0; i < k; i++)
	{
		AuRoadEnd& c = ents[inc[i]];
		c.kind = AuRoadNet::KindJunction;
		double T = MAX(c.hw * 0.3, MAX(sR[i], tL[i])) + margin;
		double lim = MAX(c.len - c.farNeed - 5, c.len * 0.45);
		if(clamp && T > lim)
			T = lim;
		c.T = T;
	}
	for(int i = 0; i < k; i++)
	{
		if(!J.hasCorner[i])
			continue;
		const AuRoadEnd& a = ents[inc[i]];
		const AuRoadEnd& b = ents[inc[(i + 1) % k]];
		double ta = Dot2(J.corner[i] - a.base, a.d);
		double sb = Dot2(J.corner[i] - b.base, b.d);
		if(ta > a.T + 0.01 || sb > b.T + 0.01)
			J.hasCorner[i] = false;
	}
}

static QVector<AuRoadV2> Densify(const QVector<AuRoadV2>& pts, double maxLen)
{
	QVector<AuRoadV2> out;
	if(pts.isEmpty())
		return out;
	out.append(pts[0]);
	for(int i = 1; i < pts.size(); i++)
	{
		int n = MAX((int)ceil(Len2(pts[i] - pts[i - 1]) / maxLen), 1);
		for(int s = 1; s <= n; s++)
			out.append(Lerp2(pts[i - 1], pts[i], (double)s / n));
	}
	return out;
}

static int FindRoot(QVector<int>& par, int i)
{
	if(par[i] == i)
		return i;
	par[i] = FindRoot(par, par[i]);
	return par[i];
}

static const AuRoadFrame& EntryFrame(const QVector<AuRoadJunction>& juncs, const QVector<AuRoadFrame>& nodeFrame, const AuRoadEnd& c)
{
	return c.junction >= 0 ? juncs[c.junction].frame : nodeFrame[c.node];
}

static QVector<double> LaneOffsets(double hw)
{
	QVector<double> o;
	if(hw >= 2)
		o << -hw << -hw + 0.5 << -0.5 << 0.5 << hw - 0.5 << hw;
	else
		o << -hw << hw;
	return o;
}

static QVector<QColor> LanePaints(double hw)
{
	QVector<QColor> p;
	if(hw >= 2)
		p << s_LineWhite << s_NoPaint << s_LineYellow << s_NoPaint << s_LineWhite;
	else
		p << s_NoPaint;
	return p;
}

static double FanHeight(const QVector<AuRoadOutline>& outline, double jh, const AuRoadV2& q, double fallback)
{
	int no = outline.size();
	for(int i = 0; i < no; i++)
	{
		const AuRoadOutline& a = outline[i];
		const AuRoadOutline& b = outline[(i + 1) % no];
		double den = Cross2(a.p, b.p);
		if(fabs(den) < .000000000001)
			continue;
		double l1 = Cross2(q, b.p) / den;
		double l2 = Cross2(a.p, q) / den;
		double l0 = 1 - l1 - l2;
		if(l0 >= -.000001 && l1 >= -.000001 && l2 >= -.000001)
			return jh * l0 + a.h * l1 + b.h * l2;
	}
	return fallback;
}

static AuPoint FanPoint(const AuRoadFrame& F, const AuRoadOutline& a, const AuRoadOutline& b, double jh, int NF, int ii, int jj,
		double& h)
{
	double uu = (double)ii / NF;
	double vv = (double)jj / NF;
	double ww = 1 - uu - vv;
	AuRoadV2 q = a.p * uu + b.p * vv;
	h = jh * ww + a.h * uu + b.h * vv;
	return From2(F, q);
}

AuRoadNet::AuRoadNet()
{
	m_Signature = 0;
	m_Visual = true;
}

bool AuRoadNet::SnapEnd(const AuRoadNetWorld& w, const QVector<RoadIn>& roads, AuGlobeLLF& ll, double& msl, double width,
		quint8 structure)
{
	AuPoint p = w.LocOfLL(ll, 0.0);
	double best = 1e30;
	AuGlobeLLF bestLL;
	double bestMSL = 0;
	bool found = false;
	for(QVector<RoadIn>::const_iterator ri = roads.cbegin(); ri != roads.cend(); ri++)
	{
		const RoadIn& r = *ri;
		for(int end = 0; end < 2; end++)
		{
			const AuGlobeLLF& ell = end ? r.b : r.a;
			double d = p.Distance(w.LocOfLL(ell, 0.0));
			if(d <= MAX(r.w, width) / 2 && d < best)
			{
				best = d;
				bestLL = ell;
				bestMSL = end ? r.hb : r.ha;
				found = true;
			}
		}
	}
	if(!found)
	{
		for(QVector<RoadIn>::const_iterator ri = roads.cbegin(); ri != roads.cend(); ri++)
		{
			const RoadIn& r = *ri;
			AuPoint a = w.LocOfLL(r.a, 0.0);
			AuPoint b = w.LocOfLL(r.b, 0.0);
			AuPoint ab = b - a;
			double l2 = ab.Dot(ab);
			if(l2 < 1)
				continue;
			double t = (p - a).Dot(ab) / l2;
			if(t <= 0.01 || t >= 0.99)
				continue;
			AuGlobeLLF onLL;
			if(!w.LLOfLoc(onLL, a + ab * t))
				continue;
			double d = p.Distance(w.LocOfLL(onLL, 0.0));
			if((structure != StructGround || r.structure != StructGround) && fabs(r.ha
					+ (r.hb - r.ha) * t - msl) > JoinHeightFeet)
				continue;
			if(d <= r.w / 2 && d < best)
			{
				best = d;
				bestLL = onLL;
				bestMSL = r.ha + (r.hb - r.ha) * t;
				found = true;
			}
		}
	}
	if(found)
	{
		ll = bestLL;
		msl = bestMSL;
	}
	return found;
}

int AuRoadNet::NodeFor(const AuRoadNetWorld& w, const AuGlobeLLF& ll, double msl, double width)
{
	AuPoint p = w.LocOfLL(ll, 0.0);
	for(int i = 0; i < m_Nodes.size(); i++)
	{
		if(m_Nodes[i].loc0.Distance2(p) < 0.3 * 0.3)
		{
			m_Nodes[i].w = MAX(width, m_Nodes[i].w);
			return i;
		}
	}
	Node n;
	n.ll = ll;
	n.msl = msl;
	n.loc0 = p;
	n.w = width;
	m_Nodes.append(n);
	return m_Nodes.size() - 1;
}

void AuRoadNet::AddMesh(const AuRoadNetWorld& w, int ci, const AuPoint& A, const AuPoint& B, const AuPoint& C, quint8 tex,
		const QColor& paint, const AuPoint& facing, double extraLift, const AuPoint* uDir)
{
	if(!m_Visual)
		return;
	Component& cm = m_Components[ci];
	if(cm.tris.size() >= MaxComponentTris)
		return;
	AuPoint P[3] = { A, B, C };
	AuPoint geo = (P[1] - P[0]).Cross(P[2] - P[0]);
	if(geo.Dot(facing) > 0)
	{
		AuPoint swap = P[1];
		P[1] = P[2];
		P[2] = swap;
	}
	MeshTri t;
	for(int k = 0; k < 3; k++)
	{
		AuPoint up = UpAt(w, P[k]);
		bool top = fabs(facing.Dot(up)) > 0.5;
		t.p[k] = P[k] + up * (VisualLiftFeet + extraLift);
		t.n[k] = top ? up : facing;
		if(uDir)
		{
			AuPoint rel = P[k] - cm.frame.o;
			t.u[k] = (float)(rel.Dot(*uDir) / 2);
			t.v[k] = (float)(rel.Dot(cm.frame.up) / 2);
		}
		else
		{
			AuRoadV2 uv = MapLL(w, cm.frame, PointLL(w, P[k]));
			t.u[k] = (float)(uv.x / 2);
			t.v[k] = (float)(uv.y / 2);
		}
	}
	t.tex = tex;
	t.paint = paint;
	cm.tris.append(t);
}

int AuRoadNet::NewPiece(const AuRoadNetWorld& w, const AuPoint& centerPlane, double msl, quint8 mat, quint8 structure)
{
	Piece p;
	p.frame = MakeFrame(w, PointLL(w, centerPlane), msl);
	p.mat = mat;
	p.structure = structure;
	m_Pieces.append(p);
	return m_Pieces.size() - 1;
}

void AuRoadNet::AddTop(const AuRoadNetWorld& w, int pi, int ci, const AuPoint& A, double hA, const AuPoint& B, double hB,
		const AuPoint& C, double hC, quint8 tex, const QColor& paint)
{
	AuPoint LA = Lift(w, A, hA);
	AuPoint LB = Lift(w, B, hB);
	AuPoint LC = Lift(w, C, hC);
	AddMesh(w, ci, LA, LB, LC, tex, paint, UpAt(w, LA), 0);
	Piece& p = m_Pieces[pi];
	if(p.tris.size() >= MaxPieceTris)
		return;
	SurfTri st;
	AuPoint L[3] = { LA, LB, LC };
	double hs[3] = { hA, hB, hC };
	for(int k = 0; k < 3; k++)
	{
		AuRoadV2 m = MapLL(w, p.frame, PointLL(w, L[k]));
		st.x[k] = m.x;
		st.y[k] = m.y;
		st.h[k] = (float)hs[k];
	}
	p.tris.append(st);
}

void AuRoadNet::AddWall(const AuRoadNetWorld& w, int ci, const AuPoint& A, double hA, const AuPoint& B, double hB,
		const AuPoint& outward, quint8 tex)
{
	AuPoint TA = Lift(w, A, hA);
	AuPoint TB = Lift(w, B, hB);
	AuPoint BA = Lift(w, A, hA - 1.5);
	AuPoint BB = Lift(w, B, hB - 1.5);
	AddMesh(w, ci, TA, TB, BB, tex, s_NoPaint, outward, 0);
	AddMesh(w, ci, TA, BB, BA, tex, s_NoPaint, outward, 0);
}

void AuRoadNet::AddQuad(const AuRoadNetWorld& w, int ci, const AuPoint& A, double hA, const AuPoint& B, double hB,
		const AuPoint& C, double hC, const AuPoint& D, double hD, const AuPoint& facing, const AuPoint* uDir)
{
	AuPoint LA = Lift(w, A, hA);
	AuPoint LB = Lift(w, B, hB);
	AuPoint LC = Lift(w, C, hC);
	AuPoint LD = Lift(w, D, hD);
	AddMesh(w, ci, LA, LB, LC, 1, s_NoPaint, facing, 0, uDir);
	AddMesh(w, ci, LA, LC, LD, 1, s_NoPaint, facing, 0, uDir);
}

void AuRoadNet::AddSideWall(const AuRoadNetWorld& w, int ci, const AuPoint& A, const AuPoint& B, double hA0, double hA1,
		double hB0, double hB1, const AuPoint& out)
{
	AuPoint ud = B - A;
	ud.Unit();
	AddQuad(w, ci, A, hA1, B, hB1, B, hB0, A, hA0, out, &ud);
}

void AuRoadNet::Build(const AuRoadNetWorld& w, const QVector<RoadIn>& roads, quint64 signature)
{
	m_Signature = signature;
	m_Nodes.clear();
	m_Edges.clear();
	m_Pieces.clear();
	m_Components.clear();
	m_Tubes.clear();

	for(QVector<RoadIn>::const_iterator ri = roads.cbegin(); ri != roads.cend(); ri++)
	{
		const RoadIn& r = *ri;
		int a = NodeFor(w, r.a, r.ha, r.w);
		int b = NodeFor(w, r.b, r.hb, r.w);
		if(a == b)
			continue;
		Edge e;
		e.a = a;
		e.b = b;
		e.w = r.w;
		e.mat = r.mat;
		e.structure = r.structure;
		m_Edges.append(e);
	}
	if(m_Edges.isEmpty())
		return;

	for(int guard = 0; guard < 2000; guard++)
	{
		bool changed = false;
		for(int ni = 0; ni < m_Nodes.size() && !changed; ni++)
		{
			bool used = false;
			for(QVector<Edge>::const_iterator gi = m_Edges.cbegin(); gi != m_Edges.cend(); gi++)
				if(gi->a == ni || gi->b == ni)
					used = true;
			if(!used)
				continue;
			AuRoadFrame f = MakeFrame(w, m_Nodes[ni].ll, m_Nodes[ni].msl);
			for(int ei = 0; ei < m_Edges.size(); ei++)
			{
				Edge e = m_Edges[ei];
				if(e.a == ni || e.b == ni)
					continue;
				if(m_Nodes[ni].loc0.Distance(m_Nodes[e.a].loc0) + m_Nodes[ni].loc0.Distance(m_Nodes[e.b].loc0) >
						m_Nodes[e.a].loc0.Distance(m_Nodes[e.b].loc0) + 2)
					continue;
				AuRoadV2 A = MapLL(w, f, m_Nodes[e.a].ll);
				AuRoadV2 B = MapLL(w, f, m_Nodes[e.b].ll);
				AuRoadV2 d = B - A;
				double L = Len2(d);
				if(L < 1)
					continue;
				AuRoadV2 u = d * (1 / L);
				AuRoadV2 rel = AuRoadV2(0, 0) - A;
				double t = Dot2(rel, u);
				double off = Cross2(u, rel);
				if(t <= 0.5 || t >= L - 0.5 || fabs(off) > e.w / 2)
					continue;
				bool nodeStruct = e.structure != StructGround;
				for(QVector<Edge>::const_iterator gi = m_Edges.cbegin(); gi != m_Edges.cend(); gi++)
					if((gi->a == ni || gi->b == ni) && gi->structure != StructGround)
						nodeStruct = true;
				if(nodeStruct && fabs(m_Nodes[ni].msl - (m_Nodes[e.a].msl
						+ (m_Nodes[e.b].msl - m_Nodes[e.a].msl) * (t / L))) > JoinHeightFeet)
					continue;
				if(fabs(off) > 0.5)
				{
					int degree = 0;
					int otherNode = -1;
					for(QVector<Edge>::const_iterator gi = m_Edges.cbegin(); gi != m_Edges.cend(); gi++)
					{
						if(gi->a == ni || gi->b == ni)
						{
							degree++;
							otherNode = gi->a == ni ? gi->b : gi->a;
						}
					}
					AuRoadV2 target = A + u * t;
					if(degree == 1)
					{
						AuRoadV2 o2 = MapLL(w, f, m_Nodes[otherNode].ll);
						AuRoadV2 dir = Norm2(AuRoadV2(0, 0) - o2);
						double den = Cross2(dir, u);
						if(fabs(den) > 0.15)
						{
							double s = Cross2(A - o2, u) / den;
							AuRoadV2 p = o2 + dir * s;
							double tt = Dot2(p - A, u);
							if(tt > 0.5 && tt < L - 0.5 && Len2(p) <= e.w / 2 + 2 * FeetPerMeterRN)
							{
								target = p;
								t = tt;
							}
						}
					}
					if(Len2(target) > MAX(2 * FeetPerMeterRN, e.w / 2 + 2 * FeetPerMeterRN)
							|| (degree != 1 && fabs(off) > 2 * FeetPerMeterRN))
						continue;
					AuPoint P = From2(f, target);
					m_Nodes[ni].ll = PointLL(w, P);
					m_Nodes[ni].msl = m_Nodes[e.a].msl + (m_Nodes[e.b].msl - m_Nodes[e.a].msl) * (t / L);
					m_Nodes[ni].loc0 = w.LocOfLL(m_Nodes[ni].ll, 0.0);
				}
				Edge e2 = e;
				m_Edges[ei].b = ni;
				e2.a = ni;
				m_Edges.append(e2);
				changed = true;
				break;
			}
		}
		if(!changed)
			break;
	}

	for(int guard = 0; guard < 2000; guard++)
	{
		bool changed = false;
		for(int i = 0; i < m_Edges.size() && !changed; i++)
		{
			for(int j = i + 1; j < m_Edges.size() && !changed; j++)
			{
				Edge e = m_Edges[i];
				Edge g = m_Edges[j];
				if(e.a == g.a || e.a == g.b || e.b == g.a || e.b == g.b)
					continue;
				const AuPoint& ea = m_Nodes[e.a].loc0;
				const AuPoint& eb = m_Nodes[e.b].loc0;
				const AuPoint& ga = m_Nodes[g.a].loc0;
				const AuPoint& gb = m_Nodes[g.b].loc0;
				AuPoint em = (ea + eb) / 2;
				AuPoint gm = (ga + gb) / 2;
				if(em.Distance(gm) > (ea.Distance(eb) + ga.Distance(gb)) / 2 + 1)
					continue;
				AuRoadFrame f = MakeFrame(w, m_Nodes[e.a].ll, m_Nodes[e.a].msl);
				AuRoadV2 p = MapLL(w, f, m_Nodes[e.a].ll);
				AuRoadV2 r = MapLL(w, f, m_Nodes[e.b].ll) - p;
				AuRoadV2 q = MapLL(w, f, m_Nodes[g.a].ll);
				AuRoadV2 s = MapLL(w, f, m_Nodes[g.b].ll) - q;
				double den = Cross2(r, s);
				if(fabs(den) < .000000001)
					continue;
				double t = Cross2(q - p, s) / den;
				double u = Cross2(q - p, r) / den;
				double le = Len2(r);
				double lg = Len2(s);
				if(t * le < 0.5 || t * le > le - 0.5 || u * lg < 0.5 || u * lg > lg - 0.5)
					continue;
				double he = m_Nodes[e.a].msl + (m_Nodes[e.b].msl - m_Nodes[e.a].msl) * t;
				double hg = m_Nodes[g.a].msl + (m_Nodes[g.b].msl - m_Nodes[g.a].msl) * u;
				if((e.structure != StructGround || g.structure != StructGround) && fabs(he - hg) > JoinHeightFeet)
					continue;
				AuPoint P = From2(f, p + r * t);
				Node n;
				n.ll = PointLL(w, P);
				n.msl = (he + hg) / 2;
				n.loc0 = w.LocOfLL(n.ll, 0.0);
				n.w = MAX(g.w, e.w);
				m_Nodes.append(n);
				int ni = m_Nodes.size() - 1;
				Edge e2 = e;
				Edge g2 = g;
				m_Edges[i].b = ni;
				e2.a = ni;
				m_Edges[j].b = ni;
				g2.a = ni;
				m_Edges.append(e2);
				m_Edges.append(g2);
				changed = true;
			}
		}
		if(!changed)
			break;
	}

	for(int i = 0; i < m_Edges.size(); i++)
	{
		for(int j = m_Edges.size() - 1; j > i; j--)
		{
			const Edge& e = m_Edges[i];
			const Edge& g = m_Edges[j];
			if((e.a == g.a && e.b == g.b) || (e.a == g.b && e.b == g.a))
			{
				if(g.w > e.w)
				{
					m_Edges[i].w = g.w;
					m_Edges[i].mat = g.mat;
					m_Edges[i].structure = g.structure;
				}
				m_Edges.remove(j);
			}
		}
	}

	for(int guard = 0; guard < 1000; guard++)
	{
		int found = -1;
		for(int i = 0; i < m_Edges.size(); i++)
			if(m_Nodes[m_Edges[i].a].loc0.Distance(m_Nodes[m_Edges[i].b].loc0) < 6)
				found = i;
		if(found < 0)
			break;
		int keep = m_Edges[found].a;
		int drop = m_Edges[found].b;
		m_Edges.remove(found);
		for(int i = 0; i < m_Edges.size(); i++)
		{
			Edge& e = m_Edges[i];
			if(e.a == drop)
				e.a = keep;
			if(e.b == drop)
				e.b = keep;
		}
		for(int i = m_Edges.size() - 1; i >= 0; i--)
			if(m_Edges[i].a == m_Edges[i].b)
				m_Edges.remove(i);
	}

	int nn = m_Nodes.size();
	QVector<AuRoadFrame> nodeFrame(nn);
	QVector<QVector<int> > nodeEnts(nn);
	QVector<AuRoadEnd> ents;
	QMap<QPair<int, int>, int> entryIndex;
	for(int ni = 0; ni < nn; ni++)
		nodeFrame[ni] = MakeFrame(w, m_Nodes[ni].ll, m_Nodes[ni].msl);
	for(int ei = 0; ei < m_Edges.size(); ei++)
	{
		const Edge& e = m_Edges[ei];
		for(int side = 0; side < 2; side++)
		{
			int ni = side == 0 ? e.a : e.b;
			int oi = side == 0 ? e.b : e.a;
			AuRoadEnd c;
			c.edge = ei;
			c.node = ni;
			c.other = oi;
			c.base = AuRoadV2(0, 0);
			AuRoadV2 o2 = MapLL(w, nodeFrame[ni], m_Nodes[oi].ll);
			c.d = Norm2(o2);
			c.l = Perp2(c.d);
			c.len = Len2(o2);
			c.hw = e.w / 2;
			c.baseH = m_Nodes[ni].msl;
			c.otherH = m_Nodes[oi].msl;
			ents.append(c);
			nodeEnts[ni].append(ents.size() - 1);
			entryIndex[qMakePair(ei, ni)] = ents.size() - 1;
		}
	}

	for(int ni = 0; ni < nn; ni++)
	{
		Node& n = m_Nodes[ni];
		n.junction = -1;
		const QVector<int>& ne = nodeEnts[ni];
		if(ne.isEmpty())
		{
			n.kind = KindDead;
			continue;
		}
		n.kind = ne.size() == 1 ? KindDead : KindJunction;
		for(int k = 0; k < ne.size(); k++)
			ents[ne[k]].kind = KindDead;
		if(ne.size() == 2)
		{
			AuRoadEnd& A = ents[ne[0]];
			AuRoadEnd& B = ents[ne[1]];
			double phi = acos(MAX(MIN(Dot2(A.d, B.d), 1.0), -1.0)) * 180 / PI;
			if(fabs(m_Edges[A.edge].w - m_Edges[B.edge].w) < 0.01 && m_Edges[A.edge].mat == m_Edges[B.edge].mat && phi >= 120)
			{
				n.kind = KindMitre;
				A.kind = B.kind = KindMitre;
				A.partner = ne[1];
				B.partner = ne[0];
			}
		}
	}

	QMap<QPair<int, int>, double> need;
	for(int ni = 0; ni < nn; ni++)
	{
		if(m_Nodes[ni].kind != KindJunction)
			continue;
		QVector<AuRoadEnd> tmp = ents;
		AuRoadJunction J;
		J.inc = nodeEnts[ni];
		SolveJunction(tmp, J, false);
		for(int k = 0; k < J.inc.size(); k++)
			need[qMakePair(tmp[J.inc[k]].edge, ni)] = tmp[J.inc[k]].T;
	}
	for(int k = 0; k < ents.size(); k++)
	{
		AuRoadEnd& c = ents[k];
		c.farNeed = m_Nodes[c.other].kind == KindJunction ? need.value(qMakePair(c.edge, c.other), 0) : 0;
	}

	QVector<double> arcR(nn, 0);
	for(int ni = 0; ni < nn; ni++)
	{
		if(nodeEnts[ni].size() != 2)
			continue;
		AuRoadEnd& A = ents[nodeEnts[ni][0]];
		AuRoadEnd& B = ents[nodeEnts[ni][1]];
		if(fabs(m_Edges[A.edge].w - m_Edges[B.edge].w) > 0.01 || m_Edges[A.edge].mat != m_Edges[B.edge].mat)
			continue;
		double phi = acos(MAX(MIN(Dot2(A.d, B.d), 1.0), -1.0));
		if(phi >= 150 * PI / 180)
			continue;
		double turn = PI - phi;
		double tn = tan(turn / 2);
		double hw = A.hw;
		double R = hw + MAX(hw * 0.6, 10.0);
		double maxA = MIN(MAX(B.len, A.len) * 0.9, MIN(B.len - B.farNeed - 5, A.len - A.farNeed - 5));
		if(R * tn > maxA)
			R = maxA / tn;
		if(R < hw * 1.02)
		{
			if(m_Nodes[ni].kind == KindMitre)
			{
				m_Nodes[ni].kind = KindJunction;
				A.kind = B.kind = KindDead;
				A.partner = B.partner = -1;
			}
			continue;
		}
		m_Nodes[ni].kind = KindArc;
		m_Nodes[ni].reach = R * tn + hw;
		A.kind = B.kind = KindArc;
		A.partner = B.partner = -1;
		A.T = B.T = R * tn;
		arcR[ni] = R;
	}

	QVector<int> par(nn);
	for(int i = 0; i < nn; i++)
		par[i] = i;
	for(int ei = 0; ei < m_Edges.size(); ei++)
	{
		Edge& e = m_Edges[ei];
		e.internal = false;
		if(m_Nodes[e.a].kind != KindJunction || m_Nodes[e.b].kind != KindJunction)
			continue;
		double L = m_Nodes[e.a].loc0.Distance(m_Nodes[e.b].loc0);
		double Ta = need.value(qMakePair(ei, e.a), 0);
		double Tb = need.value(qMakePair(ei, e.b), 0);
		if(Ta + Tb > L * 0.9)
		{
			par[FindRoot(par, e.a)] = FindRoot(par, e.b);
			e.internal = true;
		}
	}

	QMap<int, QVector<int> > groups;
	for(int ni = 0; ni < nn; ni++)
		if(m_Nodes[ni].kind == KindJunction)
			groups[FindRoot(par, ni)].append(ni);
	QVector<AuRoadJunction> juncs;
	for(QMap<int, QVector<int> >::const_iterator gi = groups.cbegin(); gi != groups.cend(); gi++)
	{
		AuRoadJunction J;
		J.members = gi.value();
		AuPoint c(0, 0, 0);
		double h = 0;
		for(int m = 0; m < J.members.size(); m++)
		{
			int ni = J.members[m];
			c = c + w.LocOfLL(m_Nodes[ni].ll, m_Nodes[ni].msl);
			h += m_Nodes[ni].msl;
		}
		c = c / J.members.size();
		h /= J.members.size();
		J.h = h;
		J.frame = J.members.size() == 1 ? nodeFrame[J.members[0]] : MakeFrame(w, PointLL(w, c), h);
		for(int m = 0; m < J.members.size(); m++)
		{
			int ni = J.members[m];
			const QVector<int>& ne = nodeEnts[ni];
			for(int k = 0; k < ne.size(); k++)
			{
				int ci = ne[k];
				AuRoadEnd& e = ents[ci];
				if(m_Edges[e.edge].internal)
					continue;
				AuRoadV2 b2 = MapLL(w, J.frame, m_Nodes[ni].ll);
				AuRoadV2 o2 = MapLL(w, J.frame, m_Nodes[e.other].ll);
				e.base = b2;
				e.d = Norm2(o2 - b2);
				e.l = Perp2(e.d);
				e.len = Len2(o2 - b2);
				e.junction = juncs.size();
				J.inc.append(ci);
			}
			m_Nodes[ni].junction = juncs.size();
		}
		if(J.inc.isEmpty())
			continue;
		SolveJunction(ents, J, true);
		juncs.append(J);
	}

	QVector<int> comp(nn, -1);
	{
		QVector<int> cp(nn);
		for(int i = 0; i < nn; i++)
			cp[i] = i;
		for(QVector<Edge>::const_iterator gi = m_Edges.cbegin(); gi != m_Edges.cend(); gi++)
			cp[FindRoot(cp, gi->a)] = FindRoot(cp, gi->b);
		QMap<int, int> compIndex;
		for(int ni = 0; ni < nn; ni++)
		{
			bool used = false;
			for(QVector<Edge>::const_iterator gi = m_Edges.cbegin(); gi != m_Edges.cend(); gi++)
				if(gi->a == ni || gi->b == ni)
					used = true;
			if(!used)
				continue;
			int r = FindRoot(cp, ni);
			if(!compIndex.contains(r))
			{
				compIndex[r] = m_Components.size();
				Component cmp;
				cmp.ll = m_Nodes[ni].ll;
				cmp.frame = nodeFrame[ni];
				m_Components.append(cmp);
			}
			comp[ni] = compIndex[r];
		}
	}

	double section = 10 * FeetPerMeterRN;

	for(int ei = 0; ei < m_Edges.size(); ei++)
	{
		const Edge& e = m_Edges[ei];
		if(e.internal)
			continue;
		const AuRoadEnd& ca = ents[entryIndex.value(qMakePair(ei, e.a))];
		const AuRoadEnd& cb = ents[entryIndex.value(qMakePair(ei, e.b))];
		double hw = e.w / 2;
		QVector<double> offs = LaneOffsets(hw);
		QVector<QColor> paints = LanePaints(hw);
		double ha = EndHeight(ca);
		double hb = EndHeight(cb);
		QVector<AuPoint> Pa, Pb;
		for(int i = 0; i < offs.size(); i++)
		{
			double o = offs[i];
			Pa.append(From2(EntryFrame(juncs, nodeFrame, ca), EndPoint(ents, ca, o)));
			Pb.append(From2(EntryFrame(juncs, nodeFrame, cb), EndPoint(ents, cb, -o)));
		}
		double L = Pa[offs.size() / 2].Distance(Pb[offs.size() / 2]);
		int N = MAX((int)ceil(L / section), 1);
		int ci = comp[e.a];
		int nOff = offs.size();
		AuPoint mid = Pa[nOff / 2].LinearInterpolate(Pb[nOff / 2], 0.5);
		int pi = NewPiece(w, mid, (ha + hb) / 2, e.mat, e.structure);
		QVector<QVector<AuPoint> > rows(N + 1);
		QVector<double> rowH(N + 1);
		for(int r = 0; r <= N; r++)
		{
			double u = (double)r / N;
			rowH[r] = ha + (hb - ha) * u;
			for(int i = 0; i < nOff; i++)
				rows[r].append(Pa[i].LinearInterpolate(Pb[i], u));
		}
		for(int r = 0; r < N; r++)
		{
			for(int i = 0; i < nOff - 1; i++)
			{
				AddTop(w, pi, ci, rows[r][i], rowH[r], rows[r][i + 1], rowH[r], rows[r + 1][i + 1], rowH[r + 1], e.mat, paints[i]);
				AddTop(w, pi, ci, rows[r][i], rowH[r], rows[r + 1][i + 1], rowH[r + 1], rows[r + 1][i], rowH[r + 1], e.mat, paints[i]);
			}
		}
		for(int side = 0; side < 2; side++)
		{
			int si = side == 0 ? 0 : nOff - 1;
			int oi = side == 0 ? nOff - 1 : 0;
			for(int r = 0; r < N; r++)
			{
				AuPoint out = rows[r][si] - rows[r][oi];
				out.Unit();
				AddWall(w, ci, rows[r][si], rowH[r], rows[r + 1][si], rowH[r + 1], out, e.mat);
			}
		}
		for(int end = 0; end < 2; end++)
		{
			const AuRoadEnd& c = end == 0 ? ca : cb;
			if(c.kind != KindDead)
				continue;
			const QVector<AuPoint>& P = end == 0 ? Pa : Pb;
			double h = end == 0 ? ha : hb;
			AuPoint out = end == 0 ? Pa[nOff / 2] - Pb[nOff / 2] : Pb[nOff / 2] - Pa[nOff / 2];
			out.Unit();
			for(int i = 0; i < nOff - 1; i++)
				AddWall(w, ci, P[i], h, P[i + 1], h, out, e.mat);
		}
		if(e.structure != StructGround)
		{
			double DECK = 3;
			double RAIL = 3.5;
			double W = 12;
			double SLAB = HeadroomFeet + 6;
			AuPoint cA = Pa[nOff / 2];
			AuPoint cB = Pb[nOff / 2];
			double Lc = MAX(cA.Distance(cB), 1.0);
			AuPoint dir3 = cB - cA;
			dir3.Unit();
			AuPoint lat3 = Pa[nOff - 1] - Pa[0];
			lat3.Unit();
			int M = MAX((int)ceil(Lc / 5), 2);
			QVector<int> cls(M + 1, 0);
			for(int i = 0; i <= M; i++)
			{
				double u = (double)i / M;
				double h = ha + (hb - ha) * u;
				double g = w.NaturalMSL(PointLL(w, cA.LinearInterpolate(cB, u)));
				if(e.structure == StructBridge && h - g > BridgeGapFeet)
					cls[i] = 1;
				else if(e.structure == StructTunnel && g - h > TunnelCoverFeet)
					cls[i] = 2;
			}
			for(int i = 0; i <= M;)
			{
				if(cls[i] == 0)
				{
					i++;
					continue;
				}
				int j = i;
				while(j + 1 <= M && cls[j + 1] == cls[i])
					j++;
				double u0 = i == 0 ? 0 : (i - 0.5) / M;
				double u1 = j == M ? 1 : (j + 0.5) / M;
				bool in0 = u0 > 0;
				bool in1 = u1 < 1;
				if(cls[i] == 1)
				{
					double len = (u1 - u0) * Lc;
					int NS = MAX((int)ceil(len / section), 1);
					for(int r = 0; r < NS; r++)
					{
						double u = u0 + (u1 - u0) * r / NS;
						double v = u0 + (u1 - u0) * (r + 1) / NS;
						AuPoint aL = Pa[0].LinearInterpolate(Pb[0], u), aR = Pa[nOff - 1].LinearInterpolate(Pb[nOff - 1], u);
						AuPoint bL = Pa[0].LinearInterpolate(Pb[0], v), bR = Pa[nOff - 1].LinearInterpolate(Pb[nOff - 1], v);
						double hu = ha + (hb - ha) * u, hv = ha + (hb - ha) * v;
						AuPoint down = UpAt(w, aL) * -1;
						AddQuad(w, ci, aL, hu - DECK, bL, hv - DECK, bR, hv - DECK, aR, hu - DECK, down, 0);
						for(int sd = 0; sd < 2; sd++)
						{
							const AuPoint& p0 = sd == 0 ? aL : aR;
							const AuPoint& q0 = sd == 0 ? bL : bR;
							AuPoint out = lat3 * (sd == 0 ? -1.0 : 1.0);
							AddSideWall(w, ci, p0, q0, hu - DECK, hu - 1.5, hv - DECK, hv - 1.5, out);
							AuPoint pi0 = p0 - out * 0.6;
							AuPoint qi0 = q0 - out * 0.6;
							AddSideWall(w, ci, p0, q0, hu, hu + RAIL, hv, hv + RAIL, out);
							AddSideWall(w, ci, pi0, qi0, hu, hu + RAIL, hv, hv + RAIL, out * -1);
							AddQuad(w, ci, p0, hu + RAIL, q0, hv + RAIL, qi0, hv + RAIL, pi0, hu + RAIL, UpAt(w, p0), 0);
						}
					}
					for(int end = 0; end < 2; end++)
					{
						if(!(end == 0 ? in0 : in1))
							continue;
						double u = end == 0 ? u0 : u1;
						AuPoint aL = Pa[0].LinearInterpolate(Pb[0], u), aR = Pa[nOff - 1].LinearInterpolate(Pb[nOff - 1], u);
						double h = ha + (hb - ha) * u;
						double gl = MIN(w.NaturalMSL(PointLL(w, aR)), w.NaturalMSL(PointLL(w, aL))) - 3;
						AuPoint out = dir3 * (end == 0 ? -1.0 : 1.0);
						AddSideWall(w, ci, aL, aR, gl, h - DECK, gl, h - DECK, out);
						AddSideWall(w, ci, aR, aL, gl, h - DECK, gl, h - DECK, out * -1);
					}
					int np = MAX((int)floor(len / 60), len > 45 ? 1 : 0);
					for(int k = 0; k < np; k++)
					{
						double u = u0 + (u1 - u0) * (k + 1) / (np + 1);
						AuPoint c = Pa[0].LinearInterpolate(Pb[0], u).LinearInterpolate(Pa[nOff - 1].LinearInterpolate(Pb[nOff - 1], u), 0.5);
						double top = ha + (hb - ha) * u - DECK;
						double bot = w.NaturalMSL(PointLL(w, c)) - 3;
						if(top - bot < 2)
							continue;
						AuPoint ax = dir3 * 2.5;
						AuPoint lx = lat3 * MAX(hw * 0.55, 2.5);
						AuPoint C4[4] = { c - ax - lx, c + ax - lx, c + ax + lx, c - ax + lx };
						for(int q = 0; q < 4; q++)
						{
							const AuPoint& a = C4[q];
							const AuPoint& b = C4[(q + 1) % 4];
							AuPoint out = a.LinearInterpolate(b, 0.5) - c;
							out.Unit();
							AddSideWall(w, ci, a, b, bot, top, bot, top, out);
						}
					}
				}
				else
				{
					double ext = 10 / Lc;
					double t0 = in0 ? MAX(u0 - ext, 0.0) : 0;
					double t1 = in1 ? MIN(u1 + ext, 1.0) : 1;
					int NS = MAX((int)ceil((t1 - t0) * Lc / section), 1);
					for(int r = 0; r < NS; r++)
					{
						double u = t0 + (t1 - t0) * r / NS;
						double v = t0 + (t1 - t0) * (r + 1) / NS;
						AuPoint aL = Pa[0].LinearInterpolate(Pb[0], u), aR = Pa[nOff - 1].LinearInterpolate(Pb[nOff - 1], u);
						AuPoint bL = Pa[0].LinearInterpolate(Pb[0], v), bR = Pa[nOff - 1].LinearInterpolate(Pb[nOff - 1], v);
						AuPoint xL = aL - lat3 * W, xR = aR + lat3 * W, yL = bL - lat3 * W, yR = bR + lat3 * W;
						double hu = ha + (hb - ha) * u, hv = ha + (hb - ha) * v;
						AuPoint up = UpAt(w, aL);
						AddQuad(w, ci, aL, hu + HeadroomFeet, bL, hv + HeadroomFeet, bR, hv + HeadroomFeet, aR, hu + HeadroomFeet, up * -1, 0);
						AddQuad(w, ci, xL, hu + SLAB, xR, hu + SLAB, yR, hv + SLAB, yL, hv + SLAB, up, 0);
						AddSideWall(w, ci, aL, bL, hu - 1.5, hu + HeadroomFeet, hv - 1.5, hv + HeadroomFeet, lat3);
						AddSideWall(w, ci, aR, bR, hu - 1.5, hu + HeadroomFeet, hv - 1.5, hv + HeadroomFeet, lat3 * -1);
						AddSideWall(w, ci, xL, yL, hu - 1.5, hu + SLAB, hv - 1.5, hv + SLAB, lat3 * -1);
						AddSideWall(w, ci, xR, yR, hu - 1.5, hu + SLAB, hv - 1.5, hv + SLAB, lat3);
					}
					for(int end = 0; end < 2; end++)
					{
						if(!(end == 0 ? in0 : in1))
							continue;
						double u = end == 0 ? t0 : t1;
						double h = ha + (hb - ha) * u;
						AuPoint aL = Pa[0].LinearInterpolate(Pb[0], u), aR = Pa[nOff - 1].LinearInterpolate(Pb[nOff - 1], u);
						AuPoint oL = aL - lat3 * W, oR = aR + lat3 * W;
						AuPoint out = dir3 * (end == 0 ? -1.0 : 1.0);
						double topH = MAX(h + SLAB, MAX(w.NaturalMSL(PointLL(w, oR)), w.NaturalMSL(PointLL(w, oL)))) + 4;
						AddSideWall(w, ci, oL, oR, h + HeadroomFeet, topH, h + HeadroomFeet, topH, out);
						AddSideWall(w, ci, oL, aL, h - 1.5, topH, h - 1.5, topH, out);
						AddSideWall(w, ci, aR, oR, h - 1.5, topH, h - 1.5, topH, out);
					}
					Tube tb;
					AuPoint c0 = Pa[0].LinearInterpolate(Pb[0], t0).LinearInterpolate(Pa[nOff - 1].LinearInterpolate(Pb[nOff - 1], t0), 0.5);
					AuPoint c1 = Pa[0].LinearInterpolate(Pb[0], t1).LinearInterpolate(Pa[nOff - 1].LinearInterpolate(Pb[nOff - 1], t1), 0.5);
					tb.o0 = w.LocOfLL(PointLL(w, c0), 0.0);
					AuPoint e0 = w.LocOfLL(PointLL(w, c1), 0.0) - tb.o0;
					tb.len = e0.Length();
					tb.dir = e0;
					tb.dir.Unit();
					AuPoint up0 = UpAt(w, tb.o0);
					tb.lat = up0.Cross(tb.dir);
					tb.lat.Unit();
					tb.half = hw + W;
					tb.slab0 = ha + (hb - ha) * t0 + SLAB;
					tb.slab1 = ha + (hb - ha) * t1 + SLAB;
					tb.in0 = (u0 - t0) * Lc;
					tb.in1 = (u1 - t0) * Lc;
					tb.portal0 = in0;
					tb.portal1 = in1;
					m_Tubes.append(tb);
				}
				i = j + 1;
			}
		}
		Piece& p = m_Pieces[pi];
		p.center = w.LocOfLL(PointLL(w, mid), p.frame.msl);
	}

	for(int ni = 0; ni < nn; ni++)
	{
		if(m_Nodes[ni].kind != KindArc)
			continue;
		const AuRoadEnd& A = ents[nodeEnts[ni][0]];
		const AuRoadEnd& B = ents[nodeEnts[ni][1]];
		const AuRoadFrame& F = nodeFrame[ni];
		double R = arcR[ni];
		double hw = A.hw;
		QVector<double> offs = LaneOffsets(hw);
		QVector<QColor> paints = LanePaints(hw);
		quint8 mat = m_Edges[A.edge].mat;
		AuRoadV2 PA = A.base + A.d * A.T;
		AuRoadV2 PB = B.base + B.d * B.T;
		AuRoadV2 nin = Dot2(A.l, B.d) > 0 ? A.l : A.l * -1;
		AuRoadV2 C = PA + nin * R;
		double s = Dot2(A.l, nin);
		AuRoadV2 u0 = (PA - C) * (1 / R);
		AuRoadV2 u1 = (PB - C) * (1 / R);
		double sweep = atan2(Cross2(u0, u1), Dot2(u0, u1));
		int K = MAX((int)ceil(fabs(sweep) / (4 * PI / 180)), 2);
		double hA = EndHeight(A);
		double hB = EndHeight(B);
		int ci = comp[ni];
		quint8 arcStruct = m_Edges[A.edge].structure == m_Edges[B.edge].structure
				? m_Edges[A.edge].structure : (quint8)StructGround;
		int pi = NewPiece(w, F.o, m_Nodes[ni].msl, mat, arcStruct);
		int nOff = offs.size();
		QVector<QVector<AuPoint> > rows(K + 1);
		QVector<double> rowH(K + 1);
		for(int r = 0; r <= K; r++)
		{
			double t = sweep * r / K;
			AuRoadV2 u(u0.x * cos(t) - u0.y * sin(t), u0.x * sin(t) + u0.y * cos(t));
			rowH[r] = hA + (hB - hA) * r / K;
			for(int i = 0; i < nOff; i++)
				rows[r].append(From2(F, C + u * (R - s * offs[i])));
		}
		for(int r = 0; r < K; r++)
		{
			for(int i = 0; i < nOff - 1; i++)
			{
				AddTop(w, pi, ci, rows[r][i], rowH[r], rows[r][i + 1], rowH[r], rows[r + 1][i + 1], rowH[r + 1], mat, paints[i]);
				AddTop(w, pi, ci, rows[r][i], rowH[r], rows[r + 1][i + 1], rowH[r + 1], rows[r + 1][i], rowH[r + 1], mat, paints[i]);
			}
		}
		for(int side = 0; side < 2; side++)
		{
			int si = side == 0 ? 0 : nOff - 1;
			int oi = side == 0 ? nOff - 1 : 0;
			for(int r = 0; r < K; r++)
			{
				AuPoint out = rows[r][si] - rows[r][oi];
				out.Unit();
				AddWall(w, ci, rows[r][si], rowH[r], rows[r + 1][si], rowH[r + 1], out, mat);
			}
		}
		Piece& p = m_Pieces[pi];
		p.center = w.LocOfLL(m_Nodes[ni].ll, p.frame.msl);
	}

	for(int ji = 0; ji < juncs.size(); ji++)
	{
		const AuRoadJunction& J = juncs[ji];
		const AuRoadFrame& F = J.frame;
		int k = J.inc.size();
		int widest = J.inc[0];
		for(int n = 0; n < J.inc.size(); n++)
			if(m_Edges[ents[J.inc[n]].edge].w > m_Edges[ents[widest].edge].w)
				widest = J.inc[n];
		quint8 mat = m_Edges[ents[widest].edge].mat;
		int cmp = comp[J.members[0]];
		QVector<AuRoadOutline> outline;
		QVector<QVector<AuRoadV2> > curbs;
		QVector<QPair<double, double> > curbH;
		QVector<QVector<double> > curbF;
		for(int i = 0; i < k; i++)
		{
			const AuRoadEnd& c = ents[J.inc[i]];
			const AuRoadEnd& nx = ents[J.inc[(i + 1) % k]];
			double h = EndHeight(c);
			double hn = EndHeight(nx);
			const QVector<double> offs = LaneOffsets(c.hw);
			for(int n = 0; n < offs.size(); n++)
				outline.append(AuRoadOutline(EndPoint(ents, c, offs[n]), h));
			AuRoadV2 from = EndPoint(ents, c, c.hw);
			AuRoadV2 to = EndPoint(ents, nx, -nx.hw);
			QVector<AuRoadV2> path;
			if(J.hasCorner[i])
			{
				for(int s = 1; s < 8; s++)
				{
					double t = s / 8.0;
					AuRoadV2 a = Lerp2(from, J.corner[i], t);
					AuRoadV2 b = Lerp2(J.corner[i], to, t);
					path.append(Lerp2(a, b, t));
				}
			}
			else if(!J.outer[i].isEmpty())
				path = J.outer[i];
			QVector<AuRoadV2> curb;
			curb.append(from);
			curb += path;
			curb.append(to);
			QVector<AuRoadV2> uniq;
			for(QVector<AuRoadV2>::const_iterator pi = curb.cbegin(); pi != curb.cend(); pi++)
				if(uniq.isEmpty() || Len2(*pi - uniq.last()) > 0.01)
					uniq.append(*pi);
			if(uniq.size() < 2)
				uniq.append(to);
			curb = Densify(uniq, 30);
			int nc = curb.size();
			QVector<double> frac(nc, 0);
			for(int j = 1; j < nc; j++)
				frac[j] = frac[j - 1] + Len2(curb[j] - curb[j - 1]);
			for(int j = 1; j < nc; j++)
				frac[j] = frac[nc - 1] > .000000001 ? frac[j] / frac[nc - 1] : (double)j / (nc - 1);
			for(int j = 1; j < nc - 1; j++)
				outline.append(AuRoadOutline(curb[j], h + (hn - h) * frac[j]));
			curbs.append(curb);
			curbH.append(qMakePair(h, hn));
			curbF.append(frac);
		}
		for(int ci2 = 0; ci2 < curbs.size(); ci2++)
		{
			const QVector<AuRoadV2>& curb = curbs[ci2];
			double h = curbH[ci2].first;
			double hn = curbH[ci2].second;
			int nc = curb.size();
			const QVector<double>& frac = curbF[ci2];
			for(int j = 0; j < nc - 1; j++)
			{
				double h0 = h + (hn - h) * frac[j];
				double h1 = h + (hn - h) * frac[j + 1];
				AuRoadV2 ia = curb[j] + Norm2(AuRoadV2(0, 0) - curb[j]) * 0.5;
				AuRoadV2 ib = curb[j + 1] + Norm2(AuRoadV2(0, 0) - curb[j + 1]) * 0.5;
				AuPoint a0 = Lift(w, From2(F, curb[j]), h0);
				AuPoint b0 = Lift(w, From2(F, curb[j + 1]), h1);
				AuPoint b1 = Lift(w, From2(F, ib), FanHeight(outline, J.h, ib, h1));
				AuPoint a1 = Lift(w, From2(F, ia), FanHeight(outline, J.h, ia, h0));
				AuPoint up = UpAt(w, a0);
				AddMesh(w, cmp, a0, b0, b1, mat, s_LineWhite, up, 0.04);
				AddMesh(w, cmp, a0, b1, a1, mat, s_LineWhite, up, 0.04);
				AuPoint out = From2(F, curb[j]) - From2(F, ia);
				out.Unit();
				AddWall(w, cmp, From2(F, curb[j]), h0, From2(F, curb[j + 1]), h1, out, mat);
			}
		}
		double maxR = 0;
		for(QVector<AuRoadOutline>::const_iterator oi = outline.cbegin(); oi != outline.cend(); oi++)
			maxR = MAX(Len2(oi->p), maxR);
		int NF = MIN(MAX((int)ceil(maxR / 30), 1), (int)MaxJunctionGrid);
		quint8 jStruct = m_Edges[ents[J.inc[0]].edge].structure;
		for(int n = 0; n < J.inc.size(); n++)
			if(m_Edges[ents[J.inc[n]].edge].structure != jStruct)
				jStruct = StructGround;
		int pi = NewPiece(w, F.o, J.h, mat, jStruct);
		for(int i = 0; i < outline.size(); i++)
		{
			const AuRoadOutline& a = outline[i];
			const AuRoadOutline& b = outline[(i + 1) % outline.size()];
			for(int ii = 0; ii < NF; ii++)
			{
				for(int jj = 0; jj < NF - ii; jj++)
				{
					double h0, h1, h2;
					AuPoint p0 = FanPoint(F, a, b, J.h, NF, ii, jj, h0);
					AuPoint p1 = FanPoint(F, a, b, J.h, NF, ii + 1, jj, h1);
					AuPoint p2 = FanPoint(F, a, b, J.h, NF, ii, jj + 1, h2);
					AddTop(w, pi, cmp, p0, h0, p1, h1, p2, h2, mat, s_NoPaint);
					if(ii + jj < NF - 1)
					{
						double h3;
						AuPoint p3 = FanPoint(F, a, b, J.h, NF, ii + 1, jj + 1, h3);
						AddTop(w, pi, cmp, p1, h1, p3, h3, p2, h2, mat, s_NoPaint);
					}
				}
			}
		}
		Piece& p = m_Pieces[pi];
		p.center = w.LocOfLL(PointLL(w, F.o), p.frame.msl);
	}

	for(int pn = 0; pn < m_Pieces.size(); pn++)
	{
		Piece& p = m_Pieces[pn];
		double r = 0;
		AuPoint c(0, 0, 0);
		int n = 0;
		for(QVector<SurfTri>::const_iterator ti = p.tris.cbegin(); ti != p.tris.cend(); ti++)
			for(int k = 0; k < 3; k++)
			{
				c = c + From2(p.frame, AuRoadV2(ti->x[k], ti->y[k]));
				n++;
			}
		if(n)
			p.center = c / n;
		for(QVector<SurfTri>::const_iterator ti = p.tris.cbegin(); ti != p.tris.cend(); ti++)
			for(int k = 0; k < 3; k++)
				r = MAX(p.center.Distance(From2(p.frame, AuRoadV2(ti->x[k], ti->y[k]))), r);
		p.radius = r + VergeFeet + 2;
		p.center0 = w.LocOfLL(PointLL(w, p.center), 0.0);
		BuildGrid(p);
	}
}

void AuRoadNet::BuildGrid(Piece& p)
{
	p.gridN = 0;
	p.gridStart.clear();
	p.gridTris.clear();
	if(p.tris.size() < GridMinTris)
		return;
	const double margin = VergeFeet + 1;
	double x0 = 1e30, y0 = 1e30, x1 = -1e30, y1 = -1e30;
	for(QVector<SurfTri>::const_iterator ti = p.tris.cbegin(); ti != p.tris.cend(); ti++)
		for(int k = 0; k < 3; k++)
		{
			x0 = MIN(ti->x[k], x0);
			y0 = MIN(ti->y[k], y0);
			x1 = MAX(ti->x[k], x1);
			y1 = MAX(ti->y[k], y1);
		}
	p.gridX = x0 - margin;
	p.gridY = y0 - margin;
	p.gridCell = MAX(MAX(x1 - x0, y1 - y0) + 2 * margin, 1.0) / GridSide;
	p.gridStart.fill(0, GridSide * GridSide + 1);
	QVector<int> next;
	for(int pass = 0; pass < 2; pass++)
	{
		for(int ti = 0; ti < p.tris.size(); ti++)
		{
			const SurfTri& t = p.tris[ti];
			const double tx0 = MIN(t.x[0], MIN(t.x[1], t.x[2])), tx1 = MAX(t.x[0], MAX(t.x[1], t.x[2]));
			const double ty0 = MIN(t.y[0], MIN(t.y[1], t.y[2])), ty1 = MAX(t.y[0], MAX(t.y[1], t.y[2]));
			const int cx0 = MAX((int)((tx0 - margin - p.gridX) / p.gridCell), 0);
			const int cy0 = MAX((int)((ty0 - margin - p.gridY) / p.gridCell), 0);
			const int cx1 = MIN((int)((tx1 + margin - p.gridX) / p.gridCell), GridSide - 1);
			const int cy1 = MIN((int)((ty1 + margin - p.gridY) / p.gridCell), GridSide - 1);
			for(int cy = cy0; cy <= cy1; cy++)
				for(int cx = cx0; cx <= cx1; cx++)
				{
					if(!pass)
						p.gridStart[cy * GridSide + cx + 1]++;
					else
						p.gridTris[next[cy * GridSide + cx]++] = ti;
				}
		}
		if(!pass)
		{
			for(int i = 0; i < GridSide * GridSide; i++)
				p.gridStart[i + 1] += p.gridStart[i];
			p.gridTris.resize(p.gridStart.last());
			next = p.gridStart;
		}
	}
	p.gridN = GridSide;
}

bool AuRoadNet::SurfaceAt(const AuRoadNetWorld& w, const AuGlobeLL& ll, float& alt, quint8& mat, bool& onSurface,
		quint8* structure, double below) const
{
	bool useLimit = below < 1e29;
	bool insideAbove = false;
	double bestD = VergeFeet;
	bool verge = false;
	float vergeH = 0;
	quint8 vergeM = 0;
	quint8 vergeS = 0;
	bool hit = false;
	float hitH = 0;
	quint8 hitM = 0;
	quint8 hitS = 0;
	AuPoint p0 = w.LocOfLL(ll, 0.0);
	for(QVector<Piece>::const_iterator pi = m_Pieces.cbegin(); pi != m_Pieces.cend(); pi++)
	{
		const Piece& p = *pi;
		double r0 = p.radius * 1.02 + 2;
		if(p0.Distance2(p.center0) > r0 * r0)
			continue;
		AuPoint p3 = w.LocOfLL(ll, p.frame.msl);
		if(p3.Distance2(p.center) > p.radius * p.radius)
			continue;
		AuRoadV2 q = To2(p.frame, p3);
		int from = 0, to = p.tris.size();
		if(p.gridN)
		{
			const double gx = (q.x - p.gridX) / p.gridCell, gy = (q.y - p.gridY) / p.gridCell;
			if(!(gx >= 0 && gy >= 0 && gx < p.gridN && gy < p.gridN))
				continue;
			const int cell = (int)gy * p.gridN + (int)gx;
			from = p.gridStart[cell];
			to = p.gridStart[cell + 1];
		}
		for(int ti = from; ti < to; ti++)
		{
			const SurfTri& t = p.tris[p.gridN ? p.gridTris[ti] : ti];
			AuRoadV2 a(t.x[0], t.y[0]);
			AuRoadV2 b(t.x[1], t.y[1]);
			AuRoadV2 c(t.x[2], t.y[2]);
			double den = Cross2(b - a, c - a);
			if(fabs(den) > .000000000001)
			{
				double l1 = Cross2(q - a, c - a) / den;
				double l2 = Cross2(b - a, q - a) / den;
				double l0 = 1 - l1 - l2;
				if(l0 >= -.0000001 && l1 >= -.0000001 && l2 >= -.0000001)
				{
					float h = (float)(t.h[0] * l0 + t.h[1] * l1 + t.h[2] * l2);
					if(useLimit && h > below)
					{
						insideAbove = true;
						break;
					}
					if(!hit || (useLimit ? h > hitH : h < hitH))
					{
						hit = true;
						hitH = h;
						hitM = p.mat;
						hitS = p.structure;
					}
					break;
				}
			}
			for(int k = 0; k < 3; k++)
			{
				AuRoadV2 s = k == 0 ? a : (k == 1 ? b : c);
				AuRoadV2 e = k == 0 ? b : (k == 1 ? c : a);
				float hs = t.h[k];
				float he = t.h[(k + 1) % 3];
				AuRoadV2 se = e - s;
				double L2 = Dot2(se, se);
				double f = L2 > .000000000001 ? MAX(MIN(Dot2(q - s, se) / L2, 1.0), 0.0) : 0;
				double d = Len2(q - (s + se * f));
				if(d < bestD)
				{
					bestD = d;
					verge = true;
					vergeH = (float)(hs + (he - hs) * f);
					vergeM = p.mat;
					vergeS = p.structure;
				}
			}
		}
	}
	if(hit)
	{
		alt = hitH;
		mat = hitM;
		onSurface = true;
		if(structure)
			*structure = hitS;
		return true;
	}
	if(insideAbove || !verge)
		return false;
	alt = vergeH;
	mat = vergeM;
	onSurface = false;
	if(structure)
		*structure = vergeS;
	return true;
}

bool AuRoadNet::TerrainClamp(const AuRoadNetWorld& w, const AuGlobeLL& ll, double& lo, double& hi) const
{
	lo = -1e30;
	hi = 1e30;
	if(m_Tubes.isEmpty())
		return false;
	double cell = 10;
	AuPoint p = w.LocOfLL(ll, 0.0);
	bool any = false;
	for(QVector<Tube>::const_iterator ti = m_Tubes.cbegin(); ti != m_Tubes.cend(); ti++)
	{
		const Tube& t = *ti;
		AuPoint r = p - t.o0;
		double s = r.Dot(t.dir);
		if(s < -1.5 * cell || s > t.len + 1.5 * cell || fabs(r.Dot(t.lat)) > t.half + cell)
			continue;
		double slab = t.slab0 + (t.slab1 - t.slab0) * MAX(MIN(s / MAX(t.len, .000001), 1.0), 0.0);
		double from = t.portal0 ? t.in0 : -cell;
		double to = t.portal1 ? t.in1 : t.len + cell;
		if(s >= from && s <= to)
		{
			lo = MAX(slab + 0.5, lo);
			any = true;
		}
		else if((t.portal0 && s < t.in0) || (t.portal1 && s > t.in1))
		{
			hi = MIN(slab - (HeadroomFeet + 6) - 0.6, hi);
			any = true;
		}
	}
	return any;
}

bool AuRoadNet::TubeFloorAt(const AuRoadNetWorld& w, const AuGlobeLL& ll, double& floor) const
{
	AuPoint p = w.LocOfLL(ll, 0.0);
	for(QVector<Tube>::const_iterator ti = m_Tubes.cbegin(); ti != m_Tubes.cend(); ti++)
	{
		const Tube& t = *ti;
		AuPoint r = p - t.o0;
		double s = r.Dot(t.dir);
		if(s < t.in0 || s > t.in1 || fabs(r.Dot(t.lat)) > t.half)
			continue;
		floor = t.slab0 + (t.slab1 - t.slab0) * s / MAX(t.len, .000001) - (HeadroomFeet + 6);
		return true;
	}
	return false;
}

bool AuRoadNet::HidesTerrainTri(const AuRoadNetWorld& w, const AuGlobeLL& ll0, const AuGlobeLL& ll1, const AuGlobeLL& ll2,
		double alt0, double alt1, double alt2) const
{
	if(m_Tubes.isEmpty())
		return false;
	const AuPoint P[3] = { w.LocOfLL(ll0, 0.0), w.LocOfLL(ll1, 0.0), w.LocOfLL(ll2, 0.0) };
	const double A[3] = { alt0, alt1, alt2 };
	for(QVector<Tube>::const_iterator ti = m_Tubes.cbegin(); ti != m_Tubes.cend(); ti++)
	{
		const Tube& t = *ti;
		bool inside = true;
		bool low = false;
		for(int k = 0; k < 3 && inside; k++)
		{
			AuPoint r = P[k] - t.o0;
			double s = r.Dot(t.dir);
			if(s < -0.5 || s > t.len + 0.5 || fabs(r.Dot(t.lat)) > t.half + 0.5)
				inside = false;
			else if(A[k] < t.slab0 + (t.slab1 - t.slab0) * s / MAX(t.len, .000001) - 0.25)
				low = true;
		}
		if(inside && low)
			return true;
	}
	return false;
}

void AuRoadNet::RenderList(int component, AuScTriRenderList& tris) const
{
	if(component < 0 || component >= m_Components.size())
		return;
	const QVector<MeshTri>& mesh = m_Components[component].tris;
	for(QVector<MeshTri>::const_iterator ti = mesh.cbegin(); ti != mesh.cend(); ti++)
	{
		const MeshTri& t = *ti;
		AuScPoint a(t.p[0], t.u[0], t.v[0], t.n[0]);
		AuScPoint b(t.p[1], t.u[1], t.v[1], t.n[1]);
		AuScPoint c(t.p[2], t.u[2], t.v[2], t.n[2]);
		AuScTri tri(a, b, c);
		AuScTriRender r(tri, t.tex, t.paint, 0, 0, 0, 1, EFF_None);
		tris.insert(EFF_None, r);
	}
}

void AuRoadNet::SurfaceLL(const AuRoadNetWorld& w, QVector<AuGlobeLLF>& lls, QVector<float>& alts) const
{
	for(QVector<Piece>::const_iterator pi = m_Pieces.cbegin(); pi != m_Pieces.cend(); pi++)
	{
		for(QVector<SurfTri>::const_iterator ti = pi->tris.cbegin(); ti != pi->tris.cend(); ti++)
		{
			for(int k = 0; k < 3; k++)
			{
				lls.append(PointLL(w, From2(pi->frame, AuRoadV2(ti->x[k], ti->y[k]))));
				alts.append(ti->h[k]);
			}
		}
	}
}

double AuRoadNet::EndReach(const AuRoadNetWorld& w, const AuGlobeLLF& end, double width) const
{
	AuPoint e = w.LocOfLL(end, 0.0);
	double best = width / 2 + 1;
	int found = -1;
	for(int i = 0; i < m_Nodes.size(); i++)
	{
		double d = m_Nodes[i].loc0.Distance(e);
		if(d < best)
		{
			best = d;
			found = i;
		}
	}
	if(found < 0)
		return -1;
	return best + MAX(m_Nodes[found].w / 2, m_Nodes[found].reach);
}
