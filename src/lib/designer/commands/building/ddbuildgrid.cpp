// Copyright (c) 2026 OpenShores

#include "ddbuildgrid.h"
//
#include "auclientglobal.h"
#include "auelapsedtimer.h"
#include "augleffects.h"
#include "auglobell.h"
#include "auglsl.h"
#include "daworldll.h"
#include <QHash>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLExtraFunctions>
#include <QOpenGLFunctions>
#include <QPointer>
#include <QVector>
#include <climits>
#include <cmath>
#include <cstdlib>

namespace BuildGrid
{

static const double CosStep = 0.92;
static const double PoleRad = 80. * PI / 180.;
static const double Lift = 1.0;
static const double DrawReach = 150. * 3.2808399;
static const int MinCells = 4, MaxCells = 30;
static const double Bend = 4. * 3.2808399;
static const int Buckets = 8;

static const int FillBudget = 1500;
static const int RecheckBudget = 300;
static const qint64 SafetyRecheckMs = 30000;
static const int CacheCap = 80000;
static const double MovedFt = 0.05;
static const qint64 FillUploadMs = 50;
static const qint64 LateRecheckMs = 2000;

static void Metric(const DaWorldLL* world, double lon, double lat, double& north, double& east)
{
	double e = .000001;
	north = world->LocOfLL(AuGlobeLL(lon, lat + e)).Distance(world->LocOfLL(AuGlobeLL(lon, lat - e))) / (2 * e);
	east = world->LocOfLL(AuGlobeLL(lon + e, lat)).Distance(world->LocOfLL(AuGlobeLL(lon - e, lat))) / (2 * e);
}

struct NodeKey
{
	qint64				fineRow;
	qint64				fineCol;
	qint32				band;

	NodeKey() : fineRow(0), fineCol(0), band(0) {}
	NodeKey(qint64 row, qint64 col, qint32 b) : fineRow(row), fineCol(col), band(b) {}

	bool operator==(const NodeKey& o) const
	{
		return fineRow == o.fineRow && fineCol == o.fineCol && band == o.band;
	}
};

inline uint qHash(const NodeKey& k, uint seed = 0)
{
	quint64 h = (quint64)k.fineRow * Q_UINT64_C(0x9E3779B97F4A7C15) ^ (quint64)k.fineCol * Q_UINT64_C(0xC2B2AE3D27D4EB4F)
			^ ((quint64)(quint32)k.band << 17);
	return ::qHash(h, seed);
}

struct Cached
{
	AuPoint				t;
	AuPoint				p;
	quint32				gen;

	Cached() : gen(0) {}
	Cached(const AuPoint& tt, const AuPoint& pp, quint32 g) : t(tt), p(pp), gen(g) {}
};

struct Node
{
	NodeKey				key;
	double				lon, lat;
	AuPoint				t;
	AuPoint				p;
	quint32				gen;

	Node() : lon(0), lat(0), gen(0) {}
};

struct Seg
{
	int					a, b;

	Seg() : a(0), b(0) {}
	Seg(int aa, int bb) : a(aa), b(bb) {}
};

struct Pending
{
	int					a, b;
	double				lonA, latA, lonB, latB;
	NodeKey				ka, kb;

	Pending() : a(0), b(0), lonA(0), latA(0), lonB(0), latB(0) {}
	Pending(int aa, int bb, double lon0, double lat0, double lon1, double lat1, const NodeKey& k0, const NodeKey& k1)
		: a(aa), b(bb), lonA(lon0), latA(lat0), lonB(lon1), latB(lat1), ka(k0), kb(k1) {}
};

struct Late
{
	AuPoint				loc;
	double				reach;
	qint64				dueMs;

	Late() : reach(0), dueMs(0) {}
	Late(const AuPoint& l, double r, qint64 d) : loc(l), reach(r), dueMs(d) {}
};

struct State
{
	AuId				worldId;
	double				spacing;
	bool				ready;

	bool				globe;
	double				rowRad;
	QHash<int, double>	colRads;

	QHash<NodeKey, Cached> cache;
	quint32				gen;
	int					geoCount;
	int					noteSerial;
	AuElapsedTimer		safety;
	AuElapsedTimer		clock;
	QVector<Late>		later;

	bool				havePatch;
	int					row0, col0, band0;
	AuPoint				origin;
	QVector<Node>		nodes;
	QVector<Seg>		segs[Buckets];
	int					next;
	bool				dirty;
	AuElapsedTimer		uploaded;

	QVector<Pending>	pending[Buckets];
	QVector<int>		slot;

