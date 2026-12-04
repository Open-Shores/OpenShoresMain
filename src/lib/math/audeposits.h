// Copyright (c) 2026 OpenShores

#ifndef AUDEPOSITS_H
#define AUDEPOSITS_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

class AuDeposits
{
public:
	enum MINERAL
	{
		MIN_Ore,
		MIN_Minerals,
		MIN_Coal,
		MIN_CrudeOil,
		MIN_GoldOre,
		MIN_Gems,
		MIN_Crystals,
		MIN_Radioactives,
		MIN_Count,
		MIN_Starters = 3,
		MIN_None = -1
	};

	struct Site
	{
		double							altFactor;
		double							slope;
		double							wet;
		double							snow;
		double							altRank;
		double							slopeRank;
		double							province[MIN_Count];
		bool							land;
	};

	struct Ranks
	{
		double							alt[33];
		double							slope[33];
	};

	struct Cell
	{
		int								j;
		int								i;
		int								mineral;
	};

	struct Grid
	{
		double							radius;
		double							cell;
		double							dLat;
		int								rows;

		Grid(double globeRadius) : radius(globeRadius), cell(1000.)
		{
			rows = MAX((int)(Pi()*radius/cell), 8);
			dLat = Pi()/rows;
		}

		int Cols(int j) const
		{
			return MAX((int)(2*Pi()*radius*std::cos(-Pi()/2 + (j + .5)*dLat)/cell), 1);
		}

		int SuperRows() const
		{
			return (rows + 3)/4;
		}

		int SuperCols(int sj) const
		{
			const double lat = MIN(Pi()/2, -Pi()/2 + (4*sj + 2)*dLat);
			return MAX((int)(2*Pi()*radius*std::cos(lat)/(4*cell)), 1);
		}

		int Super(int j, int i) const
		{
			const int m = SuperCols(j/4);
			return MIN((int)((i + .5)/Cols(j)*m), m - 1);
		}

		void Shape(uint32_t seed, int j, int i, double& lon, double& lat, double& r0, double& p1, double& p2) const
		{
			lat = -Pi()/2 + (j + .5 + (Rand(seed, j, i, 1) - .5)*.6)*dLat;
			lon = (i + .5 + (Rand(seed, j, i, 2) - .5)*.6)*2*Pi()/Cols(j);
			if(lon > Pi())
				lon -= 2*Pi();
			r0 = cell*(.28 + .17*Rand(seed, j, i, 3));
			p1 = Rand(seed, j, i, 4)*2*Pi();
			p2 = Rand(seed, j, i, 5)*2*Pi();
		}
	};

	static double Pi()
	{
		return 3.14159265358979323846;
	}

	static uint32_t Hash(uint32_t seed, int j, int i, uint32_t salt)
	{
		uint32_t h = seed*0x9E3779B1u ^ (uint32_t)j*0x85EBCA77u ^ (uint32_t)i*0xC2B2AE3Du ^ salt*0x27D4EB2Fu;
		h ^= h >> 15;
		h *= 0x2C1B3C6Du;
		h ^= h >> 12;
		h *= 0x297A2D39u;
		h ^= h >> 15;
		return h;
	}

	static double Rand(uint32_t seed, int j, int i, uint32_t salt)
	{
		return (Hash(seed, j, i, salt) >> 8)*(1./16777216.);
	}

	static double Ramp(double a, double b, double x)
	{
		const double t = MAX(MIN((x - a)/(b - a), 1.), 0.);
		return t*t*(3 - 2*t);
	}

	static void Affinity(const Site& s, double a[MIN_Count])
	{
		for(int k=0; k<MIN_Count; k++)
			a[k] = 0;
		if(!s.land)
		{
			a[MIN_CrudeOil] = .8*(1 - Ramp(.03, .12, -s.altFactor))*s.province[MIN_CrudeOil];
			return;
		}
		const double hr = s.altRank, sr = s.slopeRank;
		const double hill = Ramp(.55, .85, hr);
		const double mount = Ramp(.85, .97, hr);
		const double low = 1 - Ramp(.3, .6, hr);
		const double steep = Ramp(.5, .85, sr);
		const double flat = 1 - Ramp(.3, .7, sr);
		const double dry = 1 - Ramp(.2, .45, s.wet);
		const double wet = Ramp(.55, .85, s.wet);
		const double coast = 1 - Ramp(.05, .2, hr);
		a[MIN_Ore] = .1 + .45*hill + .35*steep;
		a[MIN_Minerals] = .1 + low*flat*(.4 + .6*dry);
		a[MIN_Coal] = .05 + low*wet*(.5 + .5*flat);
		a[MIN_CrudeOil] = low*(.3 + .7*MAX(dry, coast))*(.5 + .5*flat);
		a[MIN_GoldOre] = Ramp(.4, .6, hr)*(1 - Ramp(.85, .95, hr))*(.4 + .6*steep)*(.5 + .5*wet);
		a[MIN_Gems] = mount*(.5 + .5*steep);
		a[MIN_Crystals] = MAX(Ramp(.05, .3, s.snow)*(1 - .5*Ramp(.8, 1., s.snow)), Ramp(.9, .99, hr))*(.5 + .5*steep);
		a[MIN_Radioactives] = dry*Ramp(.45, .75, hr)*(.4 + .6*flat);
		for(int k=0; k<MIN_Count; k++)
			a[k] = MAX(MIN(a[k], 1.), 0.)*s.province[k];
	}

