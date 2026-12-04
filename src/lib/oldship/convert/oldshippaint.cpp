// Copyright (c) 2026 OpenShores

#include "oldshipconverter.h"

#include "auscface.h"
#include <QColor>
#include <cmath>

namespace OldShip
{

static AuScLookColor LookColor(const PaintColor& color, int themeBase)
{
	AuScLookColor c;
	c.r = color.r;
	c.g = color.g;
	c.b = color.b;
	if(color.source >= PAINT_EmpirePrimary && color.source <= PAINT_EmpireTertiary)
		c.theme = (quint8)(themeBase + color.source - PAINT_EmpirePrimary);
	return c;
}

static void Second(AuScLook& look, const PaintColor& color, int pattern, int size, int themeBase)
{
	if(color.source == PAINT_None || pattern == PATTERN_Plain)
		return;
	look.pattern = (quint8)pattern;
	look.size = (quint8)MAX(MIN(255, size), 1);
	look.second = LookColor(color, themeBase);
}

static qint16 LookFeet(double feet)
{
	return (qint16)MAX(MIN(32767, (int)lround(feet * 16)), -32768);
}

static void ApplyColor(AuScFace& face, const PaintColor& color, int opacity)
{
	if(color.source == PAINT_Color)
		face.SetPaint(QColor(color.r, color.g, color.b, opacity));
	else if(color.source >= PAINT_EmpirePrimary && color.source <= PAINT_EmpireTertiary)
		face.SetPaint((AuScFace::COLOR_THEME)(AuScFace::THEME_ExteriorPrimary + color.source - PAINT_EmpirePrimary),
				(quint8)opacity);
}

static bool InBand(const Tri& t, int tile)
{
	float s, tt, u, v;
	ShipTexture((ShipTex)tile, s, tt, u, v);
	float mid = (t.v[0].v + t.v[1].v + t.v[2].v) / 3;
	return mid >= MIN(tt, v) - 0.0001f && mid <= MAX(v, tt) + 0.0001f;
}

static void Shift(Tri& t, int from, int to)
{
	float fs, ft, fu, fv, ts, tt, tu, tv;
	ShipTexture((ShipTex)from, fs, ft, fu, fv);
	ShipTexture((ShipTex)to, ts, tt, tu, tv);
	float a0 = MIN(ft, fv), a1 = MAX(fv, ft), b0 = MIN(tt, tv), b1 = MAX(tv, tt);
	if(a1 - a0 < .000001f)
		return;
	for(int k = 0; k < 3; k++)
		t.v[k].v = b0 + (t.v[k].v - a0) * (b1 - b0) / (a1 - a0);
}

static int WallBand(const Tri& t)
{
	return InBand(t, ST_IntWallFinished) ? (int)ST_IntWallFinished : InBand(t, ST_IntWallCargo) ? (int)ST_IntWallCargo
			: InBand(t, ST_IntWallEquipment) ? (int)ST_IntWallEquipment : -1;
}

static void ApplyInside(AuScFace& face, const PaintColor& color, int opacity)
{
	if(color.source == PAINT_Color)
		face.SetPaint(QColor(color.r, color.g, color.b, opacity));
	else if(color.source >= PAINT_EmpirePrimary && color.source <= PAINT_EmpireTertiary)
		face.SetPaint((AuScFace::COLOR_THEME)(AuScFace::THEME_InteriorPrimary + color.source - PAINT_EmpirePrimary),
				(quint8)opacity);
}

bool Converter::InsideStyle(StyleInside& inside) const
{
	if(m_PaintRoom < 0 || m_PaintRoom >= m_Rooms.size() || !m_Ship.style.Has(STYLE_Inside))
		return false;
	int index = m_Rooms[m_PaintRoom].index;
	if(index < 0 || index >= (int)m_Ship.rooms.size())
		return false;
	const Room& r = m_Ship.rooms[index];
	return m_Ship.style.InsideOf(r.deck, r.type, r.style & 255, inside);
}

int Converter::InsideLight(int room) const
{
	int was = m_PaintRoom;
	m_PaintRoom = room;
	StyleInside inside;
	bool styled = InsideStyle(inside);
	m_PaintRoom = was;
	return !styled || inside.light == 0 ? (int)INTLIGHT_Bright : inside.light == 1 ? (int)INTLIGHT_Dim : (int)INTLIGHT_Dark;
}

void Converter::InsideTile(Tri& t) const
{
	StyleInside inside;
	if(!InsideStyle(inside))
		return;
	double nz = t.v[0].normal.z;
	if(fabs(nz) < 0.5)
	{
		int from = WallBand(t), to = InsideWallTile(inside.wall);
		if(from >= 0 && to >= 0 && to != from)
			Shift(t, from, to);
	}
	else if(nz > 0)
	{
		if(inside.floor && InBand(t, ST_IntFloor))
			Shift(t, ST_IntFloor, InsideFloorTile(inside.floor));
	}
	else
	{
		int from = InBand(t, ST_IntCeiling) ? (int)ST_IntCeiling : InBand(t, ST_HullTop) ? (int)ST_HullTop : -1;
		int to = InsideCeilingTile(inside.ceiling);
		if(from >= 0 && to >= 0 && to != from)
			Shift(t, from, to);
	}
}

void Converter::DecorateInside(AuScFace& face, const Tri& t) const
{
	StyleInside inside;
	if(!InsideStyle(inside))
		return;
	const Room& r = m_Ship.rooms[m_Rooms[m_PaintRoom].index];
	double nz = t.v[0].normal.z;
	AuScLook look;
	look.base = LookFeet(r.deck * DeckHeight - m_Offset.z);
	look.low = LookFeet(m_Ship.minDeck * DeckHeight - m_Offset.z);
	look.high = LookFeet((m_Ship.maxDeck + 1) * DeckHeight - m_Offset.z);
	if(fabs(nz) < 0.5)
	{
		if(WallBand(t) < 0 && !InBand(t, ST_HullWall) && !InBand(t, ST_HullWallWindow))
			return;
		if(inside.wallColor.source == PAINT_None || InBand(t, ST_HullWallWindow))
			return;
		ApplyInside(face, inside.wallColor, inside.wallOpacity);
		Second(look, inside.wallSecond, inside.wallPattern, inside.wallSize, AuScFace::THEME_InteriorPrimary);
	}
	else if(nz > 0)
	{
		if(inside.floorColor.source == PAINT_None || !InBand(t, ST_IntFloor))
			return;
		ApplyInside(face, inside.floorColor, inside.floorOpacity);
		if(inside.floorPattern != PATTERN_TwoTone && inside.floorPattern != PATTERN_Bands)
			Second(look, inside.floorSecond, inside.floorPattern, inside.floorSize, AuScFace::THEME_InteriorPrimary);
	}
	else if(inside.ceilingColor.source != PAINT_None && (InBand(t, ST_IntCeiling) || InBand(t, ST_HullTop)))
		ApplyInside(face, inside.ceilingColor, inside.ceilingOpacity);
	if(look.pattern)
		face.SetLook(AuScFace::InternLook(look));
}

void Converter::Decorate(AuScFace& face, const Tri& t) const
{
	if(m_PaintRoom >= 0)
	{
		DecorateInside(face, t);
		return;
	}
	if(!m_PaintHull)
		return;
	if(!m_Ship.style.HasLooks())
	{
		AuScLook bare;
		bare.flags = AuScLook::FLAG_Hull;
		face.SetLook(AuScFace::InternLook(bare));
		return;
	}
	const Vec3 mid((t.v[0].pos.x + t.v[1].pos.x + t.v[2].pos.x) / 3, (t.v[0].pos.y + t.v[1].pos.y + t.v[2].pos.y) / 3,
			(t.v[0].pos.z + t.v[1].pos.z + t.v[2].pos.z) / 3);
	double z0 = t.v[0].pos.z;
	bool flat = fabs(t.v[1].pos.z - z0) < .000001 && fabs(t.v[2].pos.z - z0) < .000001;
	int deck;
	bool shaped = (t.v[0].ints[1] & CapShapedTag) != 0;
	if(shaped)
		deck = (t.v[0].ints[1] & 0xff) - 64;
	else if(flat)
	{
		int level = ClosestDeck(z0);
		deck = t.v[0].normal.z > 0 ? level - 1 : level;
	}
	else
		deck = (int)floor(mid.z / DeckHeight);
	deck = MAX(MIN(m_Ship.maxDeck, deck), m_Ship.minDeck);
	flat = flat || shaped;

	int room = -1;
	double nearest = 1e30;
	const P2 at(mid.x, mid.y);
	for(int i = 0; i < m_Rooms.size(); i++)
	{
		if(m_Rooms[i].deck != deck || m_Rooms[i].poly.size() < 3)
			continue;
		double d = Contains(m_Rooms[i].poly, at) ? 0.0 : DistanceTo(m_Rooms[i].poly, at);
		if(d < nearest)
		{
			nearest = d;
			room = i;
		}
	}
	if(room < 0 || m_Rooms[room].index < 0 || m_Rooms[room].index >= (int)m_Ship.rooms.size())
		return;
	const Room& r = m_Ship.rooms[m_Rooms[room].index];
	int type = r.type, number = r.style & 255;
	const Style& style = m_Ship.style;
	if(InTile(t, ST_HullWallWindow) || InTile(t, ST_HullTopBottomWindow))
	{
		StyleGlass glass;
		if(style.GlassOf(deck, type, number, glass))
		{
			face.SetPaint(QColor(glass.r, glass.g, glass.b, glass.opacity));
			if(glass.lit)
			{
				face.SetSelfIllumination(1.f);
				double lo[3], hi[3];
				for(int axis = 0; axis < 3; axis++)
				{
					lo[axis] = 1e30;
					hi[axis] = -1e30;
				}
				for(int k = 0; k < 3; k++)
				{
					const double at[3] = { t.v[k].pos.x, t.v[k].pos.y, t.v[k].pos.z };
					for(int axis = 0; axis < 3; axis++)
					{
						lo[axis] = MIN(lo[axis], at[axis]);
						hi[axis] = MAX(at[axis], hi[axis]);
					}
				}
				quint32 h = 2166136261u;
				for(int axis = 0; axis < 3; axis++)
				{
					h = (h ^ (quint32)lround(lo[axis] * 8)) * 16777619u;
					h = (h ^ (quint32)lround(hi[axis] * 8)) * 16777619u;
				}
				AuScLook pane;
				pane.flags = AuScLook::FLAG_Window;
				pane.window = (quint8)((glass.lit & 3) | (((h >> 13) & 63) << 2));
				face.SetLook(AuScFace::InternLook(pane));
			}
		}
		return;
	}

	StyleTrim trim;
	StylePaint paint;
	AuScLook look;
	look.flags = AuScLook::FLAG_Hull;
	look.base = LookFeet(deck * DeckHeight - m_Offset.z);
	look.low = LookFeet(m_Ship.minDeck * DeckHeight - m_Offset.z);
	look.high = LookFeet((m_Ship.maxDeck + 1) * DeckHeight - m_Offset.z);
	if(style.PaintOf(deck, type, number, paint))
	{
		ApplyColor(face, paint.first, paint.opacity);
		if(!flat || (paint.pattern != PATTERN_TwoTone && paint.pattern != PATTERN_Bands))
			Second(look, paint.second, paint.pattern, paint.size, AuScFace::THEME_ExteriorPrimary);
		if(look.pattern && paint.third.source != PAINT_None)
		{
			look.third = LookColor(paint.third, AuScFace::THEME_ExteriorPrimary);
			look.flags |= AuScLook::FLAG_Third;
		}
		look.angle = paint.angle;
		look.soft = (quint8)(MIN((int)paint.soft, 100) * 255 / 100);
		look.wear = (quint8)(MIN((int)paint.wear, 100) * 255 / 100);
	}
	if(!flat && style.TrimOf(trim) && trim.high > trim.low && trim.opacity > 0)
	{
		look.trimOpacity = trim.opacity;
		look.trimLow = (quint8)MAX(MIN(255, (int)lround(trim.low * 16)), 0);
		look.trimHigh = (quint8)MAX(MIN(255, (int)lround(trim.high * 16)), 0);
		look.trim = LookColor(trim.color, AuScFace::THEME_ExteriorPrimary);
	}
	int finish = style.FinishOf(deck, type, number);
	if(finish == FINISH_Weathered)
		look.weather = 200;
	look.finish = (quint8)finish;
	face.SetLook(AuScFace::InternLook(look));

	switch(finish)
	{
	case FINISH_Metallic:
		face.SetReflectivity(.5f);
		face.SetShine(40.f);
		break;
	case FINISH_Brushed:
		face.SetReflectivity(.35f);
		face.SetShine(20.f);
		break;
	case FINISH_Weathered:
		face.SetReflectivity(.08f);
		face.SetShine(4.f);
		break;
	case FINISH_Polished:
		face.SetReflectivity(.7f);
		face.SetShine(80.f);
		break;
	case FINISH_Matte:
		face.SetReflectivity(0.f);
		face.SetShine(1.f);
		break;
	default:
		break;
	}
}

}
