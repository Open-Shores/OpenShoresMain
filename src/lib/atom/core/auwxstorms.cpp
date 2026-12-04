// Copyright (c) 2026 OpenShores

#include "auwxstorms.h"
#include <QElapsedTimer>
#include <algorithm>
#include <math.h>

namespace
{
const float STORM_PI = 3.14159265f;

float Clamp01(float v)
{
	return v < 0.f ? 0.f : v > 1.f ? 1.f : v;
}

float Smooth01(float v)
{
	v = Clamp01(v);
	return v*v*(3.f - 2.f*v);
}

float SmoothEdge(float a, float b, float x)
{
	return Smooth01((x - a)/(b - a));
}

struct Region
{
	double								sx;
	double								sy;
	double								sz;
	double								weight;
	double								sum;
	int									kind;
};

bool LargerRegion(const Region& a, const Region& b)
{
	return a.sum > b.sum;
}

bool LowerCell(const AuWxStorms::Cell& a, const AuWxStorms::Cell& b)
{
	return a.lat < b.lat;
}
}

qint64 AuWxStorms::SteadyMSecs(qint64 coordinatedMSecs)
{
	static QElapsedTimer s_Timer;
	static double s_Steady = 0;
	if(!s_Timer.isValid())
	{
		s_Timer.start();
		s_Steady = (double)coordinatedMSecs;
		return coordinatedMSecs;
	}
	double elapsed = (double)s_Timer.nsecsElapsed()/1000000.;
	s_Timer.restart();
	s_Steady += elapsed;
	double error = (double)coordinatedMSecs - s_Steady;
	if(fabs(error) > 5000.)
		s_Steady = (double)coordinatedMSecs;
	else
	{
		double step = error*elapsed*.00025;
		double most = elapsed*.02;
		step = step > most ? most : step < -most ? -most : step;
		s_Steady += step;
	}
	return (qint64)s_Steady;
}

AuWxStorms::AuWxStorms(quint32 worldId)
{
	for(int i=0; i<3; i++)
		m_SlotIndex[i] = -1;
	m_WorkSlot = -1;
	m_WorkRow = 0;
	m_Arrival = 0.f;
	m_Phase = (worldId & 255)/255.f;
}

qint64 AuWxStorms::WantedSlot(double slotPos)
{
	qint64 shown = (qint64)floor(slotPos) - 1;
	while(m_SlotIndex[0] != shown && m_SlotIndex[1] >= 0 && m_SlotIndex[1] <= shown)
	{
		m_Slot[0].swap(m_Slot[1]);
		m_Slot[1].swap(m_Slot[2]);
		m_SlotIndex[0] = m_SlotIndex[1];
		m_SlotIndex[1] = m_SlotIndex[2];
		m_SlotIndex[2] = -1;
	}
	for(int i=0; i<3; i++)
		if(m_SlotIndex[i] != shown + i)
			return shown + i;
	return -1;
}

void AuWxStorms::BeginWork(qint64 slot)
{
	m_WorkSlot = slot;
	m_WorkRow = 0;
	m_Work.assign(GridW*GridH, 0.f);
	m_WorkKind.assign(GridW*GridH, 0);
}

void AuWxStorms::RowDone()
{
	m_WorkRow++;
	if(m_WorkRow < GridH)
		return;
	std::vector<Cell> result;
	Finish(result);
	int which = 2;
	if(m_SlotIndex[0] < 0 || m_WorkSlot == m_SlotIndex[0] || m_WorkSlot < m_SlotIndex[0])
		which = 0;
	else if(m_WorkSlot == m_SlotIndex[0] + 1)
		which = 1;
	m_Slot[which].swap(result);
	m_SlotIndex[which] = m_WorkSlot;
	m_WorkSlot = -1;
}

