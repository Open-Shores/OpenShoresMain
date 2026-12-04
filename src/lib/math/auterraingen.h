// Copyright (c) 2026 OpenShores

#ifndef AUTERRAINGEN_H
#define AUTERRAINGEN_H

#include "aumath.h"
#include <QAtomicPointer>
#include <QList>
#include <QMutex>
#include <QVector>
#include <algorithm>
#include <cmath>
#include <cstdint>

class AuTerrainGen
{
public:
	enum STYLE
	{
		STYLE_Rolling,
		STYLE_Ridged,
		STYLE_Mesa,
		STYLE_Archipelago,
		STYLE_Continental,
		STYLE_Canyon,
		STYLE_Count
	};

	struct Params
	{
		double							xoff;
		double							yoff;
		double							frequency;
		double							persistence;
		int								style;
		double							seaShift;
		double							landTop;
		double							seaBottom;
		double							vegMean;
		double							moistureCdf[33];
		int								zones;
		double							zoneCdf[4][17];
		bool							detail;
		double							ringScale;

		Params() : xoff(0), yoff(0), frequency(1), persistence(.6), style(STYLE_Rolling), seaShift(0), landTop(1), seaBottom(-1),
			vegMean(.2), zones(1), detail(true), ringScale(0)
		{
			for(int i=0; i<33; i++)
				moistureCdf[i] = i/32.;
			for(int z=0; z<4; z++)
				for(int i=0; i<17; i++)
					zoneCdf[z][i] = i/16.;
		}
	};

	struct Vec
	{
		double							x;
		double							y;
		double							z;

		Vec() : x(0), y(0), z(0) {}
		Vec(double ax, double ay, double az) : x(ax), y(ay), z(az) {}
		Vec operator+(const Vec& v) const { return Vec(x + v.x, y + v.y, z + v.z); }
		Vec operator-(const Vec& v) const { return Vec(x - v.x, y - v.y, z - v.z); }
		Vec operator*(double s) const { return Vec(x*s, y*s, z*s); }
		double Dot(const Vec& v) const { return x*v.x + y*v.y + z*v.z; }
	};

	static uint32_t Mix(uint32_t h)
	{
		h ^= h >> 16;
		h *= 0x7feb352du;
		h ^= h >> 15;
		h *= 0x846ca68bu;
		h ^= h >> 16;
		return h;
	}

	static uint32_t Hash(int32_t x, int32_t y, int32_t z, uint32_t seed)
	{
		uint32_t h = seed ^ 0x9e3779b9u;
		h ^= (uint32_t)x*0x85ebca6bu;
		h = (h << 13) | (h >> 19);
		h ^= (uint32_t)y*0xc2b2ae35u;
		h = (h << 17) | (h >> 15);
		h ^= (uint32_t)z*0x27d4eb2fu;
		return Mix(h);
	}

	static Vec Gradient(uint32_t h)
	{
		static const double g[12][3] = { { 1, 1, 0 }, { -1, 1, 0 }, { 1, -1, 0 }, { -1, -1, 0 }, { 1, 0, 1 }, { -1, 0, 1 },
			{ 1, 0, -1 }, { -1, 0, -1 }, { 0, 1, 1 }, { 0, -1, 1 }, { 0, 1, -1 }, { 0, -1, -1 } };
		const int i = (int)(h % 12u);
		return Vec(g[i][0], g[i][1], g[i][2]);
	}

