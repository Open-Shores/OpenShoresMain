// Copyright (c) 2026 OpenShores

#include "augeolandform.h"
//
#include "audice.h"
#include "auglobal.h"
#include "aunoise.h"
#include "auterraingen.h"
#include "daworldll.h"
#include "daworldringsection.h"
#include <cmath>
#include <typeinfo>

namespace
{
double Uniform(AuDice& dice)
{
	return (dice.Random() >> 8) / 16777216.;
}

double Between(AuDice& dice, double lo, double hi)
{
	return lo + (hi - lo)*Uniform(dice);
}

double Smooth(double a, double b, double x)
{
	double t = (x - a)/(b - a);
	t = t < 0 ? 0 : t > 1 ? 1 : t;
	return t*t*(3 - 2*t);
}

double Hash01(quint32 seed, int i)
{
	quint32 h = AuTerrainGen::Mix(seed ^ ((quint32)i*0x9e3779b9u));
	return (h & 0xffffff)/16777216.;
}

double Wiggle(quint32 seed, double x)
{
	return AuNoise::CubicPerlinNoise(2, .5, (double)(seed % 10007) + x);
}

struct Frame
{
	AuPoint								up;
	AuPoint								east;
	AuPoint								north;
};

Frame FrameAt(const AuPoint& c)
{
	Frame f;
	f.up = c;
	f.up.Unit();
	f.east = AuPoint(0, 0, 1).Cross(f.up);
	if(f.east.Length() < .000001)
		f.east = AuPoint(1, 0, 0);
	f.east.Unit();
	f.north = f.up.Cross(f.east);
	f.north.Unit();
	return f;
}

struct Strip
{
	bool								ring;
	double								radius;
	double								latScale;
};

Strip GetStrip(const DaWorldLL& llworld)
{
	Strip s;
	s.ring = false;
	s.radius = llworld.AltitudeIncrement()*100;
	s.latScale = 1;
	if(llworld.LLShape() == LL_Cylinder)
	{
		const DaWorldRingSection* rs = dynamic_cast<const DaWorldRingSection*>(&llworld);
		if(rs)
		{
			s.ring = true;
			s.radius = rs->TerrainXSize()/(PI*2);
			s.latScale = DaWorldRingSection::TerrainYSize()/PI/s.radius;
		}
	}
	return s;
}

template<class LL> AuPoint StripPoint(const Strip& s, const LL& ll, double radius)
{
	if(!s.ring)
		return ll.GlobeLocation(radius);
	return AuGlobeLL(ll.Longitude(), ll.Latitude()*s.latScale).GlobeLocation(s.radius);
}

template<class LL> AuPoint StripUnit(const Strip& s, const LL& ll)
{
	if(!s.ring)
		return ll.GlobeLocation(1.);
	return AuGlobeLL(ll.Longitude(), ll.Latitude()*s.latScale).GlobeLocation(1.);
}

AuGlobeLLF StripLL(const Strip& s, const DaWorldLL& llworld, const AuPoint& loc)
{
	AuGlobeLLF ll;
	if(!s.ring)
	{
		llworld.LLOfLoc(ll, loc);
		return ll;
	}
	ll.SetFromGlobeLocation(loc);
	return AuGlobeLLF(ll.Longitude(), (float)(ll.Latitude()/s.latScale));
}

double Outline(quint32 seed, double angle)
{
	return 1 + .12*sin(3*angle + PI*2*Hash01(seed, 60)) + .07*sin(5*angle + PI*2*Hash01(seed, 61))
			+ .04*sin(8*angle + PI*2*Hash01(seed, 62));
}

double BowlIn(double x)
{
	return x < 1 ? -(1 - x*x)*(1 - x*x) : 0;
}

double Rim(double x)
{
	double r = (x - 1)/.22;
	return x < 2 ? .25*exp(-r*r) : 0;
}

const char* s_KindNames[AuGeoLandform::KIND_Count] =
{
	"Crater chain", "Basin", "Rille", "Scarp", "Rayed crater", "Caldera lake", "Shield volcano", "Lava channel", "Collapse pits",
	"Lake", "Atoll", "Fjord", "Delta", "Sinkholes", "Escarpment", "Dune field", "Salt flat", "Buttes", "Dry canyon",
	"Glacial valley", "Ice sheet", "Cryovolcano", "Crevasse field", "Great crater", "World rift", "Titan caldera",
	"Stone forest", "Impact train", "Inland sea", "Ring mountains", "Dune sea", "Glacier throne", "Shattered plateau",
	"Spiral mesa", "Bullseye dome", "Thousand lakes", "Fjordland", "Archipelago crown", "Sky steps", "Black glass plain",
	"The scar", "Twin peaks", "Sunken forest", "Crater garden", "Cinder cone field", "Ice labyrinth", "Canyon delta",
	"Chasm pit", "Mountain wall", "Stair falls gorge", "Petrified grove", "Starfall field"
};

double Terrace(double h, double steps, double sharp)
{
	double s = h*steps;
	double f = floor(s);
	return (f + Smooth(.5 - .5/sharp, .5 + .5/sharp, s - f))/steps;
}

double Noise2(quint32 seed, double x, double y)
{
	return AuNoise::CubicPerlinNoise(3, .5, x + (double)(seed % 977), y + (double)(seed % 613));
}

quint32 CellSeed(quint32 seed, int ix, int iy)
{
	return seed ^ ((quint32)ix*73856093u) ^ ((quint32)iy*19349663u);
}

double VoronoiEdge(quint32 seed, double x, double y)
{
	int cx = (int)floor(x), cy = (int)floor(y);
	double d1 = 1000000000., d2 = 1000000000.;
	for(int j=-1; j<=1; j++)
		for(int i=-1; i<=1; i++)
		{
			quint32 cs = CellSeed(seed, cx + i, cy + j);
			double px = cx + i + .15 + .7*Hash01(cs, 1), py = cy + j + .15 + .7*Hash01(cs, 2);
			double d = sqrt((x - px)*(x - px) + (y - py)*(y - py));
			if(d < d1)
			{
				d2 = d1;
				d1 = d;
			}
			else if(d < d2)
				d2 = d;
		}
	return (d2 - d1)*.5;
}

double AngleDiff(double a, double b)
{
	double d = fmod(a - b + PI, PI*2);
	if(d < 0)
		d += PI*2;
	return d - PI;
}

AuGlobeLLF FindSpot(const DaWorldLL& llworld, AuDice& dice, const AuGeologicalFeatures& existing, double lo, double hi,
		double minLat, int tries, double margin, bool& found)
{
	const Strip s = GetStrip(llworld);
	for(int i=0; i<tries; i++)
	{
		double z = Between(dice, -1, 1);
		const AuGlobeLLF ll((float)Between(dice, -PI, PI), (float)(s.ring ? z*PI/2 : asin(z)));
		if(fabs(ll.Latitude()) < minLat)
			continue;
		double h = llworld.GeologicalTerrainAltitudeMSL(AuGlobeLL(ll.Longitude(), ll.Latitude()));
		if(h >= lo && h <= hi && !existing.Find(ll) && (!s.ring || !llworld.IsForbiddenZone(ll, h, margin)))
		{
			found = true;
			return ll;
		}
	}
	found = false;
	return AuGlobeLLF();
}

AuGlobeLLF OffsetLL(const DaWorldLL& llworld, const AuGlobeLLF& from, double angle, double dist, double radius)
{
	const Strip s = GetStrip(llworld);
	AuPoint c = StripPoint(s, from, radius);
	const Frame f = FrameAt(c);
	return StripLL(s, llworld, c + (f.east*cos(angle) + f.north*sin(angle))*dist);
}

double AltAt(const DaWorldLL& llworld, const AuGlobeLLF& ll)
{
	return llworld.GeologicalTerrainAltitudeMSL(AuGlobeLL(ll.Longitude(), ll.Latitude()));
}

double LowestDirection(const DaWorldLL& llworld, const AuGlobeLLF& from, double dist, double radius, double& lowest)
{
	double best = 0;
	lowest = 1e30;
	for(int i=0; i<16; i++)
	{
		double ang = PI*2*i/16;
		double h = AltAt(llworld, OffsetLL(llworld, from, ang, dist, radius));
		if(h < lowest)
		{
			lowest = h;
			best = ang;
		}
	}
	return best;
}

AuPoint UnitAt(const AuGlobeLLF& p)
{
	double cl = cos(p.Latitude());
	return AuPoint(cl*cos(p.Longitude()), cl*sin(p.Longitude()), sin(p.Latitude()));
}

void HidePlants(bool* hidePlants)
{
	if(hidePlants)
		*hidePlants = true;
}

void Pave(WORLDTEX_TYPE* pavementType, WORLDTEX_TYPE type)
{
	if(pavementType && *pavementType == WORLDTEX_Count)
		*pavementType = type;
}

double Lateral(double tr, double t, double d, double side, double len, float width, quint32 seed, double amplitude)
{
	if(tr < 0 || tr > 1)
		return d/width;
	double off = width*amplitude*Wiggle(seed, t*len/(width*8))*sin(PI*t);
	return fabs(side - off)/width;
}

double Dune(double lx, double ly, double a, float width, quint32 seed)
{
	double uu = lx*cos(a) + ly*sin(a), vv = -lx*sin(a) + ly*cos(a);
	double ph = uu/width + .6*Wiggle(seed, vv/(width*4));
	ph -= floor(ph);
	return ph < .72 ? Smooth(0., .72, ph) : 1 - Smooth(.72, 1., ph);
}
}

AuGeoLandform::AuGeoLandform(int kind)
{
	m_Kind = (quint8)(kind >= 0 && kind < KIND_Count ? kind : KIND_CraterChain);
	m_Radius = 0;
	m_Width = 0;
	m_Height = 0;
	m_BaseMSL = 0;
	m_Seed = 0;
}

AuGeoLandform::AuGeoLandform(const AuGeoLandform& c) : AuGeologicalFeature(c)
{
	m_Kind = c.m_Kind;
	m_LL2 = c.m_LL2;
	m_Radius = c.m_Radius;
	m_Width = c.m_Width;
	m_Height = c.m_Height;
	m_BaseMSL = c.m_BaseMSL;
	m_Seed = c.m_Seed;
}

bool AuGeoLandform::operator==(const AuGeologicalFeature& b) const
{
	try
	{
		const AuGeoLandform& c = dynamic_cast<const AuGeoLandform&>(b);
		if(m_Kind != c.m_Kind || m_LL2 != c.m_LL2 || m_Radius != c.m_Radius || m_Width != c.m_Width || m_Height != c.m_Height
				|| m_BaseMSL != c.m_BaseMSL || m_Seed != c.m_Seed)
			return false;
		return AuGeologicalFeature::operator==(c);
	}
	catch(const std::bad_cast&)
	{
		return false;
	}
}