void AuWxStorms::Finish(std::vector<Cell>& out)
{
	int W = GridW, H = GridH;
	double pi = 3.14159265358979323846;
	std::vector<int> label(W*H, -1);
	std::vector<Region> regions;
	std::vector<int> stack;
	for(int i=0; i<W*H; i++)
	{
		if(m_Work[i] <= 0 || label[i] >= 0)
			continue;
		Region r = { 0, 0, 0, 0, 0, m_WorkKind[i] };
		int rid = (int)regions.size();
		stack.push_back(i);
		label[i] = rid;
		while(!stack.empty())
		{
			int c = stack.back();
			stack.pop_back();
			int cy = c/W, cx = c%W;
			double lat = (cy + .5)/H*pi - pi/2, lon = (cx + .5)/W*pi*2 - pi;
			double cl = cos(lat);
			double wg = cl*m_Work[c];
			r.sx += cl*cos(lon)*wg;
			r.sy += cl*sin(lon)*wg;
			r.sz += sin(lat)*wg;
			r.weight += wg;
			r.sum += cl;
			const int nb[4][2] = { { (cx + 1)%W, cy }, { (cx + W - 1)%W, cy }, { cx, cy - 1 }, { cx, cy + 1 } };
			for(int k=0; k<4; k++)
			{
				if(nb[k][1] < 0 || nb[k][1] >= H)
					continue;
				int n = nb[k][1]*W + nb[k][0];
				if(m_Work[n] > 0 && label[n] < 0)
				{
					label[n] = rid;
					stack.push_back(n);
				}
			}
		}
		regions.push_back(r);
	}
	std::sort(regions.begin(), regions.end(), LargerRegion);
	out.clear();
	for(size_t i=0; i<regions.size() && (int)out.size()<MaxCells/2; i++)
	{
		const Region& r = regions[i];
		if(r.sum < 5.)
			break;
		double len = sqrt(r.sx*r.sx + r.sy*r.sy + r.sz*r.sz);
		Cell s;
		s.lat = (float)asin(r.sz/len);
		s.lon = (float)atan2(r.sy, r.sx);
		s.radius = (float)sqrt(r.sum/pi)*(float)(2.*pi/W)*1.55f;
		s.radius = s.radius < .14f ? .14f : s.radius > .55f ? .55f : s.radius;
		s.intensity = (float)(r.weight/r.sum);
		s.strength = Smooth01((float)((r.sum - 5.)/9.))*Smooth01((fabsf(s.lat) - .04f)/.14f);
		s.swirl = s.lat >= 0.f ? 1.f : -1.f;
		s.kind = r.kind;
		out.push_back(s);
	}
}

void AuWxStorms::Clear()
{
	QMutexLocker lock(&m_CellsLock);
	m_Cells.clear();
	m_Arrival = 0.f;
}

void AuWxStorms::Blend(double slotPos)
{
	qint64 a = (qint64)floor(slotPos) - 1;
	if(m_SlotIndex[0] != a || m_SlotIndex[1] != a + 1)
		return;
	if(m_Arrival < 1.f)
		m_Arrival += .01f;
	float f = (float)(slotPos - 1. - a);
	std::vector<Cell> cells;
	std::vector<char> used(m_Slot[1].size(), 0);
	for(size_t i=0; i<m_Slot[0].size(); i++)
	{
		const Cell& p = m_Slot[0][i];
		int best = -1;
		float bestD = .35f;
		for(size_t k=0; k<m_Slot[1].size(); k++)
		{
			if(used[k])
				continue;
			const Cell& q = m_Slot[1][k];
			float c = sinf(p.lat)*sinf(q.lat) + cosf(p.lat)*cosf(q.lat)*cosf(p.lon - q.lon);
			c = c < -1.f ? -1.f : c > 1.f ? 1.f : c;
			float d = acosf(c);
			if(d < bestD)
			{
				bestD = d;
				best = (int)k;
			}
		}
		Cell s = p;
		if(best >= 0)
		{
			used[best] = 1;
			const Cell& q = m_Slot[1][best];
			float dlon = q.lon - p.lon;
			if(dlon > STORM_PI)
				dlon -= STORM_PI*2;
			if(dlon < -STORM_PI)
				dlon += STORM_PI*2;
			s.lon = p.lon + dlon*f;
			s.lat = p.lat + (q.lat - p.lat)*f;
			s.radius = p.radius + (q.radius - p.radius)*f;
			s.intensity = p.intensity + (q.intensity - p.intensity)*f;
			s.strength = p.strength + (q.strength - p.strength)*f;
		}
		else
			s.strength = p.strength*(1.f - f);
		cells.push_back(s);
	}
	for(size_t k=0; k<m_Slot[1].size(); k++)
		if(!used[k])
		{
			Cell s = m_Slot[1][k];
			s.strength *= f;
			cells.push_back(s);
		}
	std::sort(cells.begin(), cells.end(), LowerCell);
	if((int)cells.size() > MaxCells)
		cells.resize(MaxCells);
	for(size_t i=0; i<cells.size(); i++)
		cells[i].strength *= m_Arrival;
	QMutexLocker lock(&m_CellsLock);
	m_Cells.swap(cells);
}