	QPointer<QOpenGLContext> ctx;
	QMetaObject::Connection ctxGone;
	GLuint				vao, vbo;
	GLint				first[Buckets];
	GLsizei				count[Buckets];
	QVector<GLfloat>	verts;

	State()
		: spacing(0), ready(false), globe(false), rowRad(0), gen(1), geoCount(INT_MIN), noteSerial(INT_MIN), havePatch(false),
		row0(0), col0(0), band0(0), next(0), dirty(true), vao(0), vbo(0)
	{
		for(int b = 0; b < Buckets; b++)
		{
			first[b] = 0;
			count[b] = 0;
		}
	}
};
static State s;

struct Grid
{
	double				spacing;
	double				rowRad;
	bool				globe;
	const DaWorldLL*	world;

	bool Covers(double lat) const
	{
		return !globe || fabs(lat) <= PoleRad;
	}

	int Row(double lat) const
	{
		return (int)lround(lat / rowRad);
	}

	int BandStart(int k) const
	{
		return (int)lround(acos(pow(CosStep, k)) / rowRad);
	}

	int Band(int row) const
	{
		if(!globe)
			return 0;
		int a = row >= 0 ? row : -row;
		double lat = MIN(a * rowRad, PoleRad);
		int k = MAX((int)floor(log(cos(lat)) / log(CosStep)), 0);
		while(k > 0 && a < BandStart(k))
			k--;
		while(a >= BandStart(k + 1))
			k++;
		return row >= 0 ? k : -k;
	}

	double ColRad(int band) const
	{
		QHash<int, double>::const_iterator ci = s.colRads.constFind(band);
		if(ci != s.colRads.cend())
			return *ci;
		double mid = 0;
		if(globe)
			mid = MIN(acos(pow(CosStep, (band >= 0 ? band : -band) + .5)), PoleRad);
		double north, east;
		Metric(world, 0, mid, north, east);
		double r = east > 0 ? spacing / east : 0;
		s.colRads.insert(band, r);
		return r;
	}

	int Cells() const
	{
		return MAX(MIN(MaxCells, (int)ceil(DrawReach / spacing)), MinCells);
	}