AuGeologicalFeature* AuGeoLandform::Clone() const
{
	return new AuGeoLandform(*this);
}

void AuGeoLandform::operator<<(QDataStream& in)
{
	AuGeologicalFeature::operator<<(in);
	in >> m_Kind;
	in >> m_LL2;
	in >> m_Radius;
	in >> m_Width;
	in >> m_Height;
	in >> m_BaseMSL;
	in >> m_Seed;
	if(m_Kind >= KIND_Count)
		m_Kind = KIND_CraterChain;
	m_Reach.Reset();
}

void AuGeoLandform::operator>>(QDataStream& out) const
{
	AuGeologicalFeature::operator>>(out);
	out << m_Kind;
	out << m_LL2;
	out << m_Radius;
	out << m_Width;
	out << m_Height;
	out << m_BaseMSL;
	out << m_Seed;
}

quint64 AuGeoLandform::MemoryUsage() const
{
	return sizeof(AuGeoLandform);
}

QString AuGeoLandform::Name() const
{
	return QObject::tr("%1 at %2 to %3, radius %4m, width %5m, height %6m, base %7m MSL").arg(s_KindNames[m_Kind])
		.arg(m_LL.ToString()).arg(m_LL2.ToString()).arg(m_Radius / FeetPerMeter()).arg(m_Width / FeetPerMeter())
		.arg(m_Height / FeetPerMeter()).arg(m_BaseMSL / FeetPerMeter());
}

bool AuGeoLandform::IsLinear() const
{
	switch(m_Kind)
	{
	case KIND_CraterChain:
	case KIND_Rille:
	case KIND_Scarp:
	case KIND_LavaChannel:
	case KIND_CollapsePits:
	case KIND_Fjord:
	case KIND_Escarpment:
	case KIND_DryCanyon:
	case KIND_GlacialValley:
		return true;
	default:
		return false;
	}
}

double AuGeoLandform::Extent() const
{
	switch(m_Kind)
	{
	case KIND_CraterChain:
		return m_Width*2.;
	case KIND_Basin:
		return m_Radius*1.3;
	case KIND_Rille:
	case KIND_LavaChannel:
		return m_Width*2.8;
	case KIND_RayCrater:
		return m_Radius*4.3;
	case KIND_CollapsePits:
		return m_Width*1.05;
	case KIND_Lake:
		return m_Radius*1.6;
	case KIND_Atoll:
		return m_Radius + m_Width*3.;
	case KIND_Fjord:
		return m_Width*2.2;
	case KIND_Delta:
	case KIND_SaltFlat:
		return m_Radius*1.06;
	case KIND_Sinkholes:
	case KIND_Buttes:
		return m_Radius + m_Width*1.1;
	case KIND_DryCanyon:
		return m_Radius + m_Width*2.6;
	case KIND_GlacialValley:
		return m_Width*1.9;
	case KIND_GreatCrater:
	case KIND_CraterGarden:
		return m_Radius*2.;
	case KIND_WorldRift:
		return m_Width*16;
	case KIND_ImpactTrain:
		return m_Width*3.5;
	case KIND_TheScar:
		return m_Width*4;
	case KIND_MountainWall:
		return m_Width*9;
	case KIND_StoneForest:
	case KIND_PetrifiedGrove:
		return m_Radius*1.25 + m_Width*2;
	case KIND_InlandSea:
		return m_Radius*1.75;
	case KIND_RingMountains:
		return m_Radius + m_Width*3.5;
	case KIND_ArchipelagoCrown:
		return m_Radius*1.08 + m_Width*3;
	case KIND_DuneSea:
	case KIND_GlacierThrone:
	case KIND_ShatteredPlateau:
	case KIND_SkySteps:
	case KIND_BlackGlassPlain:
	case KIND_SunkenForest:
	case KIND_IceLabyrinth:
		return m_Radius*1.25;
	case KIND_ThousandLakes:
	case KIND_CinderConeField:
	case KIND_StarfallField:
		return m_Radius*1.25 + m_Width;
	case KIND_Fjordland:
		return m_Radius*2.4;
	case KIND_TwinPeaks:
		return m_Width + m_Radius;
	case KIND_CanyonDelta:
		return m_Radius*1.15;
	case KIND_ChasmPit:
		return m_Radius*1.65;
	case KIND_StairFallsGorge:
		return m_Radius + m_Width*4;
	default:
		return m_Radius;
	}
}

bool AuGeoLandform::OutOfReach(const AuPoint& unit, double radius) const
{
	if(IsArc())
		return false;
	return m_Reach.Beyond(m_LL, m_LL2, Extent()*1.25 + 10*FeetPerMeter(), unit, radius);
}