	static double Lattice(uint32_t seed, uint32_t salt, int x, int y, int z)
	{
		return Rand(seed ^ ((uint32_t)z*0x165667B1u), x, y, salt);
	}

	static double ValueNoise(uint32_t seed, uint32_t salt, double x, double y, double z)
	{
		const int ix = (int)std::floor(x), iy = (int)std::floor(y), iz = (int)std::floor(z);
		const double fx = Ramp(0, 1, x - ix), fy = Ramp(0, 1, y - iy), fz = Ramp(0, 1, z - iz);
		double c[2][2];
		for(int dz=0; dz<2; dz++)
			for(int dy=0; dy<2; dy++)
				c[dz][dy] = Lattice(seed, salt, ix, iy + dy, iz + dz)*(1 - fx) + Lattice(seed, salt, ix + 1, iy + dy, iz + dz)*fx;
		return (c[0][0]*(1 - fy) + c[0][1]*fy)*(1 - fz) + (c[1][0]*(1 - fy) + c[1][1]*fy)*fz;
	}

	static double Province(uint32_t seed, int mineral, double radius, double lon, double lat)
	{
		static const double share[MIN_Count] = { 1, 1, 1, .3, .4, .45, .5, .3 };
		if(share[mineral] >= 1)
			return 1;
		const double f = MAX(radius/1312000., 3.);
		const double cl = std::cos(lat);
		const double x = cl*std::cos(lon)*f, y = cl*std::sin(lon)*f, z = std::sin(lat)*f;
		const uint32_t salt = 100 + mineral;
		const double n = .65*ValueNoise(seed, salt, x, y, z) + .35*ValueNoise(seed, salt + 50, x*2.3 + 7.1, y*2.3 + 3.3, z*2.3 + 5.7);
		const double t = .5 + (.5 - share[mineral])*.42;
		return Ramp(t - .03, t + .03, n);
	}

	static void Finish(const Ranks& r, uint32_t seed, double radius, double lon, double lat, Site& s)
	{
		Rank(r, s);
		for(int k=0; k<MIN_Count; k++)
			s.province[k] = Province(seed, k, radius, lon, lat);
	}

	static double Rank(const double cdf[33], double x)
	{
		if(x <= cdf[0])
			return 0;
		for(int i=1; i<33; i++)
			if(x < cdf[i])
			{
				const double d = cdf[i] - cdf[i - 1];
				return (i - 1 + (d > .000000000001 ? (x - cdf[i - 1])/d : 0.))/32.;
			}
		return 1;
	}

	template<class W>
	static void MakeRanks(const W& w, Ranks& r)
	{
		std::vector<double> alt, slope;
		const int n = 2048;
		const double golden = Pi()*(3 - std::sqrt(5.));
		for(int i=0; i<n; i++)
		{
			const double lat = std::asin(1. - (i + .5)*2./n), lon = std::remainder(golden*i, 2*Pi());
			const Site s = w.RawGeology(lon, lat);
			if(!s.land)
				continue;
			alt.push_back(s.altFactor);
			slope.push_back(s.slope);
		}
		if(alt.size() < 33)
		{
			for(int i=0; i<33; i++)
			{
				r.alt[i] = i/32.;
				r.slope[i] = i/64.;
			}
			return;
		}
		std::sort(alt.begin(), alt.end());
		std::sort(slope.begin(), slope.end());
		for(int i=0; i<33; i++)
		{
			r.alt[i] = alt[(size_t)(i/32.*(alt.size() - 1))];
			r.slope[i] = slope[(size_t)(i/32.*(slope.size() - 1))];
		}
	}