	static double Noise(const Vec& p, uint32_t seed, Vec& deriv)
	{
		const double fx = std::floor(p.x), fy = std::floor(p.y), fz = std::floor(p.z);
		const int32_t ix = (int32_t)fx, iy = (int32_t)fy, iz = (int32_t)fz;
		const double x = p.x - fx, y = p.y - fy, z = p.z - fz;
		const double ux = x*x*x*(x*(x*6 - 15) + 10), uy = y*y*y*(y*(y*6 - 15) + 10), uz = z*z*z*(z*(z*6 - 15) + 10);
		const double dux = 30*x*x*(x*(x - 2) + 1), duy = 30*y*y*(y*(y - 2) + 1), duz = 30*z*z*(z*(z - 2) + 1);
		Vec ga = Gradient(Hash(ix, iy, iz, seed)), gb = Gradient(Hash(ix + 1, iy, iz, seed));
		Vec gc = Gradient(Hash(ix, iy + 1, iz, seed)), gd = Gradient(Hash(ix + 1, iy + 1, iz, seed));
		Vec ge = Gradient(Hash(ix, iy, iz + 1, seed)), gf = Gradient(Hash(ix + 1, iy, iz + 1, seed));
		Vec gg = Gradient(Hash(ix, iy + 1, iz + 1, seed)), gh = Gradient(Hash(ix + 1, iy + 1, iz + 1, seed));
		const double va = ga.Dot(Vec(x, y, z)), vb = gb.Dot(Vec(x - 1, y, z)), vc = gc.Dot(Vec(x, y - 1, z));
		const double vd = gd.Dot(Vec(x - 1, y - 1, z)), ve = ge.Dot(Vec(x, y, z - 1)), vf = gf.Dot(Vec(x - 1, y, z - 1));
		const double vg = gg.Dot(Vec(x, y - 1, z - 1)), vh = gh.Dot(Vec(x - 1, y - 1, z - 1));
		const double k1 = vb - va, k2 = vc - va, k3 = ve - va, k4 = va - vb - vc + vd, k5 = va - vc - ve + vg;
		const double k6 = va - vb - ve + vf, k7 = -va + vb + vc - vd + ve - vf - vg + vh;
		Vec dg = ga + (gb - ga)*ux + (gc - ga)*uy + (ge - ga)*uz + (ga - gb - gc + gd)*(ux*uy) + (ga - gc - ge + gg)*(uy*uz)
				+ (ga - gb - ge + gf)*(uz*ux) + (gb + gc + ge + gh - ga - gd - gf - gg)*(ux*uy*uz);
		deriv = Vec(dg.x + dux*(k1 + k4*uy + k6*uz + k7*uy*uz), dg.y + duy*(k2 + k5*uz + k4*ux + k7*uz*ux),
				dg.z + duz*(k3 + k6*ux + k5*uy + k7*ux*uy));
		return va + k1*ux + k2*uy + k3*uz + k4*ux*uy + k5*uy*uz + k6*uz*ux + k7*ux*uy*uz;
	}

	static double Noise(const Vec& p, uint32_t seed)
	{
		Vec d;
		return Noise(p, seed, d);
	}

	static Vec Rotate(const Vec& p)
	{
		return Vec(.00*p.x + .80*p.y + .60*p.z, -.80*p.x + .36*p.y - .48*p.z, -.60*p.x - .48*p.y + .64*p.z)*2.03;
	}

	static double Fbm(Vec p, uint32_t seed, int octaves, double gain)
	{
		double sum = 0, amp = 1, norm = 0;
		for(int i=0; i<octaves; i++)
		{
			sum += Noise(p, seed + (uint32_t)i*101u)*amp;
			norm += amp;
			amp *= gain;
			p = Rotate(p);
		}
		return sum/norm;
	}

	static Vec RotateT(const Vec& v)
	{
		return (Vec(0., .80, .60)*v.x + Vec(-.80, .36, -.48)*v.y + Vec(-.60, -.48, .64)*v.z)*2.03;
	}

	static Vec FbmGradient(const Vec& p0, uint32_t seed, int octaves, double gain, double scale)
	{
		Vec p = p0*scale, sum;
		double amp = 1, norm = 0;
		for(int i=0; i<octaves; i++)
		{
			Vec d;
			Noise(p, seed + (uint32_t)i*101u, d);
			for(int k=0; k<i; k++)
				d = RotateT(d);
			sum = sum + d*amp;
			norm += amp;
			amp *= gain;
			p = Rotate(p);
		}
		return sum*(scale/norm);
	}

	static double Gullies(const Vec& p, const Vec& grad, const Vec& unit, uint32_t seed, double freq)
	{
		const Vec g = grad - unit*grad.Dot(unit);
		const double gl = std::sqrt(g.Dot(g));
		if(gl < .000000001)
			return 0;
		const Vec across = Vec(g.y*unit.z - g.z*unit.y, g.z*unit.x - g.x*unit.z, g.x*unit.y - g.y*unit.x)*(1./gl);
		const Vec q = p*freq;
		const double fx = std::floor(q.x), fy = std::floor(q.y), fz = std::floor(q.z);
		double sum = 0, wsum = 0;
		for(int dz=-1; dz<=1; dz++)
			for(int dy=-1; dy<=1; dy++)
				for(int dx=-1; dx<=1; dx++)
				{
					const int32_t ix = (int32_t)fx + dx, iy = (int32_t)fy + dy, iz = (int32_t)fz + dz;
					const uint32_t h = Hash(ix, iy, iz, seed);
					const Vec c(ix + .2 + .6*(h & 255u)/255., iy + .2 + .6*((h >> 8) & 255u)/255.,
							iz + .2 + .6*((h >> 16) & 255u)/255.);
					const Vec d = q - c;
					const double r2 = d.Dot(d);
					if(r2 >= 2.25)
						continue;
					double w = 1. - r2/2.25;
					w = w*w*w;
					sum += std::cos(d.Dot(across)*6.28318530717958647692)*w;
					wsum += w;
				}
		return wsum > 0 ? sum/wsum : 0;
	}