double AuGeoLandform::Shape(const DaWorldLL& llworld, const AuGlobeLL& ll, double altMSL, bool* hidePlants, bool* hideRocks,
		WORLDTEX_TYPE* pavementType) const
{
	if(IsWonder())
		return WonderShape(llworld, ll, altMSL, hidePlants, hideRocks, pavementType);
	double A = llworld.AltitudeIncrement();
	double R = A*100;
	const Strip s = GetStrip(llworld);
	AuPoint p = StripPoint(s, ll, R);
	AuPoint a = StripPoint(s, m_LL, R);
	AuPoint b = StripPoint(s, m_LL2, R);
	AuPoint ab = b - a;
	double len = ab.Length();
	double d, tr = 0, t = 0, side = 0;
	if(IsLinear() && len > 0)
	{
		tr = (p - a).Dot(ab)/(len*len);
		t = tr < 0 ? 0 : tr > 1 ? 1 : tr;
		AuPoint q = a + ab*t;
		AuPoint v = p - q;
		d = v.Length();
		if(d > Extent())
			return altMSL;
		AuPoint n = q.Cross(ab);
		n.Unit();
		side = v.Dot(n);
	}
	else
	{
		d = (p - a).Length();
		if(d > Extent()*1.25)
			return altMSL;
	}
	const Frame f = FrameAt(a);
	double lx = (p - a).Dot(f.east), ly = (p - a).Dot(f.north);
	double dRound = d;
	switch(m_Kind)
	{
	case KIND_Basin:
	case KIND_Lake:
	case KIND_Atoll:
	case KIND_SaltFlat:
	case KIND_IceSheet:
	case KIND_DuneField:
		d /= Outline(m_Seed, atan2(ly, lx));
		break;
	default:
		break;
	}

	switch(m_Kind)
	{
	case KIND_CraterChain:
	case KIND_CollapsePits:
		{
			bool pits = m_Kind == KIND_CollapsePits;
			int n = pits ? 3 + m_Seed % 5 : 4 + m_Seed % 6;
			double low = 0, high = 0;
			for(int i=0; i<n; i++)
			{
				AuPoint c = a + ab*(n > 1 ? i/(double)(n - 1) : 0.);
				double r = m_Width*(.6 + .4*Hash01(m_Seed, i));
				double h = m_Height*(.6 + .4*Hash01(m_Seed, 40 + i));
				double x = (p - c).Length()/r;
				if(pits)
					low = MIN(low, -h*(1 - Smooth(.7, 1., x)));
				else
				{
					low = MIN(low, h*BowlIn(x));
					high = MAX(h*Rim(x), high);
				}
			}
			return altMSL + low + high;
		}
	case KIND_Basin:
		{
			double x = d/m_Radius;
			double bed = m_BaseMSL - m_Height + (altMSL - m_BaseMSL)*.1;
			double w = Smooth(.7, 1., x);
			double r = (x - 1.03)/.09;
			return bed*(1 - w) + altMSL*w + m_Height*.3*exp(-r*r);
		}
	case KIND_Rille:
		{
			double e = Smooth(-.02, .06, tr)*Smooth(1.02, .94, tr);
			return altMSL - m_Height*(1 - Smooth(.5, 1., Lateral(tr, t, d, side, len, m_Width, m_Seed, 1.5)))*e;
		}
	case KIND_Scarp:
	case KIND_Escarpment:
		{
			double e = Smooth(-.02, .15, tr)*Smooth(1.02, .85, tr);
			double fade = 1 - Smooth(m_Radius*.5, m_Radius, fabs(side));
			return altMSL + m_Height*Smooth(-1., 1., side/m_Width)*e*fade;
		}
	case KIND_RayCrater:
		{
			double x = d/m_Radius;
			double alt = altMSL + m_Height*(BowlIn(x) + Rim(x));
			if(d > m_Radius*1.05)
			{
				int k = 7 + m_Seed % 6;
				double ph = (atan2(ly, lx) + PI)/(PI*2)*k;
				int i = (int)floor(ph + .5);
				double length = m_Radius*(2.2 + 1.8*Hash01(m_Seed, 20 + i % k));
				if(d < length && fabs(ph - i) < .14*(1 - d/length))
				{
					Pave(pavementType, WORLDTEX_RockTan);
					HidePlants(hidePlants);
				}
			}
			return alt;
		}
	case KIND_CalderaLake:
		{
			double x = d/m_Radius;
			double alt = altMSL + (x < 1 ? m_Height*pow(1 - x, 1.5) : 0.);
			if(d < m_Width)
			{
				double w = Smooth(.7, 1., d/m_Width);
				alt = -A*.12*(1 - w) + alt*w;
				HidePlants(hidePlants);
			}
			return alt;
		}
	case KIND_ShieldVolcano:
	case KIND_Cryovolcano:
		{
			double rise = m_Height*(1 - Smooth(0., 1., d/m_Radius));
			double depth = m_Kind == KIND_Cryovolcano ? .3 : .12;
			double pit = d < m_Width ? m_Height*depth*(1 - Smooth(.45, 1., d/m_Width)) : 0.;
			if(d < m_Width*1.5)
				HidePlants(hidePlants);
			return altMSL + rise - pit;
		}
	case KIND_LavaChannel:
	case KIND_Fjord:
		{
			bool fjord = m_Kind == KIND_Fjord;
			double bed = -A*.02*(1 - t) - m_Height*t;
			double lat = Lateral(tr, t, d, side, len, m_Width, m_Seed, fjord ? .8 : 1.5);
			double prof = 1 - (fjord ? Smooth(.6, 1.05, lat) : Smooth(.45, 1., lat));
			if(altMSL > bed)
				return bed + (altMSL - bed)*(1 - prof);
			return altMSL;
		}
	case KIND_Lake:
		{
			double x = d/m_Radius;
			if(x < 1)
				return MIN(altMSL, -m_Height*(1 - x*x));
			double s = Smooth(1., 1.6, x);
			return MIN(altMSL, 0.)*(1 - s) + altMSL*s;
		}
	case KIND_Atoll:
		{
			double r = (d - m_Radius)/m_Width;
			double g = exp(-r*r);
			double lagoon = -A*.04;
			double floorBelow = d < m_Radius ? MAX(lagoon, altMSL) : altMSL;
			return MAX(floorBelow*(1 - g) + m_Height*g, floorBelow);
		}
	case KIND_Delta:
		{
			AuPoint fwd = ab - f.up*ab.Dot(f.up);
			if(fwd.Length() < .000001)
				return altMSL;
			fwd.Unit();
			AuPoint sideDir = f.up.Cross(fwd);
			double fx = (p - a).Dot(fwd), fy = (p - a).Dot(sideDir);
			double x = d/m_Radius;
			double fan = (1 - Smooth(.75, 1., x))*Smooth(-.35, .05, fx/m_Radius);
			double alt = altMSL;
			if(alt > 0 && fan > 0)
				alt = alt*(1 - fan) + A*.01*fan;
			int k = 4 + m_Seed % 4;
			double ang = atan2(fy, fx);
			for(int i=0; i<k; i++)
			{
				double c = -1. + 2.*i/(k - 1) + .15*(Hash01(m_Seed, i) - .5);
				if(fabs(ang - c) >= PI/2)
					continue;
				double w = m_Width*(.5 + .7*x);
				double lat = d*fabs(sin(ang - c));
				if(lat < w && x < 1)
				{
					double s = MAX(Smooth(.85, 1., x), Smooth(.5, 1., lat/w));
					alt = MIN(alt, -A*.03*(1 - s) + alt*s);
				}
			}
			return alt;
		}
	case KIND_Sinkholes:
	case KIND_Buttes:
		{
			bool buttes = m_Kind == KIND_Buttes;
			int n = buttes ? 3 + m_Seed % 5 : 2 + m_Seed % 5;
			double alt = altMSL;
			for(int i=0; i<n; i++)
			{
				double ang = PI*2*Hash01(m_Seed, i);
				double rr = m_Radius*sqrt(Hash01(m_Seed, 50 + i));
				double cx = rr*cos(ang), cy = rr*sin(ang);
				double r = m_Width*(.6 + .4*Hash01(m_Seed, 100 + i));
				double x = sqrt((lx - cx)*(lx - cx) + (ly - cy)*(ly - cy))/r;
				if(buttes)
				{
					double top = m_BaseMSL + m_Height*(.6 + .4*Hash01(m_Seed, 150 + i));
					double prof = 1 - Smooth(.78, 1.04, x);
					if(prof > 0 && top > alt)
						alt += (top - alt)*prof;
				}
				else
					alt = MIN(alt, altMSL - m_Height*(1 - Smooth(.75, 1., x)));
			}
			return alt;
		}
	case KIND_DuneField:
		{
			double mask = 1 - Smooth(.6, 1., d/m_Radius);
			if(mask <= 0)
				return altMSL;
			double th = PI*2*Hash01(m_Seed, 7);
			double u = lx*cos(th) + ly*sin(th), v = -lx*sin(th) + ly*cos(th);
			double ph = u/m_Width + .6*Wiggle(m_Seed, v/(m_Width*4));
			ph -= floor(ph);
			double prof = ph < .72 ? Smooth(0., .72, ph) : 1 - Smooth(.72, 1., ph);
			double amp = .7 + .3*Wiggle(m_Seed + 3, u/(m_Width*6));
			if(mask > .2)
				HidePlants(hidePlants);
			return altMSL + m_Height*prof*mask*amp;
		}
	case KIND_SaltFlat:
		{
			double x = d/m_Radius;
			double w = Smooth(.75, 1.05, x);
			if(x < .9)
			{
				Pave(pavementType, WORLDTEX_DirtCrackedSmooth);
				HidePlants(hidePlants);
				if(hideRocks)
					*hideRocks = true;
			}
			return m_BaseMSL*(1 - w) + altMSL*w;
		}
	case KIND_DryCanyon:
	case KIND_GlacialValley:
		{
			bool glacial = m_Kind == KIND_GlacialValley;
			double lat = Lateral(tr, t, d, side, len, m_Width, m_Seed, glacial ? .6 : 1.2);
			double carve = m_Height*(1 - (glacial ? Smooth(.45, 1.1, lat) : Smooth(.6, 1., lat)))
					*Smooth(-.05, .08, tr)*Smooth(1.05, .9, tr);
			if(!glacial && len > 0)
			{
				AuPoint fwd = ab*(1/len);
				for(int k=0; k<2; k++)
				{
					AuPoint s = a + ab*(.3 + .35*Hash01(m_Seed, 10 + k));
					AuPoint up = s;
					up.Unit();
					AuPoint across = up.Cross(fwd);
					across.Unit();
					double ang = (.6 + .4*Hash01(m_Seed, 12 + k))*(k ? -1 : 1);
					AuPoint e = s + (fwd*cos(ang) + across*sin(ang))*(len*(.3 + .15*Hash01(m_Seed, 14 + k)));
					AuPoint se = e - s;
					double sl = se.Length();
					if(sl <= 0)
						continue;
					double bt = (p - s).Dot(se)/(sl*sl);
					double bc = bt < 0 ? 0 : bt > 1 ? 1 : bt;
					double bx = (p - (s + se*bc)).Length()/(m_Width*.7);
					carve = MAX(m_Height*.7*(1 - Smooth(.6, 1., bx))*Smooth(1.05, .85, bt), carve);
				}
			}
			double carved = altMSL - carve;
			if(carved < FeetPerMeter())
				return MIN(altMSL, (double)FeetPerMeter());
			return carved;
		}
	case KIND_IceSheet:
		{
			double x = dRound/m_Radius;
			double top = m_BaseMSL + m_Height*pow(MAX(1 - x*x, 0.), .6);
			return altMSL + MAX(top - altMSL, 0.)*Smooth(1., .8, d/m_Radius);
		}
	case KIND_CrevasseField:
		{
			double mask = 1 - Smooth(.5, 1., d/m_Radius);
			if(mask <= 0)
				return altMSL;
			double th = PI*2*Hash01(m_Seed, 7);
			double u = lx*cos(th) + ly*sin(th), v = -lx*sin(th) + ly*cos(th);
			double ph = u/m_Width + .8*Wiggle(m_Seed, v/(m_Width*8));
			int n = (int)floor(ph + .5);
			double cell = v/(m_Width*6);
			int ci = (int)floor(cell);
			if(Hash01(m_Seed, n*977 + ci) < .3)
				return altMSL;
			double cp = cell - ci;
			double cw = MAX(2.5*FeetPerMeter(), m_Width*.18);
			double prof = 1 - Smooth(cw*.45, cw, fabs(ph - n)*m_Width);
			return altMSL - m_Height*mask*prof*Smooth(0., .15, cp)*Smooth(1., .85, cp);
		}
	default:
		return altMSL;
	}
}

double AuGeoLandform::AdjustAltMSL(const DaWorldLL& llworld, const AuGlobeLL& ll, double altMSL, bool& hideRocks, int& hideGrass,
		bool& hideShrubs, bool& hideTrees, WORLDTEX_TYPE& pavementType, int& onRoadOrGrader, AuTime& newest) const
{
	Q_UNUSED(onRoadOrGrader);
	Q_UNUSED(newest);
	bool plants = false, rocks = false;
	double alt = Shape(llworld, ll, altMSL, &plants, &rocks, &pavementType);
	if(plants)
	{
		if(hideGrass == 0)
			hideGrass = 1;
		hideShrubs = true;
		hideTrees = true;
	}
	if(rocks)
		hideRocks = true;
	return alt;
}

double AuGeoLandform::AdjustAltMSL(const DaWorldLL& llworld, const AuGlobeLL& ll, double altMSL, WORLDTEX_TYPE& pavementType,
		int& onRoadOrGrader, AuTime& newest) const
{
	Q_UNUSED(onRoadOrGrader);
	Q_UNUSED(newest);
	return Shape(llworld, ll, altMSL, 0, 0, &pavementType);
}

double AuGeoLandform::AdjustAltMSLUndeveloped(const DaWorldLL& llworld, const AuGlobeLL& ll, double altMSL) const
{
	return Shape(llworld, ll, altMSL, 0, 0, 0);
}