	static void Rank(const Ranks& r, Site& s)
	{
		s.altRank = Rank(r.alt, s.altFactor);
		s.slopeRank = Rank(r.slope, s.slope);
	}

	static double Rate(const double abundance[MIN_Count], double allRocks)
	{
		double sum = 0;
		for(int k=0; k<MIN_Count; k++)
			sum += abundance[k];
		if(allRocks <= 0)
			return 0;
		return MAX(MIN(sum/allRocks*2.5, .9), .03);
	}

	static int Pick(const double abundance[MIN_Count], const double a[MIN_Count], double u)
	{
		double total = 0;
		for(int k=0; k<MIN_Count; k++)
			total += abundance[k]*a[k]*a[k];
		if(total <= 0)
			return MIN_None;
		u *= total;
		for(int k=0; k<MIN_Count; k++)
		{
			u -= abundance[k]*a[k]*a[k];
			if(u < 0)
				return k;
		}
		for(int k=MIN_Count - 1; k>=0; k--)
			if(abundance[k]*a[k] > 0)
				return k;
		return MIN_None;
	}

	template<class W>
	static void Forced(const W& w, const Grid& g, int zones, std::vector<Cell>& out)
	{
		const uint32_t seed = w.Seed();
		for(int z=0; z<zones; z++)
		{
			double ab[MIN_Count];
			w.Abundance(z, ab);
			struct Sample
			{
				int						j;
				int						i;
				double					a[MIN_Count];
			};
			std::vector<Sample> samples;
			for(int n=0; n<256; n++)
			{
				const double lon = -Pi() + (z + Rand(seed, z, n, 30))*2*Pi()/zones;
				const double lat = std::asin((Rand(seed, z, n, 31)*2 - 1)*.95);
				Site s = w.Geology(lon, lat);
				if(!s.land)
					continue;
				for(int k=0; k<MIN_Count; k++)
					s.province[k] = 1;
				Sample sm;
				sm.j = MAX(MIN((int)std::floor((lat + Pi()/2)/g.dLat), g.rows - 1), 0);
				const int cols = g.Cols(sm.j);
				const double ulon = lon < 0 ? lon + 2*Pi() : lon;
				sm.i = MIN((int)(ulon/(2*Pi())*cols), cols - 1);
				Affinity(s, sm.a);
				if(w.Zone(lon) == z)
					samples.push_back(sm);
			}
			for(int k=MIN_Starters; k<MIN_Count; k++)
			{
				if(ab[k] <= 0)
					continue;
				int best = -1;
				for(size_t n=0; n<samples.size(); n++)
				{
					bool used = false;
					for(size_t c=0; c<out.size(); c++)
						used = used || (out[c].j == samples[n].j && out[c].i == samples[n].i);
					if(!used && (best < 0 || samples[n].a[k] > samples[best].a[k]))
						best = (int)n;
				}
				if(best < 0)
					continue;
				Cell c;
				c.j = samples[best].j;
				c.i = samples[best].i;
				c.mineral = k;
				out.push_back(c);
			}
		}
	}