	int Pieces() const
	{
		return MAX((int)ceil(spacing / Bend), 1);
	}
};

static void ForgetAll()
{
	s.ready = false;
	s.colRads.clear();
	s.cache.clear();
	s.havePatch = false;
	s.nodes.clear();
	for(int b = 0; b < Buckets; b++)
		s.segs[b].clear();
	s.next = 0;
	s.dirty = true;
	s.geoCount = INT_MIN;
	s.noteSerial = INT_MIN;
	s.safety.invalidate();
	s.later.clear();
}

static void MarkStale(const AuPoint& loc, double reach)
{
	quint32 stale = s.gen == 1 ? 2 : 1;
	bool any = false;
	for(QVector<Node>::iterator ni = s.nodes.begin(); ni != s.nodes.end(); ni++)
		if(ni->gen == s.gen && ni->t.Distance(loc) <= reach)
		{
			ni->gen = stale;
			any = true;
		}
	for(QHash<NodeKey, Cached>::iterator ci = s.cache.begin(); ci != s.cache.end(); ci++)
		if(ci->gen == s.gen && ci->t.Distance(loc) <= reach)
			ci->gen = stale;
	if(any)
		s.next = 0;
}

static void CheckForChanges(const DaWorldLL* world)
{
	bool changed = false;
	int geo = world->GeoWriteCount();
	if(geo != s.geoCount)
	{
		changed = s.geoCount != INT_MIN;
		s.geoCount = geo;
	}
	if(!s.clock.isValid())
		s.clock.start();
	qint64 now = s.clock.elapsed();
	QVector<AuDevelopmentNote> notes;
	if(!AuDevelopmentNotesSince(s.noteSerial, notes))
		changed = true;
	for(QVector<AuDevelopmentNote>::const_iterator ni = notes.cbegin(); ni != notes.cend() && !changed; ni++)
	{
		if(ni->m_World != world->Id())
			continue;
		if(!(ni->m_Radius > 0))
		{
			changed = true;
			continue;
		}
		double reach = ni->m_Radius + s.spacing;
		MarkStale(ni->m_Loc, reach);
		s.later.append(Late(ni->m_Loc, reach, now + LateRecheckMs));
	}
	for(int i = 0; i < s.later.size(); )
	{
		if(changed)
		{
			s.later.clear();
			break;
		}
		if(s.later[i].dueMs > now)
		{
			i++;
			continue;
		}
		MarkStale(s.later[i].loc, s.later[i].reach);
		s.later.remove(i);
	}
	if(!s.safety.isValid() || s.safety.elapsed() > SafetyRecheckMs)
	{
		changed = changed || s.safety.isValid();
		s.safety.restart();
	}
	if(changed)
	{
		if(++s.gen == 0)
			s.gen = 1;
		s.next = 0;
	}
}

static bool Prepare(const DaWorldLL* world, Grid& g)
{
	if(!world)
		return false;
	double spacing = g_AuClient.BuildGridSizeInFeet();
	if(s.worldId != world->Id() || s.spacing != spacing)
	{
		ForgetAll();
		s.worldId = world->Id();
		s.spacing = spacing;
	}
	if(!s.ready)
	{
		s.globe = world->LLShape() == LL_Globe;
		double north, east;
		Metric(world, 0, 0, north, east);
		if(!(north > 0) || !(spacing > 0))
			return false;
		s.rowRad = spacing / north;
		s.ready = true;
	}
	g.spacing = spacing;
	g.rowRad = s.rowRad;
	g.globe = s.globe;
	g.world = world;
	CheckForChanges(world);
	return true;
}

static int Slot(int half, int width, int fr, int fc)
{
	return (fr + half) * width + (fc + half);
}

static float Fade(int cells, double dRow, double dCol)
{
	double d = sqrt(dRow * dRow + dCol * dCol) / cells;
	return (float)MAX(1. - d, 0.);
}

static void AddPending(float a0, float a1, const Pending& p)
{
	float a = MAX(a1, a0);
	if(a <= 0)
		return;
	s.pending[MAX(MIN(7, (int)((1.f - a) * 8)), 0)].push_back(p);
}

static int NodeAt(int slot, const NodeKey& k, double lon, double lat)
{
	int& i = s.slot[slot];
	if(i >= 0)
		return i;
	Node n;
	n.key = k;
	n.lon = lon;
	n.lat = lat;
	QHash<NodeKey, Cached>::const_iterator ci = s.cache.constFind(k);
	if(ci != s.cache.cend())
	{
		n.t = ci->t;
		n.p = ci->p;
		n.gen = ci->gen;
	}
	i = s.nodes.size();
	s.nodes.push_back(n);
	return i;
}

static void BuildPatch(const DaWorldLL* world, const Grid& g, int row0, int col0, int band0, double colRad0)
{
	if(s.cache.size() > CacheCap)
	{
		QHash<NodeKey, Cached> keep;
		keep.reserve(s.nodes.size());
		for(QVector<Node>::const_iterator ni = s.nodes.cbegin(); ni != s.nodes.cend(); ni++)
			if(ni->gen)
				keep.insert(ni->key, Cached(ni->t, ni->p, ni->gen));
		s.cache.swap(keep);
	}

	s.havePatch = true;
	s.row0 = row0;
	s.col0 = col0;
	s.band0 = band0;
	s.nodes.clear();
	for(int b = 0; b < Buckets; b++)
	{
		s.segs[b].clear();
		s.pending[b].clear();
	}
	s.next = 0;
	s.dirty = true;

	int cells = g.Cells();
	int pieces = g.Pieces();
	double lon0 = col0 * colRad0;
	s.origin = world->GetTerrainLocation(AuGlobeLL(lon0, row0 * g.rowRad));

	int half = cells * pieces;
	int width = 2 * half + 1;

	for(int dr = -cells; dr <= cells; dr++)
	{
		int row = row0 + dr;
		double lat = row * g.rowRad;
		if(!g.Covers(lat))
			continue;
		int band = g.Band(row);
		double colRad = band == band0 ? colRad0 : g.ColRad(band);
		if(!(colRad > 0))
			continue;
		qint64 colMid = (qint64)llround(lon0 / colRad);
		bool nextSameBand = dr < cells && g.Band(row + 1) == band && g.Covers((row + 1) * g.rowRad);
		qint64 fineRow = (qint64)row * pieces;
		int fr = dr * pieces;
		for(int dc = -cells; dc <= cells; dc++)
		{
			qint64 col = colMid + dc;
			double lon = col * colRad;
			double dCol = (lon - lon0) / colRad;
			qint64 fineCol = col * pieces;
			int fc = dc * pieces;
			for(int k = 0; k < pieces; k++)
			{
				double f0 = (double)k / pieces, f1 = (double)(k + 1) / pieces;
				if(dc < cells)
					AddPending(Fade(cells, dr, dCol + f0), Fade(cells, dr, dCol + f1), Pending(Slot(half, width, fr, fc + k),
							Slot(half, width, fr, fc + k + 1), lon + colRad * f0, lat, lon + colRad * f1, lat,
							NodeKey(fineRow, fineCol + k, band), NodeKey(fineRow, fineCol + k + 1, band)));
				if(nextSameBand)
					AddPending(Fade(cells, dr + f0, dCol), Fade(cells, dr + f1, dCol), Pending(Slot(half, width, fr + k, fc),
							Slot(half, width, fr + k + 1, fc), lon, lat + g.rowRad * f0, lon, lat + g.rowRad * f1,
							NodeKey(fineRow + k, fineCol, band), NodeKey(fineRow + k + 1, fineCol, band)));
			}
		}
	}

	s.slot.fill(-1, width * width);
	for(int b = 0; b < Buckets; b++)
	{
		s.segs[b].reserve(s.pending[b].size());
		for(QVector<Pending>::const_iterator pi = s.pending[b].cbegin(); pi != s.pending[b].cend(); pi++)
		{
			int a = NodeAt(pi->a, pi->ka, pi->lonA, pi->latA);
			int e = NodeAt(pi->b, pi->kb, pi->lonB, pi->latB);
			s.segs[b].push_back(Seg(a, e));
		}
	}
}

static void Resolve(const DaWorldLL* world)
{
	int fill = FillBudget, recheck = RecheckBudget;
	int firstUnsettled = s.nodes.size();
	for(int i = s.next; i < s.nodes.size(); i++)
	{
		Node& n = s.nodes[i];
		if(n.gen == s.gen)
			continue;
		bool missing = n.gen == 0;
		int& left = missing ? fill : recheck;
		if(left <= 0)
		{
			if(firstUnsettled == s.nodes.size())
				firstUnsettled = i;
			if(fill <= 0 && recheck <= 0)
				break;
			continue;
		}
		left--;
		AuPoint t = world->GetTerrainLocation(AuGlobeLL(n.lon, n.lat));
		if(missing || n.t.Distance(t) > MovedFt)
		{
			n.t = t;
			n.p = t - world->GravityDir(t) * Lift;
			s.dirty = true;
		}
		n.gen = s.gen;
		s.cache.insert(n.key, Cached(n.t, n.p, n.gen));
	}
	s.next = firstUnsettled;
}

static void Assemble()
{
	s.verts.clear();
	GLint at = 0;
	for(int b = 0; b < Buckets; b++)
	{
		s.first[b] = at;
		for(QVector<Seg>::const_iterator si = s.segs[b].cbegin(); si != s.segs[b].cend(); si++)
		{
			const Node& na = s.nodes[si->a];
			const Node& nb = s.nodes[si->b];
			if(!na.gen || !nb.gen)
				continue;
			AuPoint a = na.p - s.origin, c = nb.p - s.origin;
			s.verts.push_back((GLfloat)a.x);
			s.verts.push_back((GLfloat)a.y);
			s.verts.push_back((GLfloat)a.z);
			s.verts.push_back((GLfloat)c.x);
			s.verts.push_back((GLfloat)c.y);
			s.verts.push_back((GLfloat)c.z);
			at += 2;
		}
		s.count[b] = at - s.first[b];
	}
}

static void ReleaseBuffers()
{
	QObject::disconnect(s.ctxGone);
	QOpenGLContext* ctx = s.ctx;
	if(ctx && (s.vao || s.vbo))
	{
		QOpenGLContext* current = QOpenGLContext::currentContext();
		QSurface* surface = current ? current->surface() : 0;
		QOffscreenSurface offscreen;
		bool bOk = current == ctx;
		if(!bOk)
		{
			offscreen.setFormat(ctx->format());
			offscreen.create();
			bOk = ctx->makeCurrent(&offscreen);
		}
		if(bOk)
		{
			if(s.vao)
				ctx->extraFunctions()->glDeleteVertexArrays(1, &s.vao);
			if(s.vbo)
				ctx->functions()->glDeleteBuffers(1, &s.vbo);
		}
		if(current != ctx)
		{
			if(current && surface)
				current->makeCurrent(surface);
			else
				ctx->doneCurrent();
		}
	}
	s.ctx = 0;
	s.vao = 0;
	s.vbo = 0;
}

bool Enabled()
{
	return g_AuClient.BuildGrid();
}

bool Snap(const DaWorldLL* world, AuPoint& loc)
{
	Grid g;
	if(!Prepare(world, g))
		return false;
	AuGlobeLL ll;
	if(!world->LLOfLoc(ll, loc) || !g.Covers(ll.Latitude()))
		return false;
	int row = g.Row(ll.Latitude());
	int band = g.Band(row);
	double colRad = g.ColRad(band);
	if(!(colRad > 0))
		return false;
	qint64 col = (qint64)lround(ll.Longitude() / colRad);

	int pieces = g.Pieces();
	QHash<NodeKey, Cached>::const_iterator ci = s.cache.constFind(NodeKey((qint64)row * pieces, col * pieces, band));
	if(ci != s.cache.cend() && ci->gen == s.gen)
	{
		loc = ci->t;
		return true;
	}
	loc = world->GetTerrainLocation(AuGlobeLL(col * colRad, row * g.rowRad));
	return true;
}

double NorthRotation(const DaWorldLL* world, const AuPoint& loc)
{
	AuGlobeLL ll;
	if(!world || !world->LLOfLoc(ll, loc))
		return 0;
	double e = .000001;
	AuPoint north = world->LocOfLL(AuGlobeLL(ll.Longitude(), ll.Latitude() + e))
			- world->LocOfLL(AuGlobeLL(ll.Longitude(), ll.Latitude() - e));
	AuPoint vUp = -world->GravityDir(loc);
	const AuMatrix4x4 mAlign = AuPoint(0,0,1).GetAlignmentTransform(vUp);
	AuPoint n = mAlign.UnProjectVector(north);
	return atan2(n.y, n.x) - PI / 2;
}

void Render(AuGLEffects& re, const AuMatrix4x4& projectionModel, const DaWorldLL* world, const AuPoint& loc)
{
	Grid g;
	if(!Prepare(world, g))
		return;
	AuGlobeLL ll;
	if(!world->LLOfLoc(ll, loc) || !g.Covers(ll.Latitude()))
		return;
	int row0 = g.Row(ll.Latitude());
	int band0 = g.Band(row0);
	double colRad0 = g.ColRad(band0);
	if(!(colRad0 > 0))
		return;
	int col0 = (int)lround(ll.Longitude() / colRad0);

	int slack = g.Cells() / 8;
	bool rebuilt = false;
	if(!s.havePatch || s.band0 != band0 || abs(row0 - s.row0) > slack || abs(col0 - s.col0) > slack)
	{
		BuildPatch(world, g, row0, col0, band0, colRad0);
		rebuilt = true;
	}

	Resolve(world);

	QOpenGLContext* ctx = QOpenGLContext::currentContext();
	if(ctx != s.ctx)
		ReleaseBuffers();
	bool fresh = false;
	if(!s.vao && ctx)
	{
		s.ctx = ctx;
		s.ctxGone = QObject::connect(ctx, &QOpenGLContext::aboutToBeDestroyed, ReleaseBuffers);
		re.glGenVertexArrays(1, &s.vao);
		re.glGenBuffers(1, &s.vbo);
		re.glBindVertexArray(s.vao);
		re.glBindBuffer(GL_ARRAY_BUFFER, s.vbo);
		re.glEnableVertexAttribArray(0);
		re.glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);
		re.glBindBuffer(GL_ARRAY_BUFFER, 0);
		re.glBindVertexArray(0);
		fresh = true;
	}
	if(!s.vao || !s.vbo)
		return;