void AuGeoLandform::RandomInit(const DaWorldLL& llworld, const AuDice& Cdice, const AuGeologicalFeatures& existing)
{
	AuDice dice(Cdice);
	if(IsWonder())
	{
		WonderInit(llworld, dice, existing);
		return;
	}
	double A = llworld.AltitudeIncrement();
	double R = A*100;
	double fm = FeetPerMeter();
	m_Seed = dice.Random();

	double lo = fm, hi = 1e30, minLat = 0;
	switch(m_Kind)
	{
	case KIND_Lake:
	case KIND_Sinkholes:
		hi = A*.4;
		break;
	case KIND_CalderaLake:
	case KIND_SaltFlat:
		hi = A*.6;
		break;
	case KIND_LavaChannel:
		hi = A*.3;
		break;
	case KIND_Atoll:
		lo = -A*.6;
		hi = -A*.05;
		break;
	case KIND_Fjord:
		lo = fm*.5;
		hi = A*.25;
		minLat = .6;
		break;
	case KIND_Delta:
		lo = fm*.5;
		hi = A*.25;
		break;
	case KIND_GlacialValley:
		lo = A*.8;
		break;
	case KIND_IceSheet:
		minLat = .8;
		break;
	default:
		break;
	}
	bool found = false;
	m_LL = FindSpot(llworld, dice, existing, lo, hi, minLat, 400, A*30, found);
	if(!found && minLat > 0)
		m_LL = FindSpot(llworld, dice, existing, lo, hi, 0, 400, A*30, found);
	if(!found && m_Kind != KIND_Atoll)
		m_LL = FindSpot(llworld, dice, existing, fm, 1e30, 0, 400, A*30, found);
	if(!found)
		AuGeologicalFeature::RandomInit(llworld, dice, existing);
	m_BaseMSL = AltAt(llworld, m_LL);
	m_LL2 = m_LL;

	double length = 0;
	switch(m_Kind)
	{
	case KIND_CraterChain:
		length = R*Between(dice, .03, .06);
		m_Width = R*Between(dice, .004, .008);
		m_Height = A*Between(dice, .3, .6);
		break;
	case KIND_Basin:
		m_Radius = R*Between(dice, .05, .09);
		m_Height = A*Between(dice, .4, .8);
		break;
	case KIND_Rille:
		length = R*Between(dice, .06, .14);
		m_Width = R*Between(dice, .003, .006);
		m_Height = A*Between(dice, .25, .5);
		break;
	case KIND_Scarp:
		length = R*Between(dice, .06, .15);
		m_Width = R*Between(dice, .002, .004);
		m_Height = A*Between(dice, .3, .7);
		m_Radius = length*.25;
		break;
	case KIND_RayCrater:
		m_Radius = R*Between(dice, .008, .016);
		m_Height = A*Between(dice, .4, .8);
		break;
	case KIND_CalderaLake:
		m_Radius = R*Between(dice, .03, .05);
		m_Width = R*Between(dice, .008, .014);
		m_Height = A*Between(dice, .6, 1.2);
		break;
	case KIND_ShieldVolcano:
		m_Radius = R*Between(dice, .05, .09);
		m_Width = R*Between(dice, .004, .007);
		m_Height = A*Between(dice, .8, 1.8);
		break;
	case KIND_LavaChannel:
		length = R*Between(dice, .05, .12);
		m_Width = R*Between(dice, .003, .006);
		m_Height = A*Between(dice, .06, .15);
		break;
	case KIND_CollapsePits:
		length = R*Between(dice, .02, .04);
		m_Width = R*Between(dice, .002, .004);
		m_Height = A*Between(dice, .3, .7);
		break;
	case KIND_Lake:
		m_Radius = R*Between(dice, .015, .035);
		m_Height = A*Between(dice, .06, .15);
		break;
	case KIND_Atoll:
		m_Radius = R*Between(dice, .01, .022);
		m_Width = R*Between(dice, .002, .004);
		m_Height = A*Between(dice, .03, .06);
		break;
	case KIND_Fjord:
		length = R*Between(dice, .05, .1);
		m_Width = R*Between(dice, .004, .008);
		m_Height = A*Between(dice, .4, .8);
		break;
	case KIND_Delta:
		m_Radius = R*Between(dice, .015, .03);
		m_Width = R*Between(dice, .0015, .003);
		break;
	case KIND_Sinkholes:
		m_Radius = R*Between(dice, .006, .012);
		m_Width = R*Between(dice, .0012, .003);
		m_Height = MAX(0.f, m_BaseMSL) + A*Between(dice, .05, .15);
		break;
	case KIND_Escarpment:
		length = R*Between(dice, .12, .22);
		m_Width = R*Between(dice, .003, .006);
		m_Height = A*Between(dice, .8, 1.5);
		m_Radius = length*.3;
		break;
	case KIND_DuneField:
		m_Radius = R*Between(dice, .03, .05);
		m_Width = R*Between(dice, .002, .004);
		m_Height = A*Between(dice, .04, .09);
		break;
	case KIND_SaltFlat:
		m_Radius = R*Between(dice, .02, .04);
		break;
	case KIND_Buttes:
		m_Radius = R*Between(dice, .015, .03);
		m_Width = R*Between(dice, .004, .008);
		m_Height = A*Between(dice, .4, 1.);
		break;
	case KIND_DryCanyon:
		length = R*Between(dice, .06, .12);
		m_Width = R*Between(dice, .003, .006);
		m_Height = A*Between(dice, .5, 1.);
		m_Radius = length*.36;
		break;
	case KIND_GlacialValley:
		length = R*Between(dice, .06, .12);
		m_Width = R*Between(dice, .008, .016);
		m_Height = A*Between(dice, .6, 1.2);
		break;
	case KIND_IceSheet:
		m_Radius = R*Between(dice, .05, .09);
		m_Height = A*Between(dice, .8, 1.8);
		break;
	case KIND_Cryovolcano:
		m_Radius = R*Between(dice, .02, .04);
		m_Width = R*Between(dice, .003, .005);
		m_Height = A*Between(dice, .5, 1.);
		break;
	case KIND_CrevasseField:
		m_Radius = R*Between(dice, .015, .03);
		m_Width = fm*Between(dice, 12, 20);
		m_Height = A*Between(dice, .1, .25);
		break;
	default:
		break;
	}

	if(m_Kind == KIND_Lake && found)
	{
		for(int tries=0; tries<40; tries++)
		{
			bool bad = false;
			for(int i=0; i<12 && !bad; i++)
				bad = AltAt(llworld, OffsetLL(llworld, m_LL, PI*2*i/12, m_Radius*2, R)) < 0
						|| AltAt(llworld, OffsetLL(llworld, m_LL, PI*2*i/12, m_Radius*1.3, R)) > hi;
			if(!bad)
				break;
			m_LL = FindSpot(llworld, dice, existing, lo, hi, minLat, 400, A*30, found);
			if(!found)
				break;
		}
		m_BaseMSL = AltAt(llworld, m_LL);
		m_LL2 = m_LL;
	}

	if(m_Kind == KIND_Fjord || m_Kind == KIND_Delta)
	{
		double lowest;
		double reach = m_Kind == KIND_Fjord ? length*.45 : m_Radius;
		double seaward = LowestDirection(llworld, m_LL, reach, R, lowest);
		m_LL2 = OffsetLL(llworld, m_LL, seaward, reach, R);
		if(m_Kind == KIND_Fjord)
			m_LL = OffsetLL(llworld, m_LL, seaward + PI, length*.55, R);
	}
	else if(IsLinear())
	{
		double angle = Between(dice, 0, PI*2);
		if(m_Kind == KIND_LavaChannel)
		{
			double lowest;
			angle = LowestDirection(llworld, m_LL, length, R, lowest);
		}
		m_LL2 = OffsetLL(llworld, m_LL, angle, length, R);
	}
	m_Reach.Reset();
}

void AuGeoLandform::CustomInit(const DaWorldLL& llworld, const AuDice& dice, const AuGeologicalFeatures& existing,
		const AuGlobeLLF& ll, double scale, double angle)
{
	RandomInit(llworld, dice, existing);

	AuPoint p1 = UnitAt(m_LL), p2 = UnitAt(m_LL2);
	double sep = acos(MAX(MIN(1., p1.Dot(p2)), -1.));
	double bearing = 0;
	if(sep > .000000001)
	{
		AuPoint east = AuPoint(0,0,1).Cross(p1);
		if(east.Length() < .000000001)
			east = AuPoint(1,0,0);
		east.Unit();
		AuPoint north = p1.Cross(east);
		AuPoint d = p2 - p1*p1.Dot(p2);
		bearing = atan2(d.Dot(north), d.Dot(east));
	}
	if(angle >= 0)
		bearing = angle;

	m_LL = ll;
	m_Radius *= (float)scale;
	m_Width *= (float)scale;
	double R = 1000000.;
	m_LL2 = sep > .000000001 ? OffsetLL(llworld, m_LL, bearing, sep*scale*R, R) : m_LL;
	m_BaseMSL = (float)AltAt(llworld, m_LL);
	m_Reach.Reset();
}

QString AuGeoLandform::IndigenousName(HYDROGRAPHIC_LIQUID hliq, quint32 worldGenSeed) const
{
	Q_UNUSED(worldGenSeed);
	switch(m_Kind)
	{
	case KIND_CraterChain:
		return QObject::tr("a crater chain");
	case KIND_Basin:
		return QObject::tr("a basin");
	case KIND_Rille:
		return QObject::tr("a rille");
	case KIND_Scarp:
		return QObject::tr("a scarp");
	case KIND_RayCrater:
		return QObject::tr("a rayed crater");
	case KIND_CalderaLake:
		switch(hliq)
		{
		case HYDRO_Lava:
			return QObject::tr("a caldera lava lake");
		case HYDRO_Water:
			return QObject::tr("a crater lake");
		case HYDRO_SupercooledLiquid:
			return QObject::tr("a supercooled caldera lake");
		default:
			return QObject::tr("a dry caldera");
		}
	case KIND_ShieldVolcano:
		return QObject::tr("a shield volcano");
	case KIND_LavaChannel:
		switch(hliq)
		{
		case HYDRO_Lava:
			return QObject::tr("a lava channel");
		case HYDRO_None:
			return QObject::tr("a dry channel");
		default:
			return QObject::tr("a flooded channel");
		}
	case KIND_CollapsePits:
		return QObject::tr("a row of collapse pits");
	case KIND_Lake:
		switch(hliq)
		{
		case HYDRO_Water:
			return QObject::tr("a lake");
		case HYDRO_Lava:
			return QObject::tr("a lava lake");
		case HYDRO_SupercooledLiquid:
			return QObject::tr("a supercooled lake");
		default:
			return QObject::tr("a dry lake bed");
		}
	case KIND_Atoll:
		return QObject::tr("an atoll");
	case KIND_Fjord:
		return QObject::tr("a fjord");
	case KIND_Delta:
		return QObject::tr("a river delta");
	case KIND_Sinkholes:
		return hliq == HYDRO_Water ? QObject::tr("flooded sinkholes") : QObject::tr("sinkholes");
	case KIND_Escarpment:
		return QObject::tr("an escarpment");
	case KIND_DuneField:
		return QObject::tr("a dune field");
	case KIND_SaltFlat:
		return QObject::tr("a salt flat");
	case KIND_Buttes:
		return QObject::tr("a group of buttes");
	case KIND_DryCanyon:
		return QObject::tr("a dry canyon");
	case KIND_GlacialValley:
		return QObject::tr("a glacial valley");
	case KIND_IceSheet:
		return QObject::tr("an ice sheet");
	case KIND_Cryovolcano:
		return QObject::tr("an ice volcano");
	case KIND_CrevasseField:
		return QObject::tr("a crevasse field");
	case KIND_GreatCrater:
		return QObject::tr("a giant crater");
	case KIND_WorldRift:
		return QObject::tr("a great rift valley");
	case KIND_TitanCaldera:
		return QObject::tr("a giant volcano");
	case KIND_StoneForest:
		return QObject::tr("a stone forest");
	case KIND_ImpactTrain:
		return QObject::tr("a long chain of impact craters");
	case KIND_RingMountains:
		return QObject::tr("a ring of mountains");
	case KIND_DuneSea:
		return QObject::tr("a sand sea");
	case KIND_GlacierThrone:
		return QObject::tr("an ice cap");
	case KIND_ShatteredPlateau:
		return QObject::tr("a broken plateau");
	case KIND_SpiralMesa:
		return QObject::tr("a spiral mesa");
	case KIND_BullseyeDome:
		return QObject::tr("a ringed dome");
	case KIND_ThousandLakes:
		return QObject::tr("a lake district");
	case KIND_Fjordland:
		return QObject::tr("a fjord coast");
	case KIND_ArchipelagoCrown:
		return QObject::tr("a ring of islands");
	case KIND_SkySteps:
		return QObject::tr("a terraced highland");
	case KIND_BlackGlassPlain:
		return QObject::tr("an obsidian plain");
	case KIND_TheScar:
		return QObject::tr("a long trench");
	case KIND_TwinPeaks:
		return QObject::tr("twin peaks");
	case KIND_SunkenForest:
		return QObject::tr("a sunken forest");
	case KIND_CraterGarden:
		return QObject::tr("a green crater");
	case KIND_CinderConeField:
		return QObject::tr("a cinder cone field");
	case KIND_IceLabyrinth:
		return QObject::tr("an ice maze");
	case KIND_CanyonDelta:
		return QObject::tr("a branching canyon");
	case KIND_ChasmPit:
		return QObject::tr("a deep chasm");
	case KIND_MountainWall:
		return QObject::tr("a mountain range");
	case KIND_StairFallsGorge:
		return QObject::tr("a stepped gorge");
	case KIND_PetrifiedGrove:
		return QObject::tr("a petrified forest");
	case KIND_StarfallField:
		return QObject::tr("a crater field");
	case KIND_InlandSea:
		return hliq == HYDRO_None ? QObject::tr("a dry sea bed") : QObject::tr("an inland sea");
	default:
		return QObject::tr("a landform");
	}
}