	static double ErodedFbm(Vec p, uint32_t seed, int octaves, double gain)
	{
		double sum = 0, amp = 1, norm = 0;
		Vec slope;
		double scale = 1;
		for(int i=0; i<octaves; i++)
		{
			Vec d;
			const double n = Noise(p, seed + (uint32_t)i*101u, d);
			slope = slope + d*(amp*scale);
			sum += amp*n/(1. + .9*slope.Dot(slope));
			norm += amp;
			amp *= gain;
			scale *= 2.03;
			p = Rotate(p);
		}
		return sum/norm;
	}

	static double Ridged(Vec p, uint32_t seed, int octaves, double gain)
	{
		double sum = 0, amp = 1, norm = 0, weight = 1;
		for(int i=0; i<octaves; i++)
		{
			const double r = Noise(p, seed + (uint32_t)i*131u)*1.6;
			double n = 1. - std::sqrt(r*r + .03);
			n *= n;
			n *= weight;
			weight = n*1.4 < 1. ? (n*1.4 > 0. ? n*1.4 : 0.) : 1.;
			sum += n*amp;
			norm += amp;
			amp *= gain;
			p = Rotate(p);
		}
		return sum/norm;
	}

	static double SmoothStep(double a, double b, double x)
	{
		double t = (x - a)/(b - a);
		t = t < 0 ? 0 : t > 1 ? 1 : t;
		return t*t*(3 - 2*t);
	}

	static double Terrace(double h, double steps, double sharp)
	{
		const double s = h*steps;
		const double f = std::floor(s);
		const double t = s - f;
		return (f + SmoothStep(.5 - .5/sharp, .5 + .5/sharp, t))/steps;
	}

	static int GetStyle(double xoff, double yoff, int radius100km, double water)
	{
		const uint32_t h = Hash((int32_t)(xoff*100.), (int32_t)(yoff*100.), radius100km, 0x51ed27u);
		if(radius100km < 30)
		{
			static const int moon[4] = { STYLE_Rolling, STYLE_Ridged, STYLE_Mesa, STYLE_Canyon };
			return moon[h % 4u];
		}
		static const int weights[STYLE_Count] = { 30, 20, 12, 14, 14, 10 };
		int w[STYLE_Count];
		int total = 0;
		for(int i=0; i<STYLE_Count; i++)
		{
			w[i] = weights[i];
			if(i == STYLE_Archipelago && water < 45)
				w[i] = 2;
			if(i == STYLE_Canyon && water > 60)
				w[i] = 3;
			if(i == STYLE_Continental && water < 25)
				w[i] = 6;
			total += w[i];
		}
		int r = (int)(h % (uint32_t)total);
		for(int i=0; i<STYLE_Count; i++)
		{
			if(r < w[i])
				return i;
			r -= w[i];
		}
		return STYLE_Rolling;
	}

	static Vec Domain(const Params& prm, const Vec& unit, uint32_t& seed)
	{
		const double f = prm.frequency/3.14159265358979323846;
		seed = Hash((int32_t)(prm.xoff*100.), (int32_t)(prm.yoff*100.), 7, 0x2545f491u);
		Vec p = unit*f + Vec(prm.xoff*.0137, prm.yoff*.0137, (prm.xoff - prm.yoff)*.0091);
		const Vec warp(Fbm(p*.55 + Vec(3.1, 7.7, 1.3), seed + 11u, 3, .5), Fbm(p*.55 + Vec(9.2, 2.4, 5.8), seed + 23u, 3, .5),
				Fbm(p*.55 + Vec(4.6, 8.9, 6.1), seed + 37u, 3, .5));
		return p + warp*.55;
	}

	static double Gain(const Params& prm)
	{
		return .45 + (prm.persistence - .45)*.4;
	}

