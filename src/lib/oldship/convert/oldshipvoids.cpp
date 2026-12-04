// Copyright (c) 2026 OpenShores

#include "oldshipconverter.h"

#include <cmath>

namespace OldShip
{

void Converter::BuildRoomVoids()
{
	for(int r = 0; r < m_Rooms.size(); r++)
	{
		const RoomData& rd = m_Rooms[r];
		ConvertInfo::RoomInfo ri;
		ri.room = r;
		ri.name = rd.name;
		ri.deck = rd.deck;
		ri.type = rd.type;
		ri.walkable = !rd.inner.isEmpty();
		ri.openBelow = rd.openBelow;
		ri.center = At(rd.center, rd.floorZ + VoidFloor);
		if(ri.walkable)
		{
			double bottom = rd.floorZ + VoidFloor;
			if(rd.openBelow)
			{
				bottom = rd.floorZ - DeckHeight + VoidCeiling - 0.5;
				ri.center = At(rd.center, rd.floorZ - DeckHeight + VoidFloor);
			}
			QVector<AuPoint> low, high;
			for(int k = 0; k < rd.inner.size(); k++)
			{
				low.append(At(rd.inner[k], bottom));
				high.append(At(rd.inner[k], rd.floorZ + VoidCeiling));
			}
			AuScFaceList faces;
			AddPrism(faces, low, high);
			quint16 id = AddRoomVoid(faces, r, 0, QString("room void of %1").arg(rd.name));
			if(id)
				ri.voids.append(id);
			if(!rd.openBelow)
			{
				double x0 = 1e30, x1 = -1e30, y0 = 1e30, y1 = -1e30;
				for(int k = 0; k < rd.inner.size(); k++)
				{
					x0 = MIN(x0, rd.inner[k].x); x1 = MAX(rd.inner[k].x, x1);
					y0 = MIN(y0, rd.inner[k].y); y1 = MAX(rd.inner[k].y, y1);
				}
				double step = GridUnit / 4;
				for(double x = rd.inner[0].x + step * floor((x0 - rd.inner[0].x) / step); x <= x1; x += step)
					for(double y = rd.inner[0].y + step * floor((y0 - rd.inner[0].y) / step); y <= y1; y += step)
						if(Contains(rd.inner, P2(x + OffGrid, y + 0.0071)))
							ri.floorProbes.append(At(x + OffGrid, y + 0.0071, rd.floorZ + VoidFloor));
			}
		}
		m_Info.rooms.append(ri);
	}
}

void Converter::BuildWallProbes()
{
	for(int r = 0; r < m_Rooms.size(); r++)
	{
		const RoomData& rd = m_Rooms[r];
		if(rd.inner.isEmpty())
			continue;
		for(int k = 0; k < rd.poly.size(); k++)
		{
			const P2& a = rd.poly[k];
			const P2& b = rd.poly[(k + 1) % rd.poly.size()];
			double length = (b - a).Length();
			const P2 u = (b - a).Unit();
			for(double s = 0.0; s <= length; s += 0.7)
			{
				const P2 p = a + u * s;
				bool open = false;
				for(int o = 0; o < m_OpenSpans.size() && !open; o++)
				{
					const Span& sp = m_OpenSpans[o];
					open = sp.deck == rd.deck && fabs((p - sp.mid).Dot(sp.u)) <= sp.half + 0.05
							&& fabs((p - sp.mid).Cross(sp.u)) < 0.3;
				}
				if(open)
					continue;
				m_Info.wallProbes.append(At(p, rd.floorZ + 1.0));
				m_Info.wallProbes.append(At(p, rd.floorZ + 5.0));
			}
		}
	}
}

}