QString AuGeoLandform::TransporterName(HYDROGRAPHIC_LIQUID hliq) const
{
	switch(m_Kind)
	{
	case KIND_CraterChain:
		return QObject::tr("Crater Chain");
	case KIND_Basin:
		return QObject::tr("Basin");
	case KIND_Rille:
		return QObject::tr("Rille");
	case KIND_Scarp:
		return QObject::tr("Scarp");
	case KIND_RayCrater:
		return QObject::tr("Rayed Crater");
	case KIND_CalderaLake:
		return hliq == HYDRO_None ? QObject::tr("Caldera") : QObject::tr("Caldera Lake");
	case KIND_ShieldVolcano:
		return QObject::tr("Shield Volcano");
	case KIND_LavaChannel:
		return hliq == HYDRO_Lava ? QObject::tr("Lava Channel") : QObject::tr("Channel");
	case KIND_CollapsePits:
		return QObject::tr("Collapse Pits");
	case KIND_Lake:
		return hliq == HYDRO_None ? QObject::tr("Dry Lake Bed") : QObject::tr("Lake");
	case KIND_Atoll:
		return QObject::tr("Atoll");
	case KIND_Fjord:
		return QObject::tr("Fjord");
	case KIND_Delta:
		return QObject::tr("River Delta");
	case KIND_Sinkholes:
		return QObject::tr("Sinkholes");
	case KIND_Escarpment:
		return QObject::tr("Escarpment");
	case KIND_DuneField:
		return QObject::tr("Dunes");
	case KIND_SaltFlat:
		return QObject::tr("Salt Flat");
	case KIND_Buttes:
		return QObject::tr("Buttes");
	case KIND_DryCanyon:
		return QObject::tr("Dry Canyon");
	case KIND_GlacialValley:
		return QObject::tr("Glacial Valley");
	case KIND_IceSheet:
		return QObject::tr("Ice Sheet");
	case KIND_Cryovolcano:
		return QObject::tr("Ice Volcano");
	case KIND_CrevasseField:
		return QObject::tr("Crevasses");
	case KIND_GreatCrater:
		return QObject::tr("Great Crater");
	case KIND_WorldRift:
		return QObject::tr("World Rift");
	case KIND_TitanCaldera:
		return QObject::tr("Titan Caldera");
	case KIND_StoneForest:
		return QObject::tr("Stone Forest");
	case KIND_ImpactTrain:
		return QObject::tr("Impact Train");
	case KIND_InlandSea:
		return QObject::tr("Inland Sea");
	case KIND_RingMountains:
		return QObject::tr("Ring Mountains");
	case KIND_DuneSea:
		return QObject::tr("Dune Sea");
	case KIND_GlacierThrone:
		return QObject::tr("Glacier Throne");
	case KIND_ShatteredPlateau:
		return QObject::tr("Shattered Plateau");
	case KIND_SpiralMesa:
		return QObject::tr("Spiral Mesa");
	case KIND_BullseyeDome:
		return QObject::tr("Bullseye Dome");
	case KIND_ThousandLakes:
		return QObject::tr("Thousand Lakes");
	case KIND_Fjordland:
		return QObject::tr("Fjordland");
	case KIND_ArchipelagoCrown:
		return QObject::tr("Archipelago Crown");
	case KIND_SkySteps:
		return QObject::tr("Sky Steps");
	case KIND_BlackGlassPlain:
		return QObject::tr("Black Glass Plain");
	case KIND_TheScar:
		return QObject::tr("The Scar");
	case KIND_TwinPeaks:
		return QObject::tr("Twin Peaks");
	case KIND_SunkenForest:
		return QObject::tr("Sunken Forest");
	case KIND_CraterGarden:
		return QObject::tr("Crater Garden");
	case KIND_CinderConeField:
		return QObject::tr("Cinder Cone Field");
	case KIND_IceLabyrinth:
		return QObject::tr("Ice Labyrinth");
	case KIND_CanyonDelta:
		return QObject::tr("Canyon Delta");
	case KIND_ChasmPit:
		return QObject::tr("Chasm Pit");
	case KIND_MountainWall:
		return QObject::tr("Mountain Wall");
	case KIND_StairFallsGorge:
		return QObject::tr("Stair Falls Gorge");
	case KIND_PetrifiedGrove:
		return QObject::tr("Petrified Grove");
	case KIND_StarfallField:
		return QObject::tr("Starfall Field");
	default:
		return QObject::tr("Landform");
	}
}

bool AuGeoLandform::IsArc() const
{
	return m_Kind == KIND_WorldRift || m_Kind == KIND_ImpactTrain || m_Kind == KIND_TheScar || m_Kind == KIND_MountainWall;
}