	static double Shape(const Params& prm, const Vec& p, uint32_t seed)
	{
		const double continent = Fbm(p*.32, seed + 53u, 3, .5);
		switch(prm.style)
		{
		case STYLE_Archipelago:
			return Fbm(p*1.3, seed, 5, Gain(prm)*.85)*.7 + continent*.4;
		case STYLE_Continental:
			return (SmoothStep(-.2, .3, continent)*2. - 1.)*.55 + ErodedFbm(p*1.2, seed, 6, Gain(prm))*.45;
		default:
			return ErodedFbm(p, seed, 7, Gain(prm)) + continent*.25;
		}
	}

	static Vec ShapeGradient(const Params& prm, const Vec& p, uint32_t seed)
	{
		const Vec continent = FbmGradient(p, seed + 53u, 2, .5, .32);
		switch(prm.style)
		{
		case STYLE_Archipelago:
			return FbmGradient(p, seed, 3, Gain(prm)*.85, 1.3)*.7 + continent*.4;
		case STYLE_Continental:
			return continent*.6 + FbmGradient(p, seed, 3, Gain(prm), 1.2)*.45;
		default:
			return FbmGradient(p, seed, 3, Gain(prm), 1.) + continent*.25;
		}
	}

	static double Base(const Params& prm, const Vec& unit)
	{
		uint32_t seed;
		const Vec p = Domain(prm, unit, seed);
		return Shape(prm, p, seed);
	}

	static double Relief(const Params& prm, const Vec& p, uint32_t seed, double land)
	{
		switch(prm.style)
		{
		case STYLE_Ridged:
			{
				const double ridges = Ridged(p*.9, seed + 71u, 6, Gain(prm));
				return land*land*.45 + SmoothStep(.05, .5, land)*ridges*.62;
			}
		case STYLE_Mesa:
			{
				const double t = Terrace(land*1.15, 4., 1.6);
				return (.015 + (t*.6 + land*.4)*.5)*SmoothStep(0., .05, land);
			}
		case STYLE_Canyon:
			{
				const double plateau = .04 + .2*SmoothStep(0., .5, land) + .12*land;
				const double cut = 1. - SmoothStep(0., .45, std::fabs(Fbm(p*1.2 + Vec(5.5, 1.1, 2.2), seed + 97u, 4, .5)));
				const double depth = cut*SmoothStep(.05, .25, land);
				return (.015 + (plateau - .015)*(1. - .5*depth))*SmoothStep(0., .2, land);
			}
		case STYLE_Continental:
			return land < .7 ? land*land*.6 : .294 + (land - .7)*1.1;
		case STYLE_Archipelago:
			return land*land*.35;
		default:
			return land*land*.65;
		}
	}

	static Vec RingAt(double latitude, double longitude, double scale)
	{
		return Vec(std::cos(longitude), std::sin(longitude), latitude*scale);
	}

	static double RingSampleLongitude(int i, int n)
	{
		return (-1. + (i + .5)*2./n)*2.96705972839036;
	}

	static double RingSampleLatitude(int i)
	{
		const double f = i*.61803398874989485;
		return (f - std::floor(f) - .5)*3.14159265358979323846;
	}