bool AuWxStorms::Warp(float& lon, float& lat, float& arm) const
{
	QMutexLocker lock(&m_CellsLock);
	arm = 1.f;
	if(m_Cells.empty())
		return false;
	float cl = cosf(lat);
	const float p[3] = { cl*cosf(lon), cl*sinf(lon), sinf(lat) };
	float q[3] = { p[0], p[1], p[2] };
	for(size_t i=0; i<m_Cells.size(); i++)
	{
		const Cell& s = m_Cells[i];
		if(s.strength <= .01f)
			continue;
		float ccl = cosf(s.lat);
		const float c[3] = { ccl*cosf(s.lon), ccl*sinf(s.lon), sinf(s.lat) };
		float d = c[0]*p[0] + c[1]*p[1] + c[2]*p[2];
		d = d < -1.f ? -1.f : d > 1.f ? 1.f : d;
		float u = acosf(d)/s.radius;
		if(u >= 1.f)
			continue;
		float ramp = (1.f - u)*(1.f - u);
		float ang = s.swirl*s.strength*ramp*2.4f;
		float ca = cosf(ang), sa = sinf(ang);
		const float k[3] = { c[1]*q[2] - c[2]*q[1], c[2]*q[0] - c[0]*q[2], c[0]*q[1] - c[1]*q[0] };
		float kd = c[0]*q[0] + c[1]*q[1] + c[2]*q[2];
		for(int j=0; j<3; j++)
			q[j] = q[j]*ca + k[j]*sa + c[j]*kd*(1.f - ca);
		float e[3] = { -c[1], c[0], 0.f };
		float el = sqrtf(e[0]*e[0] + e[1]*e[1]);
		if(el <= 0.f)
		{
			e[0] = 1.f;
			el = 1.f;
		}
		e[0] /= el;
		e[1] /= el;
		const float n[3] = { c[1]*e[2] - c[2]*e[1], c[2]*e[0] - c[0]*e[2], c[0]*e[1] - c[1]*e[0] };
		float th = atan2f(p[0]*n[0] + p[1]*n[1] + p[2]*n[2], p[0]*e[0] + p[1]*e[1] + p[2]*e[2]);
		float spiral = .5f + .5f*cosf(2.f*(th - s.swirl*2.1f*logf(u + .04f)) + m_Phase*6.2832f);
		float eye = SmoothEdge(.035f, .10f, u);
		float mask = SmoothEdge(0.f, .25f, u)*(1.f - SmoothEdge(.55f, 1.f, u));
		float inner = (.08f + .92f*spiral)*eye;
		float amount = mask > 1.f - eye ? mask : 1.f - eye;
		arm *= 1.f + (inner - 1.f)*s.strength*amount;
	}
	lat = asinf(q[2] < -1.f ? -1.f : q[2] > 1.f ? 1.f : q[2]);
	lon = atan2f(q[1], q[0]);
	return true;
}