double AuGeoLandform::WonderShape(const DaWorldLL& llworld, const AuGlobeLL& ll, double altMSL, bool* hidePlants, bool* hideRocks,
		WORLDTEX_TYPE* pavementType) const
{
	double A = llworld.AltitudeIncrement();
	double R = A*100;
	const Strip s = GetStrip(llworld);
	double G = s.ring ? s.radius : R;
	AuPoint pu = StripUnit(s, ll);
	AuPoint au = StripUnit(s, m_LL);

	if(IsArc())
	{
		AuPoint bu = StripUnit(s, m_LL2);
		AuPoint n = au.Cross(bu);
		if(n.Length() < .000000000001)
			return altMSL;
		n.Unit();
		AuPoint e2 = n.Cross(au);
		double c = pu.Dot(n);
		double v = G*asin(c < -1 ? -1 : c > 1 ? 1 : c);
		if(fabs(v) > Extent())
			return altMSL;
		double alpha = atan2(pu.Dot(e2), pu.Dot(au));
		if(alpha < 0)
			alpha += PI*2;
		double t = alpha/m_Radius;
		if(t > 1.05)
			return altMSL;
		double u = alpha*G;
		double e = Smooth(0., .03, t)*Smooth(1., .97, t);
		switch(m_Kind)
		{
		case KIND_WorldRift:
			{
				double wig = m_Width*1.5*Wiggle(m_Seed, u/(m_Width*12));
				double vv = fabs(v - wig)/m_Width;
				double carve = m_Height*(1 - Smooth(.55, 1., vv))*e;
				for(int k=0; k<8; k++)
				{
					double uk = (.1 + .8*Hash01(m_Seed, 300 + k))*m_Radius*G;
					double side = Hash01(m_Seed, 310 + k) < .5 ? -1. : 1.;
					double a = .9 + .5*Hash01(m_Seed, 320 + k);
					double dx = cos(a), dy = side*sin(a);
					double lb = m_Width*(6 + 8*Hash01(m_Seed, 330 + k));
					double px = u - uk, py = v;
					double s = px*dx + py*dy;
					s = s < 0 ? 0 : s > lb ? lb : s;
					double dist = sqrt((px - dx*s)*(px - dx*s) + (py - dy*s)*(py - dy*s));
					double bw = m_Width*.5*(1 - .6*s/lb);
					carve = MAX(m_Height*.7*(1 - .7*s/lb)*(1 - Smooth(.6, 1., dist/bw))*e, carve);
				}
				double h = altMSL - carve;
				if(carve > 0 && h < m_BaseMSL)
					h = MIN(altMSL, (double)m_BaseMSL);
				double lip = (fabs(v - wig) - m_Width*1.3)/(m_Width*.8);
				return h + m_Height*.12*exp(-lip*lip)*e;
			}
		case KIND_ImpactTrain:
			{
				int n = 8 + m_Seed % 7;
				double low = 0, high = 0;
				for(int i=0; i<n; i++)
				{
					double ti = (i + .3 + .4*Hash01(m_Seed, 400 + i))/n;
					double r = m_Width*(1 - .55*ti)*(.75 + .5*Hash01(m_Seed, 410 + i));
					double vi = m_Width*1.5*(Hash01(m_Seed, 420 + i) - .5);
					double du = u - ti*m_Radius*G, dvv = v - vi;
					double xr = sqrt(du*du + dvv*dvv)/r;
					double depth = m_Height*r/m_Width;
					low = MIN(low, depth*BowlIn(xr));
					high = MAX(depth*Rim(xr), high);
				}
				return altMSL + low + high;
			}
		case KIND_TheScar:
			{
				double av = fabs(v)/m_Width;
				double carve = av < 1 ? m_Height*pow(1 - av, 1.5) : 0.;
				double lip = (fabs(v) - m_Width)/(m_Width*.6);
				return altMSL + (m_Height*.25*exp(-lip*lip) - carve)*e;
			}
		case KIND_MountainWall:
			{
				double te = Smooth(0., .2, t)*Smooth(1., .8, t);
				if(te <= 0)
					return altMSL;
				double vm = v - m_Width*1.2*Wiggle(m_Seed, u/(m_Width*10));
				double wm = m_Width*(.7 + .6*(.5 + .5*Noise2(m_Seed + 11, u/(m_Width*7), 3.1)));
				double ridge = exp(-(vm/wm)*(vm/wm));
				double crest = .55 + .45*(.5 + .5*Noise2(m_Seed, u/(m_Width*5), 0.))
						+ .35*MAX(Noise2(m_Seed + 5, u/(m_Width*1.6), 1.7), 0.);
				double sw = wm*2.2;
				double spurs = .25*exp(-(vm/sw)*(vm/sw))*MAX(Noise2(m_Seed + 17, u/(m_Width*.9), vm/(m_Width*.9)), 0.);
				return altMSL + m_Height*(ridge*crest + spurs)*te;
			}
		default:
			return altMSL;
		}
	}

	double reach = Extent()*1.3;
	if(pu.Dot(au) < cos(MIN(reach/G, 3.)))
		return altMSL;
	const Frame f = FrameAt(au);
	AuPoint dv = (pu - au)*G;
	double lx = dv.Dot(f.east), ly = dv.Dot(f.north);
	double d = sqrt(lx*lx + ly*ly);
	if(d > reach)
		return altMSL;
	double ang = atan2(ly, lx);
	double x = d/m_Radius;
	double xo = d/(m_Radius*Outline(m_Seed, ang));

	switch(m_Kind)
	{
	case KIND_GreatCrater:
	case KIND_CraterGarden:
		{
			double rim = altMSL + A*.8;
			double bed = m_BaseMSL - m_Height;
			if(xo < 1)
			{
				double w = Smooth(.5, 1., xo);
				double h = bed + (rim - bed)*(w*.35 + Terrace(w, 4., 2.5)*.65);
				if(m_Kind == KIND_GreatCrater && xo < .2)
					h += m_Height*.55*(1 - Smooth(0., .2, xo))*(.55 + .45*Noise2(m_Seed, lx/(m_Radius*.05), ly/(m_Radius*.05)));
				return h;
			}
			return altMSL + A*.8*(1 - Smooth(1., 1.6, xo));
		}
	case KIND_TitanCaldera:
		{
			if(x >= 1)
				return altMSL;
			double h = altMSL + m_Height*pow(1 - x, 1.3);
			int k = 6 + m_Seed % 4;
			for(int i=0; i<k; i++)
			{
				double diff = AngleDiff(ang, PI*2*Hash01(m_Seed, 500 + i));
				if(cos(diff) <= 0)
					continue;
				double lat = fabs(d*sin(diff) - m_Radius*.05*Wiggle(m_Seed + 40 + i, d/(m_Radius*.3))*Smooth(.15, .4, x));
				double w = m_Radius*.03*(.5 + x);
				if(lat < w)
					h -= A*.35*(1 - Smooth(.4, 1., lat/w))*Smooth(.22, .3, x)*Smooth(.97, .85, x);
			}
			double rc = m_Radius*.2;
			if(d < rc)
			{
				double wv = Smooth(.4, 1., d/rc);
				double bench = wv*.4 + Terrace(wv, 3., 2.2)*.6;
				h = -A*.15*(1 - bench) + h*bench;
			}
			if(x < .85)
				HidePlants(hidePlants);
			return h;
		}
	case KIND_StoneForest:
	case KIND_PetrifiedGrove:
		{
			double cell = m_Width*3;
			double gx = lx/cell, gy = ly/cell;
			int cx = (int)floor(gx), cy = (int)floor(gy);
			double h = altMSL;
			for(int j=-1; j<=1; j++)
				for(int i=-1; i<=1; i++)
				{
					quint32 cs = CellSeed(m_Seed, cx + i, cy + j);
					double px = (cx + i + .2 + .6*Hash01(cs, 1))*cell, py = (cy + j + .2 + .6*Hash01(cs, 2))*cell;
					double pd = sqrt(px*px + py*py);
					double mask = 1 - Smooth(.7, 1., pd/(m_Radius*Outline(m_Seed, atan2(py, px))));
					if(Hash01(cs, 3) >= .8*mask)
						continue;
					double r = m_Width*(.6 + .4*Hash01(cs, 4));
					double top = m_BaseMSL + m_Height*(.45 + .55*Hash01(cs, 5));
					double dist = sqrt((lx - px)*(lx - px) + (ly - py)*(ly - py));
					double prof = 1 - Smooth(.78, 1., dist/r);
					if(prof > 0 && top > h)
						h += (top - h)*prof;
				}
			if(m_Kind == KIND_PetrifiedGrove && xo < 1)
				HidePlants(hidePlants);
			return h;
		}
	case KIND_InlandSea:
		{
			if(xo < 1)
			{
				double h = MIN(altMSL, -m_Height*(1 - xo*xo));
				double n = Noise2(m_Seed, lx/(m_Radius*.3), ly/(m_Radius*.3));
				double isl = Smooth(.45, .75, n)*Smooth(.85, .6, xo);
				return h + (A*.9 - h)*isl;
			}
			double s = Smooth(1., 1.4, xo);
			return MIN(altMSL, 0.)*(1 - s) + altMSL*s;
		}
	case KIND_RingMountains:
		{
			double dr = (d - m_Radius)/m_Width;
			double ridge = m_Height*exp(-dr*dr)*(.7 + .3*Noise2(m_Seed, lx/(m_Radius*.35), ly/(m_Radius*.35)))
					+ m_Height*.35*exp(-dr*dr*2)*MAX(Noise2(m_Seed + 5, lx/(m_Width*1.2), ly/(m_Width*1.2)), 0.);
			double fl = Smooth(1., .8, x);
			return altMSL + (m_BaseMSL + (altMSL - m_BaseMSL)*.2 - altMSL)*fl + ridge;
		}
	case KIND_DuneSea:
		{
			double mask = 1 - Smooth(.6, 1., xo);
			if(mask <= 0)
				return altMSL;
			double th = PI*2*Hash01(m_Seed, 7);
			if(mask > .2)
				HidePlants(hidePlants);
			double var = .55 + .45*(.5 + .5*Noise2(m_Seed + 3, lx/(m_Width*5), ly/(m_Width*5)));
			return altMSL + m_Height*(Dune(lx, ly, th, m_Width, m_Seed)*.85 + Dune(lx, ly, th + .35, m_Width, m_Seed)*.15)*mask*var;
		}
	case KIND_GlacierThrone:
		{
			double top = m_BaseMSL + m_Height*pow(MAX(1 - x*x, 0.), .6);
			double h = altMSL + MAX(top - altMSL, 0.)*Smooth(1., .82, x);
			if(x > .55 && x < .95)
			{
				double dd = d + m_Radius*.03*Noise2(m_Seed + 21, lx/(m_Radius*.1), ly/(m_Radius*.1));
				double p = dd/(m_Radius*.025) - floor(dd/(m_Radius*.025));
				double crack = 1 - Smooth(.04, .1, MIN(p, 1 - p));
				double brk = Smooth(-.1, .2, Noise2(m_Seed, lx/(m_Radius*.08), ly/(m_Radius*.08)));
				h -= A*.35*crack*brk*Smooth(.55, .62, x)*Smooth(.95, .88, x);
			}
			int k = 5 + m_Seed % 4;
			for(int i=0; i<k; i++)
			{
				double diff = AngleDiff(ang, PI*2*Hash01(m_Seed, 600 + i));
				if(cos(diff) <= 0)
					continue;
				double lat = fabs(d*sin(diff) - m_Radius*.06*Wiggle(m_Seed + 60 + i, d/(m_Radius*.35))*Smooth(.3, .6, x));
				double w = m_Radius*.06;
				double carve = A*1.2*(1 - Smooth(.45, 1.1, lat/w))*Smooth(.35, .5, x)*Smooth(1.15, 1., x);
				if(carve > 0)
					h = MAX(MIN(h, (double)FeetPerMeter()), h - carve);
			}
			return h;
		}
	case KIND_ShatteredPlateau:
		{
			double pm = Smooth(1., .9, xo);
			double h = altMSL + MAX(m_BaseMSL + m_Height - altMSL, 0.)*pm;
			double ed = VoronoiEdge(m_Seed, lx/m_Width, ly/m_Width)*m_Width;
			h -= m_Height*.85*(1 - Smooth(R*.0009, R*.003, ed))*pm;
			return h;
		}
	case KIND_SpiralMesa:
		{
			if(x >= 1)
				return altMSL;
			double turns = 4 + m_Seed % 4;
			double a = (ang + PI)/(PI*2);
			double uu = x*turns + a;
			double p = uu - floor(uu);
			double h = (m_Height*(1 - x) + m_Height/turns*(p - Smooth(.7, 1., p)))*Smooth(1., .93, x);
			return altMSL + MAX(h, 0.);
		}
	case KIND_BullseyeDome:
		{
			if(x >= 1)
				return altMSL;
			double k = 4 + m_Seed % 3;
			double dome = m_Height*.55*pow(1 - x*x, 1.5);
			double rings = m_Height*.35*(.5 + .5*cos(x*k*PI*2))*Smooth(.08, .2, x)*Smooth(1., .85, x);
			return altMSL + dome + rings;
		}
	case KIND_ThousandLakes:
		{
			double mask = Smooth(1., .75, xo);
			if(mask <= 0)
				return altMSL;
			double level = A*.05;
			double low = mask*Smooth(A*1.2, A*.4, altMSL);
			double h = altMSL + (level + (altMSL - level)*.08 - altMSL)*low;
			double cell = m_Width;
			int cx = (int)floor(lx/cell), cy = (int)floor(ly/cell);
			for(int j=-1; j<=1; j++)
				for(int i=-1; i<=1; i++)
				{
					quint32 cs = CellSeed(m_Seed, cx + i, cy + j);
					if(Hash01(cs, 3) >= .65)
						continue;
					double px = (cx + i + .25 + .5*Hash01(cs, 1))*cell, py = (cy + j + .25 + .5*Hash01(cs, 2))*cell;
					double pd = sqrt(px*px + py*py);
					if(Smooth(1., .75, pd/(m_Radius*Outline(m_Seed, atan2(py, px)))) < .6)
						continue;
					double r = cell*(.2 + .25*Hash01(cs, 4));
					double dist = sqrt((lx - px)*(lx - px) + (ly - py)*(ly - py));
					if(dist < r)
						h = MIN(h, -A*.04 + (level + A*.04)*Smooth(.55, 1., dist/r));
				}
			return h;
		}
	case KIND_Fjordland:
	case KIND_CanyonDelta:
	case KIND_StairFallsGorge:
		{
			AuPoint bu = StripUnit(s, m_LL2);
			double sx = (bu - au).Dot(f.east), sy = (bu - au).Dot(f.north);
			double sl = sqrt(sx*sx + sy*sy);
			if(sl < .000000000001)
				return altMSL;
			sx /= sl;
			sy /= sl;
			double sa = atan2(sy, sx);
			if(m_Kind == KIND_Fjordland)
			{
				double h = altMSL;
				if(h > 0)
					h += A*1.2*Smooth(1.6, 1., x)*(.6 + .4*Noise2(m_Seed, lx/(m_Radius*.2), ly/(m_Radius*.2)));
				int k = 7 + m_Seed % 6;
				for(int i=0; i<k; i++)
				{
					double o = ((double)i/(k - 1) - .5)*m_Radius*1.4 + m_Radius*.08*(Hash01(m_Seed, 700 + i) - .5);
					double ox = -sx*m_Radius*.7 - sy*o, oy = -sy*m_Radius*.7 + sx*o;
					double da = sa + (Hash01(m_Seed, 710 + i) - .5)*.5;
					double dx = cos(da), dy = sin(da);
					double lf = m_Radius*(1.4 + .6*Hash01(m_Seed, 720 + i));
					double px = lx - ox, py = ly - oy;
					double tt = MAX(MIN(1., (px*dx + py*dy)/lf), 0.);
					double lat = px*(-dy) + py*dx;
					double wig = m_Width*1.2*Wiggle(m_Seed + i, tt*6)*sin(PI*tt);
					double ex = px - dx*tt*lf, ey = py - dy*tt*lf;
					double vv = (tt <= 0 || tt >= 1) ? sqrt(ex*ex + ey*ey)/m_Width : fabs(lat - wig)/m_Width;
					double bed = -A*.04*(1 - tt) - m_Height*tt;
					double prof = 1 - Smooth(.55, 1.05, vv);
					if(h > bed)
						h = bed + (h - bed)*(1 - prof);
				}
				return h;
			}
			if(m_Kind == KIND_CanyonDelta)
			{
				int k = 8 + m_Seed % 5;
				double lift = A*1.2*Smooth(1.15, .75, x);
				double carve = 0;
				for(int i=0; i<k; i++)
				{
					double ti = sa + ((double)i/(k - 1) - .5)*1.8 + (Hash01(m_Seed, 800 + i) - .5)*.2;
					double diff = AngleDiff(ang, ti);
					if(cos(diff) <= 0)
						continue;
					double lat = d*fabs(sin(diff));
					double wig = m_Width*1.5*Wiggle(m_Seed + i, d/(m_Width*10));
					double w = m_Width*(.6 + .8*x);
					double prof = 1 - Smooth(.5, 1., fabs(lat - wig)/w);
					carve = MAX((lift + m_Height*(1 - .4*Hash01(m_Seed, 810 + i)))*prof*Smooth(0., .06, x)*Smooth(1.15, .9, x), carve);
				}
				return MAX(MIN(altMSL, -A*.06), altMSL + lift - carve);
			}
			double len = sl*G;
			double tt = (lx*sx + ly*sy)/len;
			double tc = MAX(MIN(1., (tt + 1)*.5), 0.);
			double lat = -lx*sy + ly*sx;
			double wig = m_Width*1.4*Wiggle(m_Seed, tc*3.5)*sin(PI*tc);
			double sc = MAX(MIN(1., tt), -1.)*len;
			double ex = lx - sx*sc, ey = ly - sy*sc;
			double vv = (tt <= -1 || tt >= 1) ? sqrt(ex*ex + ey*ey)/m_Width : fabs(lat - wig)/m_Width;
			double steps = 5 + m_Seed % 4;
			double q = (floor(tc*steps) + Smooth(.82, 1., tc*steps - floor(tc*steps)))/steps;
			double top = m_BaseMSL - m_Height*.35;
			double end = Smooth(0., .04, tc)*Smooth(1., .96, tc);
			double bed = MAX(MIN(altMSL, A*.04), MIN(top + (MIN(A*.04, top) - top)*q, altMSL - m_Height*.3*end));
			double prof = 1 - Smooth(.35, .75, vv);
			return altMSL > bed ? bed + (altMSL - bed)*(1 - prof) : altMSL;
		}
	case KIND_ArchipelagoCrown:
		{
			double h = altMSL;
			if(x < 1.05)
			{
				double target = -A*.1 - m_Height*Smooth(.95, .5, x);
				h += (target - h)*Smooth(1.05, .9, x);
			}
			double dr = (d - m_Radius)/m_Width;
			double reef = -A*.04;
			if(reef > h)
				h += (reef - h)*exp(-dr*dr*.6);
			int n = 11 + m_Seed % 8;
			for(int i=0; i<n; i++)
			{
				double ai = PI*2*(i + .35*Hash01(m_Seed, 900 + i))/n;
				double ri = m_Radius*(1 + .12*(Hash01(m_Seed, 910 + i) - .5));
				double si = m_Width*(.5 + .9*Hash01(m_Seed, 920 + i));
				double ix = lx - cos(ai)*ri, iy = ly - sin(ai)*ri;
				double xi = sqrt(ix*ix + iy*iy)/(si*(.8 + .4*Noise2(m_Seed + 30 + i, ix/si, iy/si)));
				if(xi < 1)
				{
					double top = -A*.04 + (A*(.15 + .45*Hash01(m_Seed, 930 + i)) + A*.04)*pow(1 - xi*xi, .7);
					h = MAX(top, h);
				}
			}
			return h;
		}
	case KIND_SkySteps:
		{
			double mask = Smooth(1., .8, xo);
			if(mask <= 0)
				return altMSL;
			double q = altMSL/m_Height;
			double fl = floor(q);
			double level = (fl + Smooth(.75, 1., q - fl))*m_Height;
			return altMSL + (level - altMSL)*mask;
		}
	case KIND_BlackGlassPlain:
		{
			double rd = (xo - .97)/.07;
			double rim = A*.22*exp(-rd*rd)*Smooth(1.2, 1.08, xo);
			double mask = Smooth(1., .82, xo);
			if(mask <= 0)
				return altMSL + rim;
			double h = altMSL + (MAX(A*.1, m_BaseMSL - A*.25) - altMSL)*mask + rim;
			double ed = VoronoiEdge(m_Seed, lx/(m_Width*2.5), ly/(m_Width*2.5))*m_Width*2.5;
			h += A*.1*(1 - Smooth(0., m_Width*.3, ed))*mask;
			double fe = VoronoiEdge(m_Seed + 3, lx/m_Width, ly/m_Width)*m_Width;
			h -= FeetPerMeter()*1.5*(1 - Smooth(.2, 1., fe/(FeetPerMeter()*2)))*mask;
			if(mask > .3)
			{
				HidePlants(hidePlants);
				if(hideRocks)
					*hideRocks = true;
			}
			return h;
		}
	case KIND_TwinPeaks:
		{
			double th = PI*2*Hash01(m_Seed, 7);
			double best = 0;
			for(int s=-1; s<=1; s+=2)
			{
				double cx = cos(th)*m_Width*s, cy = sin(th)*m_Width*s;
				double xr = sqrt((lx - cx)*(lx - cx) + (ly - cy)*(ly - cy))/m_Radius;
				if(xr < 1)
					best = MAX(m_Height*(s < 0 ? 1. : .96)*pow(1 - xr, 1.7), best);
			}
			return altMSL + best;
		}
	case KIND_SunkenForest:
		{
			double mask = Smooth(1., .8, xo);
			if(mask <= 0)
				return altMSL;
			double n = Noise2(m_Seed, lx/(m_Radius*.06), ly/(m_Radius*.06));
			double target = -A*.025 + (A*.12 + A*.025)*Smooth(.3, .55, n);
			return altMSL + (target - altMSL)*mask;
		}
	case KIND_CinderConeField:
	case KIND_StarfallField:
		{
			bool cones = m_Kind == KIND_CinderConeField;
			double cell = m_Width;
			int cx = (int)floor(lx/cell), cy = (int)floor(ly/cell);
			double low = 0, high = 0;
			for(int j=-1; j<=1; j++)
				for(int i=-1; i<=1; i++)
				{
					quint32 cs = CellSeed(m_Seed, cx + i, cy + j);
					double px = (cx + i + .25 + .5*Hash01(cs, 1))*cell, py = (cy + j + .25 + .5*Hash01(cs, 2))*cell;
					double pd = sqrt(px*px + py*py);
					double mask = 1 - Smooth(.7, 1., pd/(m_Radius*Outline(m_Seed, atan2(py, px))));
					if(Hash01(cs, 3) >= .55*mask || mask < .3)
						continue;
					double dist = sqrt((lx - px)*(lx - px) + (ly - py)*(ly - py));
					if(cones)
					{
						double r = cell*(.28 + .17*Hash01(cs, 4));
						double xr = dist/r;
						if(xr < 1)
						{
							double ch = m_Height*(.5 + .5*Hash01(cs, 5));
							high = MAX(ch*pow(1 - xr, 1.2) - (xr < .18 ? ch*.25*(1 - xr/.18) : 0.), high);
						}
					}
					else
					{
						double r = cell*(.08 + .18*Hash01(cs, 4));
						double depth = m_Height*r/(cell*.26);
						double xr = dist/r;
						low = MIN(low, depth*BowlIn(xr));
						high = MAX(depth*Rim(xr), high);
						if(xr > 1.05 && xr < 3)
						{
							int rays = 6 + (int)(Hash01(cs, 6)*5);
							double ph = (atan2(ly - py, lx - px) + PI)/(PI*2)*rays + Hash01(cs, 7);
							double off = fabs(ph - floor(ph + .5));
							if(off < .12*(1 - (xr - 1.05)/1.95))
								Pave(pavementType, WORLDTEX_RockTan);
						}
					}
				}
			if(cones && high > 0)
				HidePlants(hidePlants);
			return altMSL + low + high;
		}
	case KIND_IceLabyrinth:
		{
			double fade = Smooth(1., .85, xo);
			if(fade <= 0)
				return altMSL;
			double h = altMSL + m_Height*.5*pow(MAX(1 - x*x, 0.), .6)*fade;
			double ed = VoronoiEdge(m_Seed, lx/m_Width, ly/m_Width)*m_Width;
			h -= m_Height*.7*(1 - Smooth(R*.0018, R*.0028, ed))*fade;
			return h;
		}
	case KIND_ChasmPit:
		{
			if(xo < 1)
			{
				double bed = m_BaseMSL - m_Height;
				double wall = Smooth(.9, 1., xo);
				return bed + (altMSL + A*.1 - bed)*wall;
			}
			return altMSL + A*.1*(1 - Smooth(1., 1.3, xo));
		}
	default:
		return altMSL;
	}
}