	template<class W>
	static void Plan(const W& w, const Grid& g, int sj, int si, std::vector<Cell>& out)
	{
		struct Member
		{
			Cell						c;
			double						lon;
			double						lat;
			bool						land;
			int							zone;
			double						a[MIN_Count];
		};
		const uint32_t seed = w.Seed();
		const int m = g.SuperCols(sj);
		std::vector<Member> members;
		for(int j=4*sj; j<MIN(g.rows, 4*sj + 4); j++)
		{
			const int n = g.Cols(j);
			const int lo = MAX((int)std::floor((double)si/m*n) - 1, 0);
			const int hi = MIN((int)std::ceil((double)(si + 1)/m*n) + 1, n - 1);
			for(int i=lo; i<=hi; i++)
			{
				if(g.Super(j, i) != si)
					continue;
				double lon, lat, r0, p1, p2;
				g.Shape(seed, j, i, lon, lat, r0, p1, p2);
				const Site s = w.Geology(lon, lat);
				Member mb;
				mb.c.j = j;
				mb.c.i = i;
				mb.lon = lon;
				mb.lat = lat;
				mb.c.mineral = MIN_None;
				const std::vector<Cell>& forced = w.ForcedCells();
				for(size_t c=0; c<forced.size(); c++)
					if(forced[c].j == j && forced[c].i == i)
						mb.c.mineral = forced[c].mineral;
				if(mb.c.mineral == MIN_None)
					mb.c.mineral = w.AnchorMineral(g, j, i);
				mb.land = s.land;
				mb.zone = w.Zone(lon);
				Affinity(s, mb.a);
				members.push_back(mb);
			}
		}

		double clon = (si + .5)/m*2*Pi();
		if(clon > Pi())
			clon -= 2*Pi();
		const int czone = w.Zone(clon);
		double ab[MIN_Count];
		w.Abundance(czone, ab);
		for(int k=0; k<MIN_Starters; k++)
		{
			if(ab[k] <= 0)
				continue;
			int best = -1;
			double bestScore = -1;
			for(size_t b=0; b<members.size(); b++)
			{
				const Member& mb = members[b];
				if(mb.c.mineral != MIN_None || !mb.land || mb.zone != czone)
					continue;
				const double score = mb.a[k] + .001*Rand(seed, mb.c.j, mb.c.i, 10 + k);
				if(score > bestScore)
				{
					bestScore = score;
					best = (int)b;
				}
			}
			if(best >= 0)
				members[best].c.mineral = k;
		}

		for(size_t b=0; b<members.size(); b++)
		{
			Member& mb = members[b];
			if(mb.c.mineral == MIN_None)
			{
				double dens = 0;
				const int k = w.MapMineral(mb.lon, mb.lat, dens);
				if(k != MIN_None && Rand(seed, mb.c.j, mb.c.i, 20) < dens*Clump(seed, g.radius, mb.lon, mb.lat,
						w.ClumpContrast(mb.lon, mb.lat)))
					mb.c.mineral = k;
			}
			if(mb.c.mineral != MIN_None)
				out.push_back(mb.c);
		}
	}

	static int Hits(const Grid& g, uint32_t seed, double lon, double lat, Cell hits[9])
	{
		double ratio[9];
		int count = 0;
		double ulon = std::fmod(lon, 2*Pi());
		if(ulon < 0)
			ulon += 2*Pi();
		const int j0 = MAX(MIN((int)std::floor((lat + Pi()/2)/g.dLat), g.rows - 1), 0);
		const double cl = MAX(std::cos(lat), .01);
		for(int j=j0 - 1; j<=j0 + 1; j++)
		{
			if(j < 0 || j >= g.rows)
				continue;
			const int n = g.Cols(j);
			const int i0 = (int)std::floor(ulon/(2*Pi())*n);
			for(int di=-1; di<=1; di++)
			{
				if(n < 3 && di != 0)
					continue;
				const int i = ((i0 + di)%n + n)%n;
				double clon, clat, r0, p1, p2;
				g.Shape(seed, j, i, clon, clat, r0, p1, p2);
				const double dy = (lat - clat)*g.radius;
				const double dx = std::remainder(lon - clon, 2*Pi())*cl*g.radius;
				const double d = std::sqrt(dx*dx + dy*dy);
				if(d > r0*1.34)
					continue;
				const double t = std::atan2(dy, dx);
				const double r = r0*(1 + .22*std::sin(2*t + p1) + .12*std::sin(3*t + p2));
				if(d >= r)
					continue;
				int at = count++;
				while(at > 0 && ratio[at - 1] > d/r)
				{
					ratio[at] = ratio[at - 1];
					hits[at] = hits[at - 1];
					at--;
				}
				ratio[at] = d/r;
				hits[at].j = j;
				hits[at].i = i;
				hits[at].mineral = MIN_None;
			}
		}
		return count;
	}

	static double Clump(uint32_t seed, double radius, double lon, double lat, double contrast)
	{
		const double f = radius/6000.;
		const double cl = std::cos(lat);
		const double n = ValueNoise(seed, 77, cl*std::cos(lon)*f, cl*std::sin(lon)*f, std::sin(lat)*f);
		return 1 + contrast*(2*n - 1)*.9;
	}

	template<class W>
	static int Likely(const W& w, double lon, double lat)
	{
		double a[MIN_Count], ab[MIN_Count];
		Affinity(w.Geology(lon, lat), a);
		w.Abundance(w.Zone(lon), ab);
		int best = MIN_None;
		double bestScore = 0;
		for(int k=0; k<MIN_Count; k++)
		{
			if(ab[k] <= 0 || a[k] < (k < MIN_Starters ? .75 : .45))
				continue;
			const double score = a[k]*a[k]*std::sqrt(ab[k])*(k < MIN_Starters ? .6 : 1.);
			if(score > bestScore)
			{
				bestScore = score;
				best = k;
			}
		}
		return best;
	}
};

#endif