	static Params Make(double xoff, double yoff, double frequency, double persistence, int radius100km, int water,
			double ringScale = 0, int forcedStyle = -1)
	{
		Params p;
		p.ringScale = ringScale;
		p.xoff = xoff;
		p.yoff = yoff;
		p.frequency = frequency;
		p.persistence = persistence;
		p.style = forcedStyle >= 0 && forcedStyle < STYLE_Count ? forcedStyle : GetStyle(xoff, yoff, radius100km, water);
		const int n = 1024;
		QVector<double> v(n);
		const double golden = 3.14159265358979323846*(3. - std::sqrt(5.));
		for(int i=0; i<n; i++)
		{
			if(ringScale > 0)
			{
				v[i] = Base(p, RingAt(RingSampleLatitude(i), RingSampleLongitude(i, n), ringScale));
				continue;
			}
			const double z = 1. - (i + .5)*2./n, r = std::sqrt(1. - z*z), a = golden*i;
			v[i] = Base(p, Vec(r*std::cos(a), r*std::sin(a), z));
		}
		std::sort(v.begin(), v.end());
		int k = (int)(water/100.*n);
		k = k < 0 ? 0 : k > n - 1 ? n - 1 : k;
		p.seaShift = water > 0 ? v[k] : v[0] - .02;
		p.landTop = MAX(p.seaShift + .05, v[k + (int)((n - 1 - k)*.97)]);
		p.seaBottom = MIN(p.seaShift - .05, v[(int)(k*.03)]);
		p.vegMean = .24 - .28*(persistence - .5);
		p.vegMean = p.vegMean < .12 ? .12 : p.vegMean > .3 ? .3 : p.vegMean;
		p.zones = ringScale > 0 || radius100km >= 100 ? 4 : radius100km >= 50 ? 3 : radius100km >= 30 ? 2 : 1;
		QVector<double> m, zm[4];
		m.reserve(n);
		for(int i=0; i<n; i++)
		{
			const double z = 1. - (i + .5)*2./n;
			const double lat = ringScale > 0 ? RingSampleLatitude(i) : std::asin(z);
			const double lon = ringScale > 0 ? RingSampleLongitude(i, n) : std::remainder(golden*i, 6.28318530717958647692);
			const double alt = AltitudeFactor(p, lat, lon);
			if(alt >= 0)
			{
				const double moist = Moisture(p, lat, lon, alt);
				m.push_back(moist);
				zm[GetZone(p, lon)].push_back(moist);
			}
		}
		if(m.size() >= 33)
		{
			std::sort(m.begin(), m.end());
			for(int i=0; i<33; i++)
				p.moistureCdf[i] = m[(int)(i/32.*(m.size() - 1))];
		}
		for(int zi=0; zi<p.zones; zi++)
		{
			QVector<double>& v = zm[zi].size() >= 17 ? zm[zi] : m;
			if(v.size() < 17)
				continue;
			std::sort(v.begin(), v.end());
			for(int i=0; i<17; i++)
				p.zoneCdf[zi][i] = v[(int)(i/16.*(v.size() - 1))];
		}
		return p;
	}

	static double Moisture(const Params& prm, double latitude, double longitude, double altitudeFactor)
	{
		const double cl = std::cos(latitude);
		const Vec unit = prm.ringScale > 0 ? RingAt(latitude, longitude, prm.ringScale)
				: Vec(cl*std::cos(longitude), cl*std::sin(longitude), std::sin(latitude));
		const uint32_t seed = Hash((int32_t)(prm.yoff*100.), (int32_t)(prm.xoff*100.), 11, 0x6a09e667u);
		const Vec p = unit*(prm.frequency/3.14159265358979323846*.45) + Vec(prm.yoff*.0113, prm.xoff*.0151,
				(prm.xoff + prm.yoff)*.0071);
		const double weather = Fbm(p, seed, 5, .55);
		if(altitudeFactor < 0)
			return SmoothStep(-.35, .35, weather);
		const double band = std::cos(latitude*6.)*(.4 + .6*cl);
		const double coast = 1. - SmoothStep(0., .3, altitudeFactor);
		const double m = .42 + band*.2 + weather*1.1 + coast*.16 - SmoothStep(.6, 1.3, altitudeFactor)*.12;
		return m < 0 ? 0 : m > 1 ? 1 : m;
	}

	static int GetZone(const Params& prm, double longitude)
	{
		double l = std::fmod(longitude + 3.14159265358979323846, 6.28318530717958647692);
		if(l < 0)
			l += 6.28318530717958647692;
		return (int)(l*prm.zones/6.28318530717958647692) % prm.zones;
	}

	static double GrowthFloor(const Params& prm, double moisture, double longitude)
	{
		const double* cdf = prm.zoneCdf[GetZone(prm, longitude)];
		double u = 1;
		if(moisture <= cdf[0])
			u = 0;
		else
			for(int i=1; i<17; i++)
				if(moisture < cdf[i])
				{
					const double d = cdf[i] - cdf[i - 1];
					u = (i - 1 + (d > .000000000001 ? (moisture - cdf[i - 1])/d : 0.))/16.;
					break;
				}
		return .27*SmoothStep(.45, .55, u) + .14*SmoothStep(.68, .78, u);
	}

	static double VegetationFactor(const Params& prm, double moisture)
	{
		const double veg = prm.vegMean*2.3*std::pow(VegetationRank(prm, moisture), 1.3);
		return veg > .03 ? veg : .03;
	}

	static double VegetationRank(const Params& prm, double moisture)
	{
		double u = 1;
		if(moisture <= prm.moistureCdf[0])
			u = 0;
		else
			for(int i=1; i<33; i++)
				if(moisture < prm.moistureCdf[i])
				{
					const double d = prm.moistureCdf[i] - prm.moistureCdf[i - 1];
					u = (i - 1 + (d > .000000000001 ? (moisture - prm.moistureCdf[i - 1])/d : 0.))/32.;
					break;
				}
		return u;
	}