bool AuGeoLandform::ClimateAdjust(const DaWorldLL& llworld, const AuGlobeLL& ll, double& moisture, double& growthFloor) const
{
	if(m_Kind != KIND_CraterGarden && m_Kind != KIND_MountainWall)
		return false;
	double A = llworld.AltitudeIncrement();
	double R = A*100;
	const Strip s = GetStrip(llworld);
	double G = s.ring ? s.radius : R;
	AuPoint pu = StripUnit(s, ll);
	AuPoint au = StripUnit(s, m_LL);
	if(m_Kind == KIND_CraterGarden)
	{
		if(pu.Dot(au) < cos(MIN(m_Radius*1.3/G, 3.)))
			return false;
		const Frame f = FrameAt(au);
		AuPoint dv = (pu - au)*G;
		double lx = dv.Dot(f.east), ly = dv.Dot(f.north);
		double xo = sqrt(lx*lx + ly*ly)/(m_Radius*Outline(m_Seed, atan2(ly, lx)));
		double inside = Smooth(.8, .6, xo);
		if(inside <= 0)
			return false;
		moisture += .5*inside;
		growthFloor = MAX(.62*inside, growthFloor);
		return true;
	}
	AuPoint bu = StripUnit(s, m_LL2);
	AuPoint n = au.Cross(bu);
	if(n.Length() < .000000000001)
		return false;
	n.Unit();
	double c = pu.Dot(n);
	double v = G*asin(c < -1 ? -1 : c > 1 ? 1 : c);
	if(fabs(v) > m_Width*30)
		return false;
	double alpha = atan2(pu.Dot(n.Cross(au)), pu.Dot(au));
	if(alpha < 0)
		alpha += PI*2;
	double t = alpha/m_Radius;
	double e = Smooth(0., .05, t)*Smooth(1., .95, t);
	if(e <= 0)
		return false;
	if(v > 0)
		moisture -= .45*exp(-v/(m_Width*8))*e;
	else
		moisture += .12*exp(v/(m_Width*5))*e;
	return true;
}