	bool settled = s.next >= s.nodes.size();
	if(fresh || rebuilt || (s.dirty && (settled || !s.uploaded.isValid() || s.uploaded.elapsed() >= FillUploadMs)))
	{
		Assemble();
		re.glBindBuffer(GL_ARRAY_BUFFER, s.vbo);
		re.glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(s.verts.size() * sizeof(GLfloat)), s.verts.isEmpty() ? 0 : s.verts.constData(),
				GL_DYNAMIC_DRAW);
		re.glBindBuffer(GL_ARRAY_BUFFER, 0);
		s.dirty = false;
		s.uploaded.restart();
	}

	re.GLSL().LineShader().Select();
	AuMatrix4x4 toOrigin;
	toOrigin.Translate(s.origin);
	re.GLSL().LineShader().SetProjectionModelView(projectionModel * toOrigin);
	re.glDisable(GL_DEPTH_TEST);
	re.glEnable(GL_BLEND);
	re.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	re.glBindVertexArray(s.vao);
	for(int b = 0; b < Buckets; b++)
	{
		if(s.count[b] <= 0)
			continue;
		re.GLSL().LineShader().SetColor(QColor(140, 210, 255, 230 - b * 27));
		re.glDrawArrays(GL_LINES, s.first[b], s.count[b]);
	}
	re.glBindVertexArray(0);
}

}