	static double AltitudeFactor(const Params& prm, double latitude, double longitude)
	{
		if(prm.ringScale > 0)
			return AltitudeAt(prm, RingAt(latitude, longitude, prm.ringScale), Vec(std::cos(longitude), std::sin(longitude), 0.));
		const double cl = std::cos(latitude);
		const Vec unit(cl*std::cos(longitude), cl*std::sin(longitude), std::sin(latitude));
		return AltitudeAt(prm, unit, unit);
	}

	static double AltitudeAt(const Params& prm, const Vec& at, const Vec& unit)
	{
		uint32_t seed;
		const Vec p = Domain(prm, at, seed);
		const double h = Shape(prm, p, seed) - prm.seaShift;
		if(h > 0)
		{
			const double span = prm.landTop - prm.seaShift;
			double land = h/(span > .000001 ? span : .000001);
			if(land > 1)
				land = 1 + (land - 1)/land;
			if(!prm.detail)
				return Relief(prm, p, seed, land);
			Vec grad = ShapeGradient(prm, p, seed);
			const Vec tangent = grad - unit*grad.Dot(unit);
			const double slope = std::sqrt(tangent.Dot(tangent));
			const double steep = SmoothStep(.1, .7, slope);
			grad = grad + Vec(Noise(p*9., seed + 401u), Noise(p*9., seed + 409u), Noise(p*9., seed + 419u))*(slope*1.2);
			const double gullies = Gullies(p, grad, unit, seed + 211u, 11.) + .5*Gullies(p, grad, unit, seed + 223u, 23.3);
			land += .06*gullies*steep*SmoothStep(0., .12, land);
			if(land < 0)
				land = 0;
			const double relief = Relief(prm, p, seed, land);
			const double micro = Fbm(p*64. + Vec(1.7, 9.2, 4.4), seed + 307u, 3, .5);
			return relief + micro*(.003 + .005*SmoothStep(.05, .6, land))*SmoothStep(0., .03, relief);
		}
		const double span = prm.seaShift - prm.seaBottom;
		double a = h/(span > .000001 ? span : .000001);
		if(a < -1)
			a = -1 + (a + 1)/-a;
		double e = 2 + a;
		if(e < 1)
			e = 1;
		return -std::pow(-a, e);
	}
};

class AuTerrainGenCache
{
	struct Entry
	{
		double							xoff;
		double							yoff;
		double							frequency;
		double							persistence;
		int								radius100km;
		int								water;
		double							ringScale;
		int								style;
		AuTerrainGen::Params			params;
	};

public:
	AuTerrainGenCache() {}
	AuTerrainGenCache(const AuTerrainGenCache&) {}
	AuTerrainGenCache& operator=(const AuTerrainGenCache&) { return *this; }
	~AuTerrainGenCache()
	{
		qDeleteAll(m_Retired);
		delete m_Current.loadAcquire();
	}

	const AuTerrainGen::Params& Get(double xoff, double yoff, double frequency, double persistence, int radius100km, int water,
			double ringScale = 0, int style = -1)
	{
		const Entry* e = m_Current.loadAcquire();
		if(e && e->xoff == xoff && e->yoff == yoff && e->frequency == frequency && e->persistence == persistence
				&& e->radius100km == radius100km && e->water == water && e->ringScale == ringScale && e->style == style)
			return e->params;
		QMutexLocker lock(&m_Mutex);
		e = m_Current.loadAcquire();
		if(e && e->xoff == xoff && e->yoff == yoff && e->frequency == frequency && e->persistence == persistence
				&& e->radius100km == radius100km && e->water == water && e->ringScale == ringScale && e->style == style)
			return e->params;
		Entry* nu = new Entry;
		nu->xoff = xoff;
		nu->yoff = yoff;
		nu->frequency = frequency;
		nu->persistence = persistence;
		nu->radius100km = radius100km;
		nu->water = water;
		nu->ringScale = ringScale;
		nu->style = style;
		nu->params = AuTerrainGen::Make(xoff, yoff, frequency, persistence, radius100km, water, ringScale, style);
		if(e)
			m_Retired.append(e);
		m_Current.storeRelease(nu);
		return nu->params;
	}

private:
	QAtomicPointer<const Entry>			m_Current;
	QMutex								m_Mutex;
	QList<const Entry*>					m_Retired;
};

#endif