void AuGeoLandform::WonderInit(const DaWorldLL& llworld, AuDice& dice, const AuGeologicalFeatures& existing)
{
	double A = llworld.AltitudeIncrement();
	double R = A*100;
	double fm = FeetPerMeter();
	m_Seed = dice.Random();
	const Strip s = GetStrip(llworld);
	int seaHits = 0;
	for(int i=0; i<200; i++)
	{
		const AuGlobeLLF ll((float)Between(dice, -PI, PI), (float)(s.ring ? Between(dice, -1, 1)*PI/2 : asin(Between(dice, -1, 1))));
		seaHits += AltAt(llworld, ll) < 0;
	}
	bool wet = seaHits > 6;

	double lo = fm, hi = 1e30, minLat = 0;
	switch(m_Kind)
	{
	case KIND_InlandSea:
		hi = A*3.;
		break;
	case KIND_ThousandLakes:
	case KIND_SunkenForest:
		hi = A*.35;
		break;
	case KIND_Fjordland:
		lo = fm*.5;
		hi = A*.3;
		minLat = .5;
		break;
	case KIND_CanyonDelta:
		lo = A*.3;
		hi = A*2.5;
		break;
	case KIND_StairFallsGorge:
		lo = A*1.3;
		hi = A*4.;
		break;
	case KIND_ArchipelagoCrown:
		lo = -A*1.6;
		hi = -A*.5;
		break;
	case KIND_SkySteps:
		lo = A*1.5;
		break;
	case KIND_BlackGlassPlain:
		lo = A*.6;
		break;
	default:
		break;
	}
	bool found = false;
	m_LL = FindSpot(llworld, dice, existing, lo, hi, minLat, 600, A*50, found);
	if(!found && minLat > 0)
		m_LL = FindSpot(llworld, dice, existing, lo, hi, 0, 600, A*50, found);
	if(!found && m_Kind != KIND_ArchipelagoCrown)
		m_LL = FindSpot(llworld, dice, existing, fm, 1e30, 0, 600, A*50, found);
	if(!found)
		m_LL = FindSpot(llworld, dice, existing, -1e30, 1e30, 0, 600, A*50, found);
	if(m_Kind == KIND_InlandSea && found)
		for(int tries=0; tries<30; tries++)
		{
			bool bad = false;
			for(int i=0; i<12 && !bad; i++)
				bad = AltAt(llworld, OffsetLL(llworld, m_LL, PI*2*i/12, R*.28, R)) < 0;
			if(!bad)
				break;
			bool hit = false;
			const AuGlobeLLF next = FindSpot(llworld, dice, existing, lo, hi, minLat, 600, A*50, hit);
			if(!hit)
				break;
			m_LL = next;
		}
	m_BaseMSL = AltAt(llworld, m_LL);
	m_LL2 = m_LL;

	switch(m_Kind)
	{
	case KIND_GreatCrater:
		m_Radius = R*Between(dice, .22, .32);
		m_Height = A*Between(dice, 5., 7.);
		break;
	case KIND_WorldRift:
		m_Radius = Between(dice, 2.1, 5.2);
		m_Width = R*Between(dice, .04, .06);
		m_Height = A*Between(dice, 4., 6.);
		m_BaseMSL = wet ? -A*.35 : fm;
		break;
	case KIND_TitanCaldera:
		m_Radius = R*Between(dice, .15, .22);
		m_Height = MIN(R*.13, 850*fm)*Between(dice, .85, 1.);
		break;
	case KIND_StoneForest:
		m_Radius = R*Between(dice, .08, .12);
		m_Width = R*Between(dice, .0035, .006);
		m_Height = A*Between(dice, 2.5, 5.);
		break;
	case KIND_ImpactTrain:
		m_Radius = Between(dice, 1., 2.);
		m_Width = R*Between(dice, .035, .06);
		m_Height = A*Between(dice, 2., 3.);
		break;
	case KIND_InlandSea:
		m_Radius = R*Between(dice, .14, .22);
		m_Height = A*Between(dice, 1.5, 2.5);
		break;
	case KIND_RingMountains:
		m_Radius = R*Between(dice, .14, .22);
		m_Width = R*Between(dice, .025, .04);
		m_Height = A*Between(dice, 4., 7.);
		break;
	case KIND_DuneSea:
		m_Radius = R*Between(dice, .18, .28);
		m_Width = R*Between(dice, .015, .025);
		m_Height = A*Between(dice, .8, 1.4);
		break;
	case KIND_GlacierThrone:
		m_Radius = R*Between(dice, .16, .24);
		m_Height = A*Between(dice, 5., 8.);
		break;
	case KIND_ShatteredPlateau:
		m_Radius = R*Between(dice, .12, .18);
		m_Width = R*Between(dice, .03, .05);
		m_Height = A*Between(dice, 2.5, 4.);
		break;
	case KIND_SpiralMesa:
		m_Radius = R*Between(dice, .09, .13);
		m_Height = A*Between(dice, 5., 8.);
		break;
	case KIND_BullseyeDome:
		m_Radius = R*Between(dice, .12, .18);
		m_Height = A*Between(dice, 2., 3.5);
		break;
	case KIND_ThousandLakes:
		m_Radius = R*Between(dice, .14, .2);
		m_Width = R*Between(dice, .025, .04);
		break;
	case KIND_Fjordland:
		m_Radius = R*Between(dice, .14, .2);
		m_Width = R*Between(dice, .012, .018);
		m_Height = A*Between(dice, 1., 1.6);
		break;
	case KIND_ArchipelagoCrown:
		m_Radius = R*Between(dice, .08, .12);
		m_Width = R*Between(dice, .018, .026);
		m_Height = A*Between(dice, .6, 1.);
		break;
	case KIND_SkySteps:
		m_Radius = R*Between(dice, .12, .18);
		m_Height = A*Between(dice, .8, 1.2);
		break;
	case KIND_BlackGlassPlain:
		m_Radius = R*Between(dice, .1, .15);
		m_Width = R*Between(dice, .008, .014);
		break;
	case KIND_TheScar:
		m_Radius = Between(dice, 1.2, 2.2);
		m_Width = R*Between(dice, .015, .025);
		m_Height = A*Between(dice, 2.5, 4.);
		break;
	case KIND_TwinPeaks:
		m_Height = MIN(R*.13, 850*fm)*Between(dice, .85, 1.);
		{
			double r = R*Between(dice, .08, .1);
			m_Radius = MAX(m_Height*1.5, r);
		}
		m_Width = m_Radius*Between(dice, .6, .8);
		break;
	case KIND_SunkenForest:
		m_Radius = R*Between(dice, .08, .12);
		break;
	case KIND_CraterGarden:
		m_Radius = R*Between(dice, .06, .09);
		m_Height = A*Between(dice, 2.5, 4.);
		break;
	case KIND_CinderConeField:
		m_Radius = R*Between(dice, .12, .18);
		m_Width = R*Between(dice, .025, .035);
		m_Height = A*Between(dice, 1., 1.8);
		break;
	case KIND_IceLabyrinth:
		m_Radius = R*Between(dice, .1, .15);
		m_Width = R*Between(dice, .016, .024);
		m_Height = A*Between(dice, 2., 3.);
		break;
	case KIND_CanyonDelta:
		m_Radius = R*Between(dice, .12, .18);
		m_Width = R*Between(dice, .012, .02);
		m_Height = A*Between(dice, 2.5, 3.5);
		break;
	case KIND_ChasmPit:
		m_Radius = R*Between(dice, .04, .06);
		m_Height = A*Between(dice, 3., 5.);
		break;
	case KIND_MountainWall:
		m_Radius = Between(dice, .8, 1.4);
		m_Width = R*Between(dice, .06, .09);
		m_Height = A*Between(dice, 8., 10.);
		break;
	case KIND_StairFallsGorge:
		m_Radius = R*Between(dice, .15, .22);
		m_Width = R*Between(dice, .02, .03);
		m_Height = A*Between(dice, 2., 3.);
		break;
	case KIND_PetrifiedGrove:
		m_Radius = R*Between(dice, .06, .09);
		m_Width = R*Between(dice, .0018, .003);
		m_Height = A*Between(dice, .25, .6);
		break;
	case KIND_StarfallField:
		m_Radius = R*Between(dice, .12, .18);
		m_Width = R*Between(dice, .03, .045);
		m_Height = A*Between(dice, .5, .8);
		break;
	default:
		break;
	}

	if(IsArc())
		m_LL2 = OffsetLL(llworld, m_LL, Between(dice, 0, PI*2), R*.1, R);
	else if(m_Kind == KIND_Fjordland || m_Kind == KIND_CanyonDelta || m_Kind == KIND_StairFallsGorge)
	{
		double best = 0, lowest = 1e30;
		double reach = m_Kind == KIND_StairFallsGorge ? m_Radius : m_Radius*.8;
		for(int tries=0; tries<40; tries++)
		{
			best = 0;
			lowest = 1e30;
			for(int i=0; i<16; i++)
			{
				double h = AltAt(llworld, OffsetLL(llworld, m_LL, PI*2*i/16, reach, R));
				if(h < lowest)
				{
					lowest = h;
					best = PI*2*i/16;
				}
			}
			if(m_Kind != KIND_StairFallsGorge || !found)
				break;
			double up = AltAt(llworld, OffsetLL(llworld, m_LL, best + PI, reach, R));
			if(up > MAX(A*1.6, (double)m_BaseMSL) && lowest > -A*.5)
				break;
			bool hit = false;
			const AuGlobeLLF next = FindSpot(llworld, dice, existing, lo, hi, minLat, 600, A*50, hit);
			if(!hit)
				break;
			m_LL = next;
			m_BaseMSL = AltAt(llworld, m_LL);
		}
		m_LL2 = OffsetLL(llworld, m_LL, best, reach, R);
		if(m_Kind == KIND_StairFallsGorge)
			m_BaseMSL = MAX(AltAt(llworld, OffsetLL(llworld, m_LL, best + PI, reach, R)), (double)m_BaseMSL);
	}
	m_Reach.Reset();
}
