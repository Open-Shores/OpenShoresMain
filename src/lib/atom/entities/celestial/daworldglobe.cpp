//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|
// $Id: daworldglobe.cpp,v 1.827 2022/05/17 18:31:15 daveh Exp $
// Copyright (c) 2022 Hazeron Freehold LLC
// Portions copyright (c) 2026 OpenShores
// All rights reserved.
//-+---+---+---+---+---+---+---+---+---|---+---+---+---+---+---+-==+---+---+---|---+---+---+---+---+---+---+---+---+---+---+---+---|

#include "daworldglobe.h"
#include "audbload.h"
#include "auexpatmo.h"
#include "auexppost.h"
//
#include "auatomrenderinfo.h"
#include "aucombat.h"
#include "aufilever.h"
#include "aufogofwar.h"
#include "auglmodelmaker.h"
#include "aunoise.h"
#include "auquad.h"
#include "auscdesign.h"
#include "ausensorblip.h"
#include "ausound.h"
#include "ausphere.h"
#include "auterraininfo.h"
#include "auvillage.h"
#include "auzoneresource.h"
#include "audeposits.h"
#include "augeolandform.h"
#include "aucustomworlds.h"
#include "daanimal.h"
#include "daarena.h"
#include "daasteroid.h"
#include "daatomlist.h"
#include "dabd.h"
#include "dadesigner.h"
#include "daeffect.h"
#include "daitem.h"
#include "damissile.h"
#include "danpc.h"
#include "daperson.h"
#include "dasc.h"
#include "dasector.h"
#include "dasolarsystem.h"
#include "dateleporter.h"
#include "davehicle.h"
#include "daworldgasgiant.h"
#include "daworldring.h"
#include "defauna.h"
#include "deflora.h"
#include "floragen.h"
#include <dgdata.h>
#include "dicontrolinput.h"
#include "dprock.h"
#include "hashpack.h"
#include <QSqlError>
#include <QSqlQuery>
#include <QAtomicInt>
#include <QDateTime>
#include <QElapsedTimer>
#include <QRunnable>
#include <QThread>
#include <QThreadPool>
#include <QVector>
#include "auinstances.h"
#include "auvolclouds.h"
#include "auwxstorms.h"
#include <algorithm>
#include <map>
#include <new>
#include <tuple>

QString AuDayNightCycleText(const DaWorld* world);

namespace
{
bool WxFxPlumesOn(quint32 worldId);
}

#define TERRAIN_TEXTURE_REPS			(5*30)

// These textures are used by all cities so they can be statically allocated.
static const float s_seaHardness = 150.f;	// Larger number makes a smaller smaller spot
static GLuint s_TexNoise = 0;			// Random noise texture for more variations
static GLuint s_TexRock = 0;			// Texture used for all developments for rocks.
static GLuint s_texSea[OZONE_Penumbral+1] = {0,0,0,0,0,0,0};	// Sea surface textures by orbit zone.
static GLuint s_texSeaN[OZONE_Penumbral+1] = {0,0,0,0,0,0,0};	// Sea surface bump maps by orbit zone.
static const double s_PenumbralIceMSL = 1.5;
static GLuint 							s_TexTerPalette[WORLDTEX_Count];	// Terrain texture tiles.

#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_TEXTURE_MAX_ANISOTROPY_EXT		0x84FE
#endif
#ifndef GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT	0x84FF
#endif

namespace
{
enum GROUNDTILE
{
	GT_Dunes = WORLDTEX_Count,
	GT_CrackedCrust,
	GT_Strata,
	GT_DesertCliff,
	GT_Shale,
	GT_Humus,
	GT_Basalt,
	GT_Cinder,
	GT_LavaCrust,
	GT_SeaIce,
	GT_Tundra,
	GT_Mineral,
	GT_AlienMoss,
	GT_End
};

const char* s_GroundTileFile[GT_End - WORLDTEX_Count] =
{
	"GroundDunes.png", "GroundCrackedCrust.png", "RockStrata.png", "RockDesertCliff.png", "RockShale.png", "GroundHumus.png",
	"RockBasalt.png", "GravelCinder.png", "LavaCrust.png", "IceCracked.png", "SnowTundra.png", "RockMineral.png", "MossAlien.png"
};

GLuint s_TexGround[GT_End - WORLDTEX_Count];
float s_TileMean[GT_End][3];
bool s_TileMeanMade[GT_End];

enum LOOKKIND
{
	LK_Flora = 1,
	LK_Barren = 2,
	LK_Moon = 4,
	LK_Inferno = 8,
	LK_Frigid = 16,
	LK_Penumbral = 32
};

enum LOOKFLAG
{
	LF_Dry = 1,
	LF_Wet = 2,
	LF_Exotic = 4,
	LF_InfernoZone = 8,
	LF_FrigidZone = 16,
	LF_TemperateZone = 32,
	LF_ColdZone = 64
};

struct GroundBiome
{
	int									kinds;
	int									flags;
	int									weight;
	int									tiles[5];
	float								strength;
	float								pal[5][3];
};

const GroundBiome s_GroundBiomes[] =
{
	{ LK_Flora|LK_Barren, 0, 30, { WORLDTEX_RockGrayHeavy, WORLDTEX_DirtModerate, WORLDTEX_DirtCoarse, WORLDTEX_DirtHeavy,
			WORLDTEX_SandSmooth }, 0.f, {} },
	{ LK_Flora, LF_Wet, 14, { WORLDTEX_RockGrayModerate, GT_Humus, WORLDTEX_DirtModerate, WORLDTEX_DirtHeavy,
			WORLDTEX_SandSmooth }, 0.f, {} },
	{ LK_Flora|LK_Barren, 0, 10, { GT_Shale, WORLDTEX_DirtGray, WORLDTEX_DirtModerate, WORLDTEX_Pebbles, WORLDTEX_SandSmooth },
			0.f, {} },
	{ LK_Flora|LK_Barren, LF_Dry, 10, { GT_DesertCliff, WORLDTEX_DirtCoarse, GT_CrackedCrust, WORLDTEX_SandSmooth,
			WORLDTEX_SandSmooth }, .15f,
		{ { .55f, .36f, .24f }, { .62f, .46f, .30f }, { .70f, .58f, .42f }, { .78f, .66f, .48f }, { .80f, .68f, .50f } } },
	{ LK_Flora|LK_Barren, LF_Dry, 8, { GT_Strata, GT_DesertCliff, GT_CrackedCrust, GT_Dunes, WORLDTEX_SandSmooth }, 0.f, {} },
	{ LK_Flora|LK_Barren, 0, 8, { GT_Basalt, GT_Cinder, GT_Humus, GT_Cinder, GT_Cinder }, 0.f, {} },
	{ LK_Flora|LK_Barren, 0, 6, { WORLDTEX_RockRedHeavy, WORLDTEX_RockRedModerate, WORLDTEX_DirtCoarse, WORLDTEX_DirtHeavy,
			WORLDTEX_SandSmooth }, .55f,
		{ { .42f, .26f, .20f }, { .62f, .36f, .22f }, { .68f, .42f, .27f }, { .74f, .50f, .34f }, { .82f, .64f, .47f } } },
	{ LK_Flora|LK_Barren, 0, 5, { WORLDTEX_RockGraySmooth, WORLDTEX_DirtGray, WORLDTEX_DirtCrackedSmooth, WORLDTEX_SandSmooth,
			WORLDTEX_SandSmooth }, .5f,
		{ { .74f, .73f, .70f }, { .80f, .78f, .72f }, { .84f, .82f, .76f }, { .88f, .86f, .80f }, { .90f, .88f, .82f } } },
	{ LK_Flora, LF_Exotic, 4, { GT_Mineral, GT_AlienMoss, GT_AlienMoss, GT_Humus, WORLDTEX_SandSmooth }, 0.f, {} },
	{ LK_Flora|LK_Barren, LF_Dry, 4, { WORLDTEX_RockGraySmooth, GT_CrackedCrust, GT_CrackedCrust, GT_CrackedCrust,
			WORLDTEX_SandSmooth }, .45f,
		{ { .70f, .70f, .70f }, { .88f, .87f, .84f }, { .90f, .89f, .86f }, { .86f, .84f, .80f }, { .82f, .78f, .70f } } },
	{ LK_Moon, LF_InfernoZone, 20, { WORLDTEX_RockGrayCoarse, WORLDTEX_RockBrownModerate, WORLDTEX_RockBrown, WORLDTEX_RockBrown,
			WORLDTEX_RockBrown }, 0.f, {} },
	{ LK_Moon, LF_FrigidZone, 20, { WORLDTEX_IceModerate, WORLDTEX_DirtGray, WORLDTEX_RockGrayHeavy, WORLDTEX_RockGrayHeavy,
			WORLDTEX_RockGrayHeavy }, 0.f, {} },
	{ LK_Moon, LF_TemperateZone, 20, { WORLDTEX_RockGraySmooth, WORLDTEX_DirtGray, WORLDTEX_RockGrayHeavy, WORLDTEX_RockGrayHeavy,
			WORLDTEX_RockGrayHeavy }, 0.f, {} },
	{ LK_Moon, 0, 10, { GT_Basalt, GT_Cinder, GT_Cinder, GT_Cinder, GT_Cinder }, 0.f, {} },
	{ LK_Moon, 0, 6, { WORLDTEX_RockRedSmooth, WORLDTEX_RockBrownModerate, WORLDTEX_RockBrown, WORLDTEX_RockBrown,
			WORLDTEX_RockBrown }, .3f,
		{ { .50f, .32f, .24f }, { .56f, .36f, .26f }, { .46f, .30f, .22f }, { .46f, .30f, .22f }, { .46f, .30f, .22f } } },
	{ LK_Moon, 0, 6, { WORLDTEX_RockGraySmooth, WORLDTEX_DirtGray, WORLDTEX_RockGraySmooth, WORLDTEX_RockGraySmooth,
			WORLDTEX_RockGraySmooth }, .5f,
		{ { .80f, .80f, .78f }, { .74f, .74f, .72f }, { .84f, .84f, .82f }, { .84f, .84f, .82f }, { .84f, .84f, .82f } } },
	{ LK_Moon, LF_ColdZone, 10, { WORLDTEX_IceModerate, GT_Tundra, GT_SeaIce, GT_SeaIce, GT_SeaIce }, 0.f, {} },
	{ LK_Inferno, 0, 14, { WORLDTEX_RockGrayHeavy, WORLDTEX_RockGrayCoarse, WORLDTEX_RockRedModerate, WORLDTEX_RockRedHeavy,
			WORLDTEX_RockGrayCoarse }, 0.f, {} },
	{ LK_Inferno, 0, 12, { GT_Basalt, GT_Cinder, GT_LavaCrust, GT_LavaCrust, GT_Basalt }, 0.f, {} },
	{ LK_Inferno, 0, 5, { WORLDTEX_RockGrayCoarse, WORLDTEX_DirtGray, GT_CrackedCrust, WORLDTEX_DirtGray,
			WORLDTEX_RockGrayCoarse }, .7f,
		{ { .52f, .48f, .22f }, { .78f, .70f, .26f }, { .86f, .78f, .30f }, { .74f, .66f, .24f }, { .50f, .46f, .20f } } },
	{ LK_Inferno, 0, 5, { GT_Basalt, GT_Basalt, GT_Cinder, GT_Basalt, GT_Cinder }, .4f,
		{ { .08f, .09f, .13f }, { .10f, .11f, .16f }, { .14f, .14f, .18f }, { .09f, .10f, .14f }, { .12f, .12f, .16f } } },
	{ LK_Frigid, 0, 14, { WORLDTEX_IceModerate, WORLDTEX_RockGrayModerate, WORLDTEX_DirtModerate, WORLDTEX_Pebbles,
			WORLDTEX_RockGrayHeavy }, 0.f, {} },
	{ LK_Frigid, 0, 10, { WORLDTEX_IceModerate, GT_Tundra, GT_Shale, WORLDTEX_Pebbles, WORLDTEX_RockGrayHeavy }, 0.f, {} },
	{ LK_Frigid, 0, 8, { WORLDTEX_IceModerate, GT_SeaIce, GT_SeaIce, GT_Tundra, WORLDTEX_RockGrayHeavy }, 0.f, {} },
	{ LK_Penumbral, 0, 14, { WORLDTEX_IceModerate, WORLDTEX_RockGrayHeavy, GT_Shale, WORLDTEX_RockGrayModerate, GT_SeaIce }, .55f,
		{ { .70f, .76f, .84f }, { .18f, .19f, .24f }, { .22f, .24f, .30f }, { .26f, .29f, .35f }, { .06f, .08f, .13f } } },
	{ LK_Penumbral, LF_Dry, 10, { WORLDTEX_RockGrayHeavy, GT_Basalt, GT_Cinder, GT_Basalt, GT_SeaIce }, .6f,
		{ { .16f, .15f, .20f }, { .12f, .11f, .16f }, { .14f, .13f, .18f }, { .11f, .10f, .15f }, { .05f, .05f, .08f } } },
	{ LK_Penumbral, LF_Wet, 10, { WORLDTEX_RockGrayHeavy, GT_Shale, WORLDTEX_IceModerate, GT_Tundra, GT_SeaIce }, .45f,
		{ { .20f, .20f, .27f }, { .30f, .30f, .38f }, { .62f, .64f, .76f }, { .84f, .82f, .92f }, { .08f, .09f, .15f } } },
};

struct AlienScheme
{
	float								hue;
	float								sat;
	float								light;
};

const AlienScheme s_AlienSchemes[] =
{
	{ .78f, .40f, 1.f }, { .88f, .38f, 1.f }, { .98f, .42f, .95f }, { .06f, .50f, 1.f }, { .15f, .48f, 1.05f }, { .25f, .36f,
			1.f },
	{ .42f, .34f, .95f }, { .50f, .36f, 1.f }, { .60f, .38f, .95f }, { .68f, .34f, .90f }, { .10f, .06f, 1.25f }, { .62f, .18f,
			.45f },
	{ .55f, .45f, 1.f }, { .33f, .40f, 1.f }, { .92f, .45f, 1.f }, { .02f, .50f, .90f }, { .72f, .45f, .95f }, { .12f, .55f,
			1.05f },
	{ .45f, .42f, 1.f }, { .83f, .40f, 1.f }
};

struct EarthFamily
{
	bool								grey;
	float								pal[5][3];
};

const EarthFamily s_EarthFamilies[] =
{
	{ false, { { .52f, .45f, .36f }, { .66f, .50f, .30f }, { .72f, .55f, .30f }, { .68f, .50f, .28f }, { .84f, .74f, .52f } } },
	{ false, { { .48f, .36f, .32f }, { .66f, .38f, .26f }, { .72f, .42f, .28f }, { .62f, .36f, .24f }, { .86f, .66f, .50f } } },
	{ true, { { .36f, .32f, .28f }, { .42f, .32f, .24f }, { .46f, .35f, .25f }, { .40f, .30f, .22f }, { .70f, .60f, .46f } } },
	{ true, { { .80f, .79f, .74f }, { .78f, .76f, .68f }, { .82f, .80f, .72f }, { .76f, .73f, .64f }, { .92f, .90f, .84f } } },
	{ true, { { .40f, .44f, .50f }, { .46f, .48f, .50f }, { .50f, .50f, .50f }, { .44f, .45f, .46f }, { .72f, .72f, .70f } } },
	{ false, { { .46f, .46f, .38f }, { .52f, .52f, .36f }, { .56f, .55f, .38f }, { .50f, .50f, .34f }, { .78f, .74f, .56f } } },
	{ true, { { .50f, .50f, .50f }, { .56f, .55f, .53f }, { .60f, .59f, .56f }, { .52f, .51f, .49f }, { .78f, .77f, .74f } } },
	{ true, { { .66f, .54f, .52f }, { .70f, .56f, .52f }, { .74f, .60f, .54f }, { .66f, .54f, .50f }, { .90f, .80f, .72f } } },
	{ true, { { .20f, .20f, .22f }, { .46f, .30f, .24f }, { .50f, .34f, .26f }, { .34f, .26f, .22f }, { .40f, .38f, .36f } } },
	{ false, { { .60f, .58f, .44f }, { .72f, .68f, .40f }, { .78f, .72f, .40f }, { .70f, .64f, .36f }, { .88f, .84f, .60f } } },
	{ false, { { .38f, .46f, .40f }, { .46f, .52f, .42f }, { .50f, .54f, .44f }, { .44f, .48f, .40f }, { .74f, .76f, .66f } } },
	{ true, { { .42f, .38f, .46f }, { .50f, .42f, .48f }, { .54f, .46f, .50f }, { .48f, .40f, .44f }, { .76f, .70f, .72f } } },
	{ false, { { .56f, .30f, .22f }, { .70f, .38f, .24f }, { .76f, .44f, .28f }, { .66f, .36f, .22f }, { .86f, .58f, .40f } } },
	{ false, { { .45f, .44f, .42f }, { .55f, .48f, .36f }, { .60f, .52f, .38f }, { .52f, .46f, .34f }, { .94f, .92f, .86f } } }
};

struct GroundLook
{
	int									kind;
	int									tiles[5];
	float								pal[5][3];
	float								strength;
	float								sat;
	float								contrast;
};

struct LookRand
{
	quint32								s;

	LookRand(quint32 seed)
	{
		s = seed*0x9e3779b1u ^ 0x85ebca6bu;
		if(!s)
			s = 0x9e3779b9u;
		for(int i=0; i<4; i++)
			Next();
	}

	float Next()
	{
		s ^= s << 13;
		s ^= s >> 17;
		s ^= s << 5;
		return (s & 0xffffff)/16777216.f;
	}
};

void HslToRgb(float h, float s, float l, float rgb[3])
{
	h -= floorf(h);
	float q = l < .5f ? l*(1.f + s) : l + s - l*s;
	float p = 2.f*l - q;
	const float t[3] = { h + 1.f/3.f, h, h - 1.f/3.f };
	for(int i=0; i<3; i++)
	{
		float x = t[i] - floorf(t[i]);
		if(x < 1.f/6.f)
			rgb[i] = p + (q - p)*6.f*x;
		else if(x < .5f)
			rgb[i] = q;
		else if(x < 2.f/3.f)
			rgb[i] = p + (q - p)*(2.f/3.f - x)*6.f;
		else
			rgb[i] = p;
	}
}

float Luma(const float c[3])
{
	return c[0]*.299f + c[1]*.587f + c[2]*.114f;
}

int LookKind(const DaWorldGlobe& world)
{
	if(world.OrbitZone() == OZONE_Penumbral)
		return LK_Penumbral;
	if(world.CanHaveFlora())
		return LK_Flora;
	if(!world.CanHaveAtmosphere())
		return LK_Moon;
	if(world.OrbitZone() == OZONE_Inferno)
		return LK_Inferno;
	if(world.OrbitZone() == OZONE_Frigid)
		return LK_Frigid;
	return LK_Barren;
}

int FarSeaTile(int kind)
{
	switch(kind)
	{
	case LK_Flora:
	case LK_Barren:
		return WORLDTEX_SeaWater;
	case LK_Inferno:
		return WORLDTEX_Magma;
	case LK_Frigid:
		return WORLDTEX_SupercooledLiquid;
	default:
		return -1;
	}
}

GroundLook GetGroundLook(const DaWorldGlobe& world)
{
	GroundLook look;
	look.kind = LookKind(world);
	LookRand rand(world.Id().GetID());
	int water = world.Hydrographics();
	const ORBITZONE zone = world.OrbitZone();
	const ATMTYPE atm = world.CanHaveAtmosphere() ? world.AtmosphereType() : ATMTYPE_Standard;
	bool exotic = atm == ATMTYPE_Exotic || atm == ATMTYPE_Corrosive || atm == ATMTYPE_Insidious;

	float total = 0.f;
	float weights[sizeof(s_GroundBiomes)/sizeof(s_GroundBiomes[0])];
	int count = sizeof(s_GroundBiomes)/sizeof(s_GroundBiomes[0]);
	for(int i=0; i<count; i++)
	{
		const GroundBiome& b = s_GroundBiomes[i];
		float w = (b.kinds & look.kind) ? (float)b.weight : 0.f;
		if(g_Au.ClassicGroundTextures())
			for(int t=0; t<5; t++)
				if(b.tiles[t] >= WORLDTEX_Count)
					w = 0.f;
		if(b.flags & LF_Dry)
			w *= water < 35 ? 2.5f : .5f;
		if(b.flags & LF_Wet)
			w *= water > 55 ? 2.f : .6f;
		if(b.flags & LF_Exotic)
			w *= exotic ? 3.f : .6f;
		if((b.flags & LF_InfernoZone) && zone != OZONE_Inferno)
			w = 0.f;
		if((b.flags & LF_FrigidZone) && zone != OZONE_Frigid)
			w = 0.f;
		if((b.flags & LF_TemperateZone) && (zone == OZONE_Inferno || zone == OZONE_Frigid))
			w = 0.f;
		if((b.flags & LF_ColdZone) && zone != OZONE_Outer && zone != OZONE_Frigid)
			w = 0.f;
		weights[i] = w;
		total += w;
	}
	int pick = 0;
	float r = rand.Next()*total;
	for(int i=0; i<count; i++)
	{
		if(r < weights[i] || i == count - 1)
		{
			pick = i;
			if(weights[i] > 0.f)
				break;
		}
		r -= weights[i];
	}
	const GroundBiome& biome = s_GroundBiomes[pick];
	for(int i=0; i<5; i++)
		look.tiles[i] = biome.tiles[i];

	float natural[5][3];
	for(int i=0; i<5; i++)
		for(int c=0; c<3; c++)
			natural[i][c] = biome.strength > 0.f ? biome.pal[i][c] : s_TileMean[biome.tiles[i]][c];
	float strength = biome.strength;
	if(strength <= 0.f)
	{
		bool greyOnly = look.kind == LK_Moon || look.kind == LK_Frigid;
		int families = sizeof(s_EarthFamilies)/sizeof(s_EarthFamilies[0]);
		int allowed[sizeof(s_EarthFamilies)/sizeof(s_EarthFamilies[0])];
		int n = 0;
		for(int i=0; i<families; i++)
			if(!greyOnly || s_EarthFamilies[i].grey)
				allowed[n++] = i;
		const EarthFamily& family = s_EarthFamilies[allowed[(int)(rand.Next()*n) % n]];
		float amount = .45f + rand.Next()*.5f;
		for(int i=0; i<5; i++)
		{
			float l = Luma(natural[i]), fl = MAX(.02f, Luma(family.pal[i]));
			for(int c=0; c<3; c++)
			{
				float target = family.pal[i][c]*l/fl*.6f + family.pal[i][c]*.4f;
				natural[i][c] += (target - natural[i][c])*amount;
			}
		}
		float warm = (rand.Next() - .5f)*.14f, bright = 1.f + (rand.Next() - .5f)*.2f;
		for(int i=0; i<5; i++)
		{
			natural[i][0] *= bright*(1.f + warm);
			natural[i][2] *= bright*(1.f - warm);
			natural[i][1] *= bright;
		}
		strength = .3f + amount*.45f;
	}

	const FloraGen::Theme theme = FloraGen::Theme::Of(world.GenSeed());
	bool themed = look.kind == LK_Flora && !theme.m_Earth && !g_Au.ClassicGroundTextures();
	float alien = 0.f;
	float a = rand.Next(), b = rand.Next();
	if(look.kind == LK_Flora)
		alien = themed ? .78f + b*.17f : (a < .5f ? 0.f : .15f + b*.3f);
	else if(exotic)
		alien = a < .15f ? 0.f : .4f + b*.6f;
	else
		alien = a < .35f ? 0.f : .15f + b*.7f;

	const AlienScheme& scheme = s_AlienSchemes[(int)(rand.Next()*(sizeof(s_AlienSchemes)/sizeof(s_AlienSchemes[0]))) %
			(int)(sizeof(s_AlienSchemes)/sizeof(s_AlienSchemes[0]))];
	float hueShift = (rand.Next() - .5f)*.08f;
	float tileHue[5];
	float spread = rand.Next()*.12f;
	for(int i=0; i<5; i++)
		tileHue[i] = (i - 2)*spread*.5f + (rand.Next() - .5f)*.04f;
	for(int i=0; i<5; i++)
	{
		float alienColor[3];
		float l = MAX(MIN(.92f, Luma(natural[i])*(themed ? theme.m_GroundLight : scheme.light)), .06f);
		HslToRgb((themed ? theme.m_GroundHue : scheme.hue) + hueShift + tileHue[i], themed ? theme.m_GroundSat : scheme.sat, l, alienColor);
		for(int c=0; c<3; c++)
			look.pal[i][c] = MAX(MIN(1.f, natural[i][c] + (alienColor[c] - natural[i][c])*alien), 0.f);
	}
	look.strength = MAX(alien*.92f, strength);
	look.sat = 1.f;
	look.contrast = 1.f;
	return look;
}

bool GetSeaColor(const DaWorldGlobe& world, float rgb[3], float& strength)
{
	if(g_Au.ClassicGroundTextures() || !world.Hydrographics() || world.OrbitZone() == OZONE_Penumbral)
		return false;
	struct Sea
	{
		float							rgb[3];
		int								weight;
		int								kind;
	};
	static const Sea seas[] =
	{
		{ { .08f, .22f, .48f }, 6, 1 }, { { .06f, .34f, .52f }, 6, 1 }, { { .05f, .36f, .38f }, 5, 1 }, { { .08f, .46f, .46f }, 3,
				2 },
		{ { .06f, .36f, .24f }, 3, 2 }, { { .18f, .34f, .14f }, 2, 4 }, { { .18f, .24f, .30f }, 3, 8 }, { { .10f, .12f, .40f }, 2,
				8 },
		{ { .30f, .28f, .16f }, 2, 16 }, { { .24f, .42f, .36f }, 2, 1 }, { { .30f, .10f, .30f }, 3, 32 }, { { .40f, .16f, .10f },
				3, 32 },
		{ { .38f, .36f, .08f }, 3, 32 }, { { .22f, .12f, .40f }, 2, 32 },
		{ { .10f, .40f, .18f }, 3, 32 }, { { .46f, .30f, .06f }, 2, 32 }, { { .36f, .40f, .44f }, 2, 32 }, { { .04f, .05f, .08f },
				2, 32 },
		{ { .48f, .12f, .26f }, 2, 32 }, { { .16f, .46f, .40f }, 2, 32 },
		{ { 1.f, .10f, 0.f }, 4, 64 }, { { 1.f, .35f, 0.f }, 3, 64 }, { { .95f, .05f, .05f }, 2, 64 }, { { 1.f, .55f, .05f }, 2,
				64 },
		{ { .78f, 1.f, 1.f }, 4, 128 }, { { .80f, .88f, 1.f }, 3, 128 }, { { .86f, .80f, 1.f }, 2, 128 }, { { .80f, 1.f, .88f },
				2, 128 }
	};
	int count = sizeof(seas)/sizeof(seas[0]);
	const ORBITZONE zone = world.OrbitZone();
	const ATMTYPE atm = world.CanHaveAtmosphere() ? world.AtmosphereType() : ATMTYPE_Standard;
	bool exotic = atm == ATMTYPE_Exotic || atm == ATMTYPE_Corrosive || atm == ATMTYPE_Insidious;
	int liquid = zone == OZONE_Inferno ? 64 : zone == OZONE_Frigid ? 128 : 0;
	LookRand rand(world.Id().GetID() ^ 0x5eac0105u);
	bool flora = !liquid && LookKind(world) == LK_Flora;
	const FloraGen::Theme theme = FloraGen::Theme::Of(world.GenSeed());
	if(flora && !theme.m_Earth)
	{
		float bright = 1.f + (rand.Next() - .5f)*.2f;
		for(int c=0; c<3; c++)
		{
			float v = theme.m_Sea[c]*bright + (rand.Next() - .5f)*.04f;
			rgb[c] = MAX(MIN(1.f, v), 0.f);
		}
		strength = .92f;
		return true;
	}
	float weights[sizeof(seas)/sizeof(seas[0])];
	float total = 0.f;
	for(int i=0; i<count; i++)
	{
		float w = 0.f;
		if(liquid)
			w = seas[i].kind == liquid ? (float)seas[i].weight : 0.f;
		else if(seas[i].kind < 64)
		{
			w = (float)seas[i].weight;
			if(seas[i].kind == 2)
				w *= zone == OZONE_Inner ? 2.f : 1.f;
			if(seas[i].kind == 4)
				w *= world.AverageFoliage() > 50 ? 2.f : .5f;
			if(seas[i].kind == 8)
				w *= zone == OZONE_Outer ? 2.f : .7f;
			if(seas[i].kind == 16)
				w *= world.Hydrographics() < 35 ? 2.f : .5f;
			if(seas[i].kind == 32)
				w *= exotic ? 3.f : 1.1f;
		}
		if(flora && seas[i].kind > 2)
			w = 0.f;
		weights[i] = w;
		total += w;
	}
	if(total <= 0.f)
		return false;
	float r = rand.Next()*total;
	int pick = 0;
	for(int i=0; i<count; i++)
	{
		if(r < weights[i] && weights[i] > 0.f)
		{
			pick = i;
			break;
		}
		r -= weights[i];
		if(weights[i] > 0.f)
			pick = i;
	}
	float bright = 1.f + (rand.Next() - .5f)*.2f;
	for(int c=0; c<3; c++)
	{
		float v = seas[pick].rgb[c]*bright + (rand.Next() - .5f)*.04f;
		rgb[c] = MAX(MIN(1.f, v), 0.f);
	}
	if(!liquid)
	{
		if(zone == OZONE_Inner)
			rgb[1] = MIN(1.f, rgb[1]*1.08f);
		else if(zone == OZONE_Outer)
			for(int c=0; c<3; c++)
				rgb[c] *= .88f;
	}
	strength = liquid ? .6f : .85f;
	return true;
}

void GetSeaTint(const DaWorldGlobe& world, float tint[4])
{
	float rgb[3], strength;
	tint[0] = tint[1] = tint[2] = tint[3] = 0.f;
	if(!GetSeaColor(world, rgb, strength))
		return;
	QColor base = world.DaWorld::SeaColor();
	float baseLuma = MAX((float)(base.redF()*.299 + base.greenF()*.587 + base.blueF()*.114), .02f);
	for(int c=0; c<3; c++)
		tint[c] = rgb[c]*.27f/baseLuma;
	tint[3] = strength;
}

GLuint GroundTileTexture(int tile)
{
	GLuint tex = 0;
	if(tile >= 0 && tile < WORLDTEX_Count)
		tex = s_TexTerPalette[tile];
	else if(tile >= WORLDTEX_Count && tile < GT_End)
		tex = s_TexGround[tile - WORLDTEX_Count];
	return tex ? tex : s_TexTerPalette[WORLDTEX_DirtModerate];
}

void GroundTileMean(int tile, const QString& file)
{
	QImage image(file);
	if(image.isNull())
		return;
	QColor mean(image.scaled(1, 1, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).pixel(0, 0));
	s_TileMean[tile][0] = (float)mean.redF();
	s_TileMean[tile][1] = (float)mean.greenF();
	s_TileMean[tile][2] = (float)mean.blueF();
	s_TileMeanMade[tile] = true;
}

void GroundTileAnisotropy(AuGLEffects& re, GLuint tex)
{
	if(!tex)
		return;
	GLfloat most = 0.f;
	re.glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &most);
	re.glGetError();
	if(most <= 1.f)
		return;
	re.glBindTexture(GL_TEXTURE_2D, tex);
	re.glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, MIN(8.f, most));
	re.glBindTexture(GL_TEXTURE_2D, 0);
}

void GroundTileFilter(AuGLEffects& re)
{
	static int applied = -1;
	int want = g_Au.MipmapGroundTextures() ? 1 : 0;
	if(want == applied || !s_TexTerPalette[0])
		return;
	applied = want;
	GLint bound = 0;
	re.glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
	for(int tile=0; tile<GT_End; tile++)
	{
		GLuint tex = tile < WORLDTEX_Count ? s_TexTerPalette[tile] : s_TexGround[tile - WORLDTEX_Count];
		if(!tex)
			continue;
		re.glBindTexture(GL_TEXTURE_2D, tex);
		re.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, want ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
	}
	re.glBindTexture(GL_TEXTURE_2D, bound);
}

void GetGroundTiles(const DaWorldGlobe& world, GLuint terElevTex[5])
{
	const GroundLook look = GetGroundLook(world);
	for(int i=0; i<5; i++)
		terElevTex[i] = GroundTileTexture(look.tiles[i]);
}

AuTerrainLook GetTerrainLook(const DaWorldGlobe& world, float maxAltMSL, float minAltMSL, bool flat, bool farView)
{
	const GroundLook look = GetGroundLook(world);
	AuTerrainLook t;
	for(int i=0; i<5; i++)
		for(int c=0; c<3; c++)
			t.palette[i][c] = look.pal[i][c];
	for(int i=0; i<5; i++)
		for(int c=0; c<3; c++)
			t.mean[i][c] = s_TileMean[look.tiles[i]][c];
	int sea = FarSeaTile(look.kind);
	if(farView && sea >= 0)
		for(int c=0; c<3; c++)
			t.palette[4][c] = t.mean[4][c] = s_TileMean[sea][c];
	bool means = true;
	for(int i=0; i<5; i++)
		means = means && s_TileMeanMade[look.tiles[i]];
	t.look[0] = means ? look.strength : 0.f;
	float seaRgb[3], seaStrength;
	if(farView && sea >= 0 && t.look[0] > 0.f && GetSeaColor(world, seaRgb, seaStrength))
		for(int c=0; c<3; c++)
			t.palette[4][c] = MAX(MIN(1.f, t.mean[4][c] + (seaRgb[c] - t.mean[4][c])*seaStrength/t.look[0]), 0.f);
	t.look[1] = flat ? 0.f : (float)(world.SeaLevelEquatorDivisions()*TERRAIN_TEXTURE_REPS/(2.*3.14159265358979323846*world.SeaLevelRadius()));
	bool blend = g_Au.TerrainBlending();
	t.look[2] = blend ? 1.f : 0.f;
	float range = maxAltMSL - minAltMSL;
	t.look[3] = blend && range > 0.f ? MAX(MIN(.03f, (float)(world.AltitudeIncrement()*.15/range)), 0.f) : 0.f;
	t.look2[0] = .35f;
	t.look2[1] = .6f;
	t.look2[2] = look.sat;
	t.look2[3] = look.contrast;
	t.dry = look.kind == LK_Flora && !farView ? .85f : 0.f;
	float shoreRgb[3], shoreStrength;
	if(range > 0.f && minAltMSL < 0.f && world.OrbitZone() != OZONE_Inferno && GetSeaColor(world, shoreRgb, shoreStrength))
	{
		t.sea[0] = -minAltMSL/range;
		t.sea[1] = range;
		t.sea[2] = .85f;
		t.sea[3] = (float)(world.AltitudeIncrement()*.6);
		for(int c=0; c<3; c++)
		{
			t.seaShallow[c] = MIN(1.f, shoreRgb[c]*.7f + (c == 0 ? .22f : .34f));
			t.seaDeep[c] = shoreRgb[c]*.42f;
		}
	}
	return t;
}
}

QColor DaWorldGlobe::SeaColor() const
{
	float rgb[3], strength;
	if(!GetSeaColor(*this, rgb, strength))
		return DaWorld::SeaColor();
	return QColor::fromRgbF(rgb[0], rgb[1], rgb[2]);
}

static QString PlantStatMs(qint64 ns)
{
	return QString::number(ns/1000000., 'f', 1);
}

struct AuPlantStats
{
	int									jobsStarted;
	int									uploads;
	qint64								uploadNs;
	double								nearestFt;
	double								farthestFt;
	int									waitingMost;
	int									texStarted;
	int									texMissed;
	int									texBands;
	qint64								texNs;
	int									texDone;
	int									grassStarted;
	int									grassDone;
	qint64								grassNs;
	int									sameFlora;

	AuPlantStats() : jobsStarted(0), uploads(0), uploadNs(0), nearestFt(-1.), farthestFt(0.), waitingMost(0),
		texStarted(0), texMissed(0), texBands(0), texNs(0), texDone(0), grassStarted(0),
		grassDone(0), grassNs(0), sameFlora(0)
	{
	}

	static AuPlantStats& Get()
	{
		static AuPlantStats s;
		return s;
	}

	void AddUpload(qint64 ns, double dist2)
	{
		uploads++;
		uploadNs += ns;
		double ft = sqrt(MAX(dist2, 0.));
		if(nearestFt < 0. || ft < nearestFt)
			nearestFt = ft;
		farthestFt = MAX(ft, farthestFt);
	}

	static void LogSecond()
	{
		static QElapsedTimer timer;
		if(!AuRenderCounters::s_On)
			return;
		if(!timer.isValid())
			timer.start();
		if(timer.elapsed() < 1000)
			return;
		timer.restart();
		AuPlantStats& s = Get();
		int reallocs = AuInstanceBuffers::Reallocations();
		AuInstanceBuffers::Reallocations() = 0;
		if(s.jobsStarted || s.uploads || s.waitingMost || s.texStarted || s.texMissed || s.texBands || s.texDone || s.grassStarted ||
				s.grassDone || s.sameFlora || reallocs)
		{
			g_Au.Log(g_Au.CacheApp() + "/soh.txt", QString("AuPlantStats::LogSecond models %1 queued %2 uploaded %3 ms "
					"%4-%5 ft, %6 waiting, palettes %7 queued %8 painted %9 bands %10 ms %11 ready, grass %12 queued %13 made "
					"%14 ms, %15 kept, %16 growths")
					.arg(s.jobsStarted).arg(s.uploads).arg(PlantStatMs(s.uploadNs)).arg(MAX(s.nearestFt, 0.), 0, 'f', 0)
					.arg(s.farthestFt, 0, 'f', 0).arg(s.waitingMost).arg(s.texStarted).arg(s.texMissed).arg(s.texBands)
					.arg(PlantStatMs(s.texNs)).arg(s.texDone).arg(s.grassStarted).arg(s.grassDone).arg(PlantStatMs(s.grassNs))
					.arg(s.sameFlora).arg(reallocs));
		}
		s = AuPlantStats();
	}
};

class AuPlantJob : public QRunnable
{
public:
	const DePlanetFlora*				m_Flora;
	bool								m_Tree;
	AuFloraDNA::ZONE					m_Region;
	COMMODITYID							m_CID;
	AuDice								m_Dice;
	int									m_Lod;
	QList<AuFloraVAOTri>				m_Tris;
	float								m_Top;
	float								m_Radius;
	AuFloraPackedMesh					m_Mesh;
	bool								m_Packed;
	bool								m_LowPriority;
	QAtomicInt							m_Done;

	AuPlantJob(const DePlanetFlora* flora, bool tree, AuFloraDNA::ZONE region, COMMODITYID cid, const AuDice& dice, int lod,
			bool lowPriority = false) :
		m_Flora(flora), m_Tree(tree), m_Region(region), m_CID(cid), m_Dice(dice), m_Lod(lod), m_Top(0.f), m_Radius(0.f),
		m_Packed(false), m_LowPriority(lowPriority), m_Done(0)
	{
		setAutoDelete(false);
	}

	virtual void run()
	{
		QThread::currentThread()->setPriority(m_LowPriority ? QThread::LowPriority : QThread::NormalPriority);
		try
		{
			m_Flora->NewPlantTriangles(m_Tris, m_Tree, m_Region, m_CID, m_Dice, m_Lod);
			for(QList<AuFloraVAOTri>::const_iterator ti = m_Tris.cbegin(); ti != m_Tris.cend(); ti++)
			{
				const AuFloraVAOVert* v[3] = { &(*ti).m_V0, &(*ti).m_V1, &(*ti).m_V2 };
				for(int i=0; i<3; i++)
				{
					m_Top = MAX(v[i]->m_Z, m_Top);
					m_Radius = MAX(sqrtf(v[i]->m_X*v[i]->m_X + v[i]->m_Y*v[i]->m_Y), m_Radius);
				}
			}
			if(AuGLModelMaker::UploadBudgetMs() > 0)
			{
				DeFlora::PackIndexedTriangles(m_Tris, m_Mesh);
				m_Tris.clear();
				m_Packed = true;
			}
		}
		catch(const std::bad_alloc&)
		{
			m_Tris.clear();
			m_Mesh = AuFloraPackedMesh();
			m_Packed = false;
			AuWorldMemory::NoteJobOutOfMemory();
		}
		m_Done.storeRelease(1);
	}
};

static void AuPlantJobOutOfMemory(const char* what)
{
	static QAtomicInt s_Warned(0);
	if(s_Warned.testAndSetRelaxed(0, 1))
		qWarning("DaWorldGlobe plant worker out of memory, %s", what);
}

class AuFloraTexJob : public QRunnable
{
public:
	DePlanetFlora						m_Flora;
	quint32								m_GenSeed;
	int									m_Zone;
	AuTime								m_FloraChange;
	bool								m_LowPriority;
	bool								m_Loaded;
	bool								m_Failed;
	int									m_Width;
	int									m_Height;
	QByteArray							m_Rgba;
	GLuint								m_Tex;
	int									m_Row;
	QAtomicInt							m_Done;

	AuFloraTexJob(const DePlanetFlora& flora, quint32 genSeed, int zone, const AuTime& floraChange, bool lowPriority) :
		m_Flora(flora), m_GenSeed(genSeed), m_Zone(zone), m_FloraChange(floraChange), m_LowPriority(lowPriority), m_Loaded(false),
		m_Failed(false), m_Width(0), m_Height(0), m_Tex(0), m_Row(0), m_Done(0)
	{
		setAutoDelete(false);
	}

	virtual void run()
	{
		QThread::currentThread()->setPriority(m_LowPriority ? QThread::LowPriority : QThread::NormalPriority);
		try
		{
			Load();
		}
		catch(const std::bad_alloc&)
		{
			m_Loaded = false;
			m_Failed = true;
			m_Rgba = QByteArray();
			AuPlantJobOutOfMemory("flora palette");
		}
		m_Done.storeRelease(1);
	}

	void Load()
	{
		QImage im;
		m_Loaded = m_Flora.LoadNewFloraCache(im, m_GenSeed, m_Zone, m_FloraChange);
		if(m_Loaded)
		{
			const QImage::Format f = im.format();
			if(f != QImage::Format_ARGB32 && f != QImage::Format_ARGB32_Premultiplied && f != QImage::Format_RGB32)
				im = im.convertToFormat(QImage::Format_ARGB32);
			bool opaque = im.format() == QImage::Format_RGB32;
			m_Width = im.width();
			m_Height = im.height();
			m_Rgba.resize(m_Width * m_Height * 4);
			uchar* d = (uchar*)m_Rgba.data();
			for(int iy=m_Height-1; iy>=0; iy--)
			{
				const QRgb* s = (const QRgb*)im.constScanLine(iy);
				for(int ix=0; ix<m_Width; ix++, d+=4)
				{
					const QRgb p = opaque ? (s[ix] | 0xff000000u) : s[ix];
					d[0] = (uchar)qRed(p);
					d[1] = (uchar)qGreen(p);
					d[2] = (uchar)qBlue(p);
					d[3] = (uchar)qAlpha(p);
				}
			}
			m_Loaded = m_Width > 0 && m_Height > 0;
		}
	}
};

struct AuGrassInputs
{
	QList<QImage>						tiles;
	QList<FloraGen::Traits>				traits;
	bool								recolor;
	quint32								genSeed;
	int									tileSize;

	AuGrassInputs() : recolor(false), genSeed(0), tileSize(0)
	{
	}
};

static QImage ComposeGrassTexture(AuGrassInputs& in)
{
	// Get images of all the grasses on the planet.
	QList<QImage> grasses;
	for(int i=0; i<in.tiles.count(); i++)
	{
		QImage& tile = in.tiles[i];
		if(in.recolor)
			FloraGen::RecolourFoliage(tile, in.traits[i], in.genSeed + 99);

		// Each grass image is actually 4 different ones, tiled 2x2.
		int width = tile.width()/2;
		int height = tile.height()/2;
		QImage gsub(width, height, QImage::Format_ARGB32);

		for(int tilex=0; tilex<width*2; tilex+=width)
		{
			for(int tiley=0; tiley<height*2; tiley+=height)
			{
				// Paint the subtile of the grass image into a single image of its own.
				QPainter psub(&gsub);
				psub.setCompositionMode(QPainter::CompositionMode_Clear);	// clear mode
				psub.fillRect(0,0,width,height, QBrush(Qt::transparent));
				psub.setCompositionMode(QPainter::CompositionMode_Source);
				psub.drawImage(0,0, tile, tilex,tiley);
				psub.end();
				grasses.append(gsub.scaled(32,32));
			}
		}
	}

	// Prepare dice for consitent grass texture at this planet.
	AuDice dice;
	dice.Seed(in.genSeed);

	int tileSize = in.tileSize;	// This texture is applied to the ground.

	// Create a repeatable grassy texture tile using the images of local grasses. We will paint more and more grass into
	// the image, grabbing copies of it at several steps along the way. That way the transition from ligth to moderate to dense
	// vegetation connects nicely because the underlying texture remains the same, just more plants are added.
	QImage imrep(tileSize*3, tileSize*3, QImage::Format_ARGB32);
	imrep.fill(Qt::transparent);

	QPainter prep;
	prep.begin(&imrep);

	// Draw a bunch of grass. Each iteration of the loop paints another layer of grass on top. After each iteration, we
	// measure for the desired vegetation density due to variations between grasses; we can't always just draw a certain
	// number of them.
	float targetDensity = .9f;
	float density;
	int farside = tileSize*2;
	do
	{
		// Select a grass image at random.
		int grass = dice.Roll(1,grasses.count(),-1);

		// Generate a random coordinate within a tile.
		int ix = dice.Roll(1,tileSize,-1);
		int iy = dice.Roll(1,tileSize,-1);

		// Generate a random angle for this spot of grass.
		int angle = dice.Roll(1,360,-1);

		// Draw a tile pattern of the grasses.
		for(int tx=0; tx<3; tx++)
			for(int ty=0; ty<3; ty++)
			{
				prep.translate(ix + tx*tileSize, iy + ty*tileSize);
				prep.rotate(angle);
				prep.drawImage(0,0, grasses[grass]);
				prep.resetTransform();
			}

		// Measure the current density in the center tile.
		density = 0;
		for(int tx=tileSize; tx<farside; tx++)
			for(int ty=tileSize; ty<farside; ty++)
			{
				QRgb rgb = imrep.pixel(tx,ty);
				float alpha = (float)qAlpha(rgb) / 255.f;
				density += alpha;
			}
		density /= tileSize * tileSize;	// Average alpha of tile.
	}
	while(density < targetDensity);

	prep.end();

	// Copy the center tile from the 3x3 tile image to the grass texture.
	QImage imgrass(tileSize, tileSize, QImage::Format_ARGB32);
	imgrass.fill(Qt::transparent);
	QPainter phigh(&imgrass);
	phigh.drawImage(0,0, imrep, tileSize,tileSize, tileSize,tileSize);
	phigh.end();
	return imgrass;
}

class AuGrassTexJob : public QRunnable
{
public:
	AuGrassInputs						m_In;
	QImage								m_Image;
	bool								m_LowPriority;
	QAtomicInt							m_Done;

	AuGrassTexJob(bool lowPriority) : m_LowPriority(lowPriority), m_Done(0)
	{
		setAutoDelete(false);
	}

	virtual void run()
	{
		QThread::currentThread()->setPriority(m_LowPriority ? QThread::LowPriority : QThread::NormalPriority);
		try
		{
			m_Image = ComposeGrassTexture(m_In);
		}
		catch(const std::bad_alloc&)
		{
			m_Image = QImage();
			AuPlantJobOutOfMemory("grass texture");
		}
		m_Done.storeRelease(1);
	}
};

static QThreadPool& SharedPlantPool(int threads)
{
	static QThreadPool* pool = 0;
	if(!pool)
		pool = new QThreadPool;
	if(threads > 0 && pool->maxThreadCount() != threads)
		pool->setMaxThreadCount(threads);
	return *pool;
}

static void SettlePlantJob(QThreadPool& pool, QRunnable* job, QAtomicInt& done)
{
	if(pool.tryTake(job))
		return;
	while(!done.loadAcquire())
		QThread::usleep(200);
}

struct AuPlantJobs
{
	enum { TexturePriority = 1 << 20, GrassPriority = 1 << 19 };

	int									m_Threads;
	QHash<int, AuPlantJob*>				m_Jobs;
	AuFloraBounds						m_Bounds;

	void SetBounds(int key, const AuPlantJob* job)
	{
		if(job->m_Top <= 0.f)
			return;
		if(!(key & 1) || !m_Bounds.contains((quint16)(key/2)))
			m_Bounds.insert((quint16)(key/2), qMakePair(job->m_Top, job->m_Radius));
	}
	QHash<int, AuFloraTexJob*>			m_TexJobs;
	AuGrassTexJob*						m_GrassJob;
	bool								m_GrassWanted;
	QVector<GLuint>						m_OwnedTex;
	QVector<GLuint>						m_DeadTex;
	QHash<int, qint64>					m_RetryAt;

	bool MayStart(int key)
	{
		qint64 at = m_RetryAt.value(key, 0);
		if(at && QDateTime::currentMSecsSinceEpoch() < at)
			return false;
		m_RetryAt.remove(key);
		return true;
	}

	void Failed(int key)
	{
		m_RetryAt.insert(key, QDateTime::currentMSecsSinceEpoch() + 5000);
	}

	AuPlantJobs(int threads) :
		m_Threads(threads), m_GrassJob(0), m_GrassWanted(false)
	{
	}

	~AuPlantJobs()
	{
		WaitAll();
	}

	QThreadPool& Pool()
	{
		return SharedPlantPool(m_Threads);
	}

	void Start(QRunnable* job, int priority)
	{
		Pool().start(job, priority);
	}

	static int DistancePriority(double dist2)
	{
		return -(int)MIN(sqrt(MAX(dist2, 0.)) / 8., 100000000.);
	}

	void WaitAll()
	{
		QThreadPool& pool = Pool();
		for(QHash<int, AuPlantJob*>::const_iterator ji = m_Jobs.cbegin(); ji != m_Jobs.cend(); ji++)
			SettlePlantJob(pool, *ji, (*ji)->m_Done);
		for(QHash<int, AuFloraTexJob*>::const_iterator ti = m_TexJobs.cbegin(); ti != m_TexJobs.cend(); ti++)
			SettlePlantJob(pool, *ti, (*ti)->m_Done);
		if(m_GrassJob)
			SettlePlantJob(pool, m_GrassJob, m_GrassJob->m_Done);
		for(QHash<int, AuFloraTexJob*>::const_iterator ti = m_TexJobs.cbegin(); ti != m_TexJobs.cend(); ti++)
			if((*ti)->m_Tex)
				m_DeadTex.append((*ti)->m_Tex);
		qDeleteAll(m_Jobs);
		m_Jobs.clear();
		qDeleteAll(m_TexJobs);
		m_TexJobs.clear();
		delete m_GrassJob;
		m_GrassJob = 0;
	}

	void DropTextures(AuOpenGLFunctions& GLf, bool owned)
	{
		if(!m_DeadTex.isEmpty())
		{
			GLf.glDeleteTextures(m_DeadTex.count(), m_DeadTex.constData());
			m_DeadTex.clear();
		}
		if(owned && !m_OwnedTex.isEmpty())
		{
			GLf.glDeleteTextures(m_OwnedTex.count(), m_OwnedTex.constData());
			m_OwnedTex.clear();
		}
	}
};

static AuPlantJobs& GetPlantJobs(AuPlantJobs*& jobs)
{
	int threads = MAX(QThread::idealThreadCount() / 2, 1);
	if(!jobs)
		jobs = new AuPlantJobs(threads);
	else
		jobs->m_Threads = threads;
	return *jobs;
}

struct AuPlantUploads
{
	struct Item
	{
		AuGLVAO*						slot;
		AuPlantJob*						job;
		double							dist2;
	};
	QHash<int, Item>					m_Items;

	void Note(int key, AuGLVAO* slot, AuPlantJob* job, double dist2)
	{
		QHash<int, Item>::iterator it = m_Items.find(key);
		if(it == m_Items.end())
		{
			Item item;
			item.slot = slot;
			item.job = job;
			item.dist2 = dist2;
			m_Items.insert(key, item);
		}
		else if(dist2 < it->dist2)
			it->dist2 = dist2;
	}

	void Upload(AuOpenGLFunctions& GLf, AuPlantJobs& jobs)
	{
		if(m_Items.isEmpty())
			return;
		QVector<QPair<double, int> > order;
		order.reserve(m_Items.count());
		for(QHash<int, Item>::const_iterator it = m_Items.cbegin(); it != m_Items.cend(); it++)
			order.append(qMakePair(it->dist2, it.key()));
		std::sort(order.begin(), order.end());
		AuPlantStats& st = AuPlantStats::Get();
		int left = order.count();
		for(QVector<QPair<double, int> >::const_iterator o = order.cbegin(); o != order.cend(); o++)
		{
			if(!AuGLModelMaker::UploadAllowed())
				break;
			const Item item = m_Items.value(o->second);
			QElapsedTimer upload;
			upload.start();
			if(item.job->m_Packed)
				DeFlora::UploadIndexedVAO(GLf, *item.slot, item.job->m_Mesh);
			else
				DeFlora::CreateIndexedVAOFromTriangles(GLf, *item.slot, item.job->m_Tris);
			qint64 ns = upload.nsecsElapsed();
			AuGLModelMaker::UploadDone(ns);
			AuPerfTimers::AddDetail(AuPerfTimers::CD_PlantUpload, ns);
			st.AddUpload(ns, item.dist2);
			jobs.SetBounds(o->second, item.job);
			jobs.m_Jobs.remove(o->second);
			delete item.job;
			left--;
		}
		st.waitingMost = MAX(left, st.waitingMost);
		m_Items.clear();
	}
};

DaWorldGlobe::DaWorldGlobe()
{
	//m_AtmColor constructor sets it to 'invalid' state
	m_byAtmDensity = 0;
	m_AtmType = ATMTYPE_Standard;
	m_byWater = 0;
	m_FloraVAOsHigh = 0;
	m_FloraVAOsFar = 0;
	m_PlantJobs = 0;
	m_WxFogTime = 0;
	m_WxFogLat = 0.f;
	m_WxFogLon = 0.f;
	m_WxFogKind = 0;
	m_WxFogAmount = 0.f;
	m_WxFogBoost = 0.f;
	for(int c=0; c<3; c++)
		m_WxFogColor[c] = 0.f;
	m_FloraGen = 0;
	m_FloraJobGen = 0;
	m_FloraJobPending = false;
	m_FogOfWar = new AuFogOfWar;
	m_HengeColumn = 0;
	m_HengeFirePit = 0;
	m_HengeRock = 0;
	m_OrbitIndex = 0;
	m_pSentient = 0;
	m_pFauna = NULL;
	m_pFlora = NULL;
	m_Population = (quint32)-1;
	m_Radius100km = 0;
	m_Resources = 0;
	m_RockVAOs = 0;
	m_RotationAngle = 0.0;
	m_SpinAngle = 0;
	m_Surface = 0;
	m_TerrainFrequency = 0;
	m_TerrainPersFactor = 0;
	m_TerrainPersistence = 0;
	m_TerrainXOff = 0;
	m_TerrainYOff = 0;
	m_TerrainWaterFactor = 0;
	m_ThinkRotation = 0;
	m_WaterOffX = 0;
	m_WaterOffY = 0;
	m_WindDir = 1000;	// Starting value is undetermined.
	m_WindForce = -1;	// Starting value is undetermined.
	m_glTexWx = 0;
	m_glTexVolWx = 0;
	m_glTexVolWind = 0;
	m_WxUDays = 0;
	m_WxSPDay = 0;
	m_WxVPDay = 0;
	m_WxStorms = 0;
	m_VolLogRh = 1;
	m_VolWindLo = 0;
	m_VolWindHi = 1;
	m_VolUnderWater = false;
	m_ViewerNear = false;
	m_WxMaxSP = 0;
	m_WxMaxVP = 0;
	m_WxMinSP = 0;
	m_WxMinVP = 0;
	m_WxSPOffset = 0;
	m_WxVPOffset = 0;
	m_glTexFarSurface = 0;
	m_glTexGrass = 0;
	m_glTexNearSurface = 0;
	m_glTexNearValid = false;
	m_ZoneRadius = 0;
}

DaWorldGlobe::~DaWorldGlobe()
{
	delete m_WxStorms;
	/*
#if !defined(QT_NO_DEBUG)
	if(m_Atmosphere.VAO())
		qDebug() << "DaWorldGlobe::~DaWorldGlobe - Atmosphere =" << m_Atmosphere.VAO();
	if(m_NearGlobe.VAO())
		qDebug() << "DaWorldGlobe::~DaWorldGlobe - NearGlobe =" << m_NearGlobe.VAO();
	if(m_AtGlobe.m_Low.VAO())
		qDebug() << "DaWorldGlobe::~DaWorldGlobe - AtGlobe Low =" << m_AtGlobe.m_Low.VAO();
	for(unordered_map<int, AuGLTriVAO, AuTriHash>::const_iterator tvi = m_AtGlobe.m_TriVAOs.begin();
			tvi != m_AtGlobe.m_TriVAOs.end(); tvi++)
	{
		if((*tvi).second.VAO())
			qDebug() << "DaWorldGlobe::~DaWorldGlobe - AtGlobe High" << (*tvi).first << "=" << (*tvi).second.VAO();
	}
	if(m_SeaGlobe.VAO())
		qDebug() << "DaWorldGlobe::~DaWorldGlobe - SeaGlobe =" << m_SeaGlobe.VAO();
	if(m_UnderseaGlobe.VAO())
		qDebug() << "DaWorldGlobe::~DaWorldGlobe - UnderseaGlobe =" << m_UnderseaGlobe.VAO();
#endif
*/
	if(m_FogOfWar)
		delete m_FogOfWar;

	if(m_PlantJobs)
	{
		delete m_PlantJobs;
		m_PlantJobs = 0;
	}

	if(m_FloraVAOsHigh)
	{
		// We must delete the individually allocated vao objects in this array.
		int maxFlora = PLANT_VAOS * AuFloraDNA::Zones * (1 + ZONE_TREES + ZONE_SHRUBS) * ResourceZones();
		AuGLVAO** pvao = m_FloraVAOsHigh;
		for(int flora=0; flora<maxFlora; flora++, pvao++)
			if(*pvao)
				delete *pvao;

		// Now we can delete the array itself.
		delete [] m_FloraVAOsHigh;
	}
	if(m_FloraVAOsFar)
	{
		int maxFlora = PLANT_VAOS * AuFloraDNA::Zones * (1 + ZONE_TREES + ZONE_SHRUBS) * ResourceZones();
		AuGLVAO** pvao = m_FloraVAOsFar;
		for(int flora=0; flora<maxFlora; flora++, pvao++)
			if(*pvao)
				delete *pvao;
		delete [] m_FloraVAOsFar;
	}

	if(m_RockVAOs)
	{
		// We must delete the individually allocated vao objects in this array.
		int maxRocks = DpRock::RockTypes();
		AuGLVAO** pvao = m_RockVAOs;
		for(int rock=0; rock<maxRocks; rock++, pvao++)
			if(*pvao)
				delete *pvao;

		// Now we can delete the array itself.
		delete [] m_RockVAOs;
	}

	if(m_pFauna)
	{
		delete [] m_pFauna;
		m_pFauna = 0;
	}

	if(m_pFlora)
	{
		delete [] m_pFlora;
		m_pFlora = 0;
	}

	if(m_Surface && m_Surface != (QImage*)-1)
		delete m_Surface;
	m_Surface = 0;

	if(m_pSentient)
		delete m_pSentient;

	if(m_Resources)
	{
		delete [] m_Resources;
		m_Resources = 0;
	}
}

DaWorldGlobe::DaWorldGlobe(const DaWorldGlobe &rhs) : DaWorldSphere(rhs)
{
	//qDebug("DaWorldGlobe:: copy constructor id %d", rhs.Id().GetID());
	m_byAtmDensity = rhs.m_byAtmDensity;
	m_AtmType = rhs.m_AtmType;
	m_byWater = rhs.m_byWater;
	m_OrbitIndex = rhs.m_OrbitIndex;
	m_Radius100km = rhs.m_Radius100km;

	rhs.m_GlobeLock.lockForRead();
	m_AtmColor = rhs.m_AtmColor;
	m_Population = rhs.m_Population;
	if(rhs.m_pSentient)
		m_pSentient = new AuSpecies(*rhs.m_pSentient);
	else
		m_pSentient = 0;

	if(rhs.m_pFauna)
	{
		m_pFauna = new DePlanetFauna[ResourceZones()];
		for(int rz=0; rz<ResourceZones(); rz++)
			m_pFauna[rz] = rhs.m_pFauna[rz];
	}
	else
		m_pFauna = 0;

	if(rhs.m_pFlora)
	{
		m_pFlora = new DePlanetFlora[ResourceZones()];
		for(int rz=0; rz<ResourceZones(); rz++)
			m_pFlora[rz] = rhs.m_pFlora[rz];
	}
	else
		m_pFlora = 0;
	m_tmFloraChange = rhs.m_tmFloraChange;

	if(rhs.m_FogOfWar)
		m_FogOfWar = new AuFogOfWar(*rhs.m_FogOfWar);
	else
		m_FogOfWar = new AuFogOfWar;

	m_RotationAngle = rhs.m_RotationAngle;
	m_SpinAngle = rhs.m_SpinAngle;
	m_SpinAxis = rhs.m_SpinAxis;
	m_TerrainFrequency = rhs.m_TerrainFrequency;
	m_TerrainPersFactor = rhs.m_TerrainPersFactor;
	m_TerrainPersistence = rhs.m_TerrainPersistence;
	m_TerrainXOff = rhs.m_TerrainXOff;
	m_TerrainYOff = rhs.m_TerrainYOff;
	m_TerrainWaterFactor = rhs.m_TerrainWaterFactor;
	m_ThinkRotation = 0;	// Do not copy Think variables.
	m_ZoneRadius = rhs.m_ZoneRadius;
	rhs.m_GlobeLock.unlock();

	rhs.m_ResourcesLock.lockForRead();
	if(rhs.m_Resources)
	{
		m_Resources = new AuZoneResource[ResourceZones()];
		for(int rz=0; rz<ResourceZones(); rz++)
			m_Resources[rz] = rhs.m_Resources[rz];
	}
	else
		m_Resources = 0;
	rhs.m_ResourcesLock.unlock();

	m_Atmosphere = AuGLVAO();
	m_FloraVAOsHigh = 0;
	m_FloraVAOsFar = 0;
	m_PlantJobs = 0;
	m_WxFogTime = 0;
	m_WxFogLat = 0.f;
	m_WxFogLon = 0.f;
	m_WxFogKind = 0;
	m_WxFogAmount = 0.f;
	m_WxFogBoost = 0.f;
	for(int c=0; c<3; c++)
		m_WxFogColor[c] = 0.f;
	m_FloraGen = 0;
	m_FloraJobGen = 0;
	m_FloraJobPending = false;
	m_NearGlobe = AuGLVAO();
	m_RockVAOs = 0;
	m_SeaGlobe = AuGLVAO();
	m_SeaPatches = AuSeaPatches();
	m_UnderseaGlobe = AuGLVAO();
	if(rhs.m_Surface && rhs.m_Surface != (QImage*)-1)
		m_Surface = new QImage(*rhs.m_Surface);
	else
		m_Surface = 0;
	m_WaterOffX = rhs.m_WaterOffX;
	m_WaterOffY = rhs.m_WaterOffY;
	m_WindDir = rhs.m_WindDir;
	m_WindForce = rhs.m_WindForce;
	m_Wx = rhs.m_Wx;
	m_glTexWx = 0;
	m_glTexVolWx = 0;
	m_glTexVolWind = 0;
	m_WxUDays = 0;
	m_WxSPDay = 0;
	m_WxVPDay = 0;
	m_WxStorms = 0;
	m_VolLogRh = 1;
	m_VolWindLo = 0;
	m_VolWindHi = 1;
	m_VolUnderWater = false;
	m_ViewerNear = false;
	m_WxMaxSP = rhs.m_WxMaxSP;
	m_WxMaxVP = rhs.m_WxMaxVP;
	m_WxMinSP = rhs.m_WxMinSP;
	m_WxMinVP = rhs.m_WxMinVP;
	m_WxSPOffset = rhs.m_WxSPOffset;
	m_WxVPOffset = rhs.m_WxVPOffset;
	m_glTexFarSurface = 0;
	m_glTexGrass = 0;
	m_glTexNearSurface = 0;
	m_glTexNearValid = false;
	m_HengeColumn = 0;
	m_HengeFirePit = 0;
	m_HengeRock = 0;
}

// Transmit updates to this atom to a client.
// 'tmLastRefresh' is the last time the client received an update.
void DaWorldGlobe::TxUpdate(QDataStream& toClient, const AuTime& tmLastUpdate, const AuElapsedTimer& lastTx,
		const DaPerson& sceneAtom)
{
	DaWorldSphere::TxUpdate(toClient, tmLastUpdate, lastTx, sceneAtom);

	quint8 hasWhat = 0;
	if(lastTx.IsNull())
		hasWhat |= 0x01;
	if(lastTx.IsNull() || GeologyChangeTime() >= lastTx)
		hasWhat |= 0x03;	// Include terrain info too. This doesn't happen much.

	// Client does not receive the base here bit, doesn't need it.
	if(BdHere())
		hasWhat |= 0x40;
	if(HQHere())
		hasWhat |= 0x80;

	AuId sceneId(sceneAtom.Id());
	quint32 empireId = sceneAtom.EmpireId();

	m_GlobeLock.lockForRead();
	if(lastTx.IsNull() || m_FogOfWar->HasChanged(sceneId, empireId, lastTx))
		hasWhat |= 0x04;
	if(m_pSentient)
		hasWhat |= 0x08;
	if(tmLastUpdate.IsNull() || (!m_tmFloraChange.IsNull() && m_tmFloraChange >= tmLastUpdate))
		hasWhat |= 0x10;
	m_GlobeLock.unlock();

	m_LLLock.lockForRead();
	if(tmLastUpdate.IsNull() || (!m_ClaimTime.IsNull() && m_ClaimTime >= tmLastUpdate))
		hasWhat |= 0x20;
	m_LLLock.unlock();

	toClient << hasWhat;

	if(hasWhat & 0x01)
	{
		toClient << m_Radius100km;
		toClient << (quint8)m_AtmType;
		toClient << m_byAtmDensity;
		toClient << m_byWater;
		toClient << m_OrbitIndex;
		//toClient << m_RotationAngle;
		//toClient << m_SpinAngle;
		//toClient << m_SpinAxis;
		m_GlobeLock.lockForRead();
		toClient << m_TerrainFrequency;
		toClient << m_TerrainPersFactor;
		toClient << m_TerrainPersistence;
		toClient << m_TerrainXOff;
		toClient << m_TerrainYOff;
		toClient << m_TerrainWaterFactor;
		m_GlobeLock.unlock();
	}

	if(hasWhat & 0x02)
	{
		toClient << LockGeologicalFeatures();
		UnlockGeologicalFeatures();
	}

	if(hasWhat & 0x04)
	{
		m_GlobeLock.lockForRead();
		m_FogOfWar->Tx(toClient, sceneId, empireId);
		m_GlobeLock.unlock();
	}

	if(hasWhat & 0x08)
	{
		m_GlobeLock.lockForRead();
		toClient << *m_pSentient;
		m_GlobeLock.unlock();
	}

	if(hasWhat & 0x10)
	{
		// This allows for farm and orchard plants in harsh environments.
		m_GlobeLock.lockForRead();
		Q_ASSERT(m_pFlora);
		for(int rz=0; rz<ResourceZones(); rz++)
			m_pFlora[rz].TxUpdate(toClient);
		m_tmFloraChange >> toClient;
		m_GlobeLock.unlock();
	}

	if(hasWhat & 0x20)
	{
		m_LLLock.lockForRead();
		toClient << m_ClaimAtLL;
		toClient << m_ClaimEmpire;
		m_LLLock.unlock();
	}
}

// Receive updates to this atom from a server.
void DaWorldGlobe::RxUpdate(QDataStream& fromServer, bool isFirstUpdate)
{
	DaWorldSphere::RxUpdate(fromServer, isFirstUpdate);

	bool dirtyIrrigCache = false;
	quint8 hasWhat;
	fromServer >> hasWhat;
	if(hasWhat & 0x01)
	{
		fromServer >> m_Radius100km;
		quint8 ui8;
		fromServer >> ui8;
		m_AtmType = (ATMTYPE)ui8;
		fromServer >> m_byAtmDensity;
		fromServer >> m_byWater;
		fromServer >> m_OrbitIndex;
		//fromServer >> m_RotationAngle;
		//fromServer >> m_SpinAngle;
		//fromServer >> m_SpinAxis;

		fromServer >> m_TerrainFrequency;
		fromServer >> m_TerrainPersFactor;
		fromServer >> m_TerrainPersistence;
		fromServer >> m_TerrainXOff;
		fromServer >> m_TerrainYOff;
		fromServer >> m_TerrainWaterFactor;
	}

	if(hasWhat & 0x02)
	{
		//qDebug() << "DaWorldGlobe::RxUpdate" << Id() << Name() << "geological features";
		fromServer >> LockGeologicalFeaturesForWrite();
		UnlockGeologicalFeatures();
		InvalidateHengePresence();
		//DumpGeo();
		dirtyIrrigCache = true;
	}

	if(hasWhat & 0x04)
	{
		m_GlobeLock.lockForWrite();
		m_FogOfWar->Rx(fromServer);
		m_GlobeLock.unlock();
	}

	if(hasWhat & 0x08)
	{
		if(!m_pSentient)
			m_pSentient = new AuSpecies;
		fromServer >> *m_pSentient;
	}

	if(hasWhat & 0x10)
	{
		if(m_PlantJobs)
			m_PlantJobs->WaitAll();
		// This allows for farm and orchard plants in harsh environments.
		if(!m_pFlora)
			m_pFlora = new DePlanetFlora[ResourceZones()];
		for(int rz=0; rz<ResourceZones(); rz++)
			m_pFlora[rz].RxUpdate(fromServer);
		m_tmFloraChange << fromServer;
	}

	if(hasWhat & 0x20)
	{
		m_LLLock.lockForWrite();
		fromServer >> m_ClaimAtLL;
		fromServer >> m_ClaimEmpire;
		m_LLLock.unlock();
	}

	// Client does not receive the base here bit, doesn't need it.
	m_BdBits = 0;
	if(hasWhat & 0x40)
		m_BdBits |= 0x04;
	if(hasWhat & 0x80)
		m_BdBits |= 0x10;

	if(dirtyIrrigCache)
		UpdateIrrigationCache();

	const DaSolarSystem* system = FindParentSolarSystem();
	if(system && system->GenHab() == HABITABLE_HomeWorld && IsSuitableHomePlanet() &&
			system->FindHabitableWorld(HABITABLE_HomeWorld) == this)
		FloraGen::SetEarthSeed(GenSeed());
}

// Refresh data from valid counterpart.
bool DaWorldGlobe::Refresh(DaAtom* pAtom, AuAtomRenderInfo* ari)
{
	DaWorldSphere::Refresh(pAtom, ari);

	const DaWorldGlobe* pA = (const DaWorldGlobe*)pAtom;
	m_byAtmDensity = pA->m_byAtmDensity;
	m_AtmType = pA->m_AtmType;
	m_Radius100km = pA->m_Radius100km;
	m_byWater = pA->m_byWater;
	m_OrbitIndex = pA->m_OrbitIndex;
	m_BdBits = pA->m_BdBits;

	pA->m_GlobeLock.lockForRead();
	m_GlobeLock.lockForWrite();

	m_TerrainFrequency = pA->m_TerrainFrequency;
	m_TerrainPersFactor = pA->m_TerrainPersFactor;
	m_TerrainPersistence = pA->m_TerrainPersistence;
	m_TerrainXOff = pA->m_TerrainXOff;
	m_TerrainYOff = pA->m_TerrainYOff;
	m_TerrainWaterFactor = pA->m_TerrainWaterFactor;
	//m_Resources = pA->m_Resources;
	//m_RotationAngle = pA->m_RotationAngle;
	//m_SpinAngle = pA->m_SpinAngle
	//m_SpinAxis = pA->m_SpinAxis
	delete m_FogOfWar;
	m_FogOfWar = new AuFogOfWar(*pA->m_FogOfWar);

	// Let's try following the same logic the vegetation uses.
	// If this atom has DNA data and the refresh atom has DNA
	// data then update the DNA data. Otherwise leave it alone.
	if(m_pSentient && pA->m_pSentient)
		*m_pSentient = *pA->m_pSentient;
	else if(!m_pSentient && pA->m_pSentient)
		m_pSentient = new AuSpecies(*pA->m_pSentient);
	else if(m_pSentient && !pA->m_pSentient)
	{
		delete m_pSentient;
		m_pSentient = 0;
	}

	// m_pFlora data
	if(m_tmFloraChange != pA->m_tmFloraChange)
	{
		bool same = m_pFlora && pA->m_pFlora;
		for(int rz=0; same && rz<ResourceZones(); rz++)
			same = m_pFlora[rz] == pA->m_pFlora[rz];
		if(same)
		{
			m_tmFloraChange = pA->m_tmFloraChange;
			if(ari)
				AuPlantStats::Get().sameFlora++;
		}
		else
		{
			// Delete flora device objects before the flora time changes; it's part of the cache file name.
			if(ari)
				DeleteFloraDeviceObjects(*ari->re, ari->mm);

			if(!m_pFlora)
				m_pFlora = new DePlanetFlora[ResourceZones()];
			for(int rz=0; rz<ResourceZones(); rz++)
				m_pFlora[rz] = pA->m_pFlora[rz];

			m_tmFloraChange = pA->m_tmFloraChange;
		}
	}

	m_GlobeLock.unlock();
	pA->m_GlobeLock.unlock();

	// We do not refresh animal encounter tables due to the volume of data. The client
	// doesn't need the info anyway. The animal encounter tables are only used by the
	// server. If an animal appears, it will show up in the scene.

	return false;
}

DaAtom* DaWorldGlobe::Clone() const
{
	return new DaWorldGlobe(*this);
}

void DaWorldGlobe::Create(BODY_TYPE type, HABITABILITY hab, const AuDice& Cdice, double orbitRadius, ORBITZONE orbitZone,
		quint8 orbitIndex)
{
	m_OrbitIndex = orbitIndex;
	AuDice dice(Cdice);
	DaWorldSphere::Create(orbitRadius, orbitZone);
	switch(type)
	{
	case BODY_Planet:
	default:
		CreatePlanet(hab, dice);
		dice.Random();
		break;
	case BODY_Titan:
		CreateTitan(hab, dice);
		dice.Random();
		break;
	case BODY_Moon:
		CreateMoon(dice);	// Could create a titan, about 1:90 chance.
		dice.Random();
		break;
	case BODY_Planetoid:
		CreateAsteroidBelt(dice, orbitIndex);
		dice.Random();
		break;
	}
	CreateGeologicalFeatures(dice);
}

void DaWorldGlobe::CreateForScan(int type, HABITABILITY hab, const AuDice& Cdice, double orbitRadius, ORBITZONE orbitZone,
		quint8 orbitIndex)
{
	m_OrbitIndex = orbitIndex;
	AuDice dice(Cdice);
	DaWorldSphere::CreateForScan(orbitRadius, orbitZone);
	switch(type)
	{
	case BODY_Planet:
	default:
		CreatePlanet(hab, dice);
		dice.Random();
		break;
	case BODY_Titan:
		CreateTitan(hab, dice);
		dice.Random();
		break;
	case BODY_Moon:
		CreateMoon(dice);	// Could create a titan, about 1:90 chance.
		dice.Random();
		break;
	case BODY_Planetoid:
		CreateAsteroidBelt(dice, orbitIndex);
		dice.Random();
		break;
	}
	CreateGeologicalFeatures(dice);
}

QString DaWorldGlobe::DefaultName(const QString& solarSystemName) const
{
	// The name is empty so do the work to build the name.
	const DaStar* pstar = FindParentStarInEnv();
	if(!pstar)
		return StringId();

	// Develop a name based on this planets position in the solarsystem.

	// What is the star's position in the solar system.
	int istar = pstar->StarNumber();
	const char *squal;
	switch(istar)
	{
	case -1:
	default:
		squal = "";
		break;
	case 0:
		squal = " Alpha";
		break;
	case 1:
		squal = " Beta";
		break;
	case 2:
		squal = " Gamma";
		break;
	}

	// Get orbit radius so I can determine which position I hold around my parent.
	int ipos = 0;
	double myrad = OrbitRadius();
	QChar satorbit;
	int orbitIndex;
	if(IsSatellite())
	{
		const DaWorld* planet = (const DaWorld*)Parent();

		DaAtomList almoons;
		planet->ListPlanets(almoons);
		for(DaAtomList::const_iterator it = almoons.begin(); it != almoons.end(); it++)
		{
			DaWorld *pb = (DaWorld*)(*it);
			if(pb->OrbitRadius() < myrad - (FeetPerMoonOrbit()/2.0))
				ipos++;
		}

		// Moon designator.
		satorbit = QChar('a' + ipos);

		// Use parent's orbit radius and index for planet designation.
		myrad = planet->OrbitRadius();
		orbitIndex = planet->OrbitIndex();
	}
	else
		orbitIndex = m_OrbitIndex;

	// Determine which orbit position I am holding around my parent star.
	ipos = 0;
	DaAtomList alplanets;
	pstar->ListPlanets(alplanets);
	for(DaAtomList::const_iterator it = alplanets.begin(); it != alplanets.end(); it++)
	{
		const DaWorld *pb = (const DaWorld*)(*it);
		if(pb->OrbitRadius() < myrad - (FeetPerOrbit()/2.0))
			ipos++;
	}
	ipos += orbitIndex;
	if(satorbit != QChar())
		return solarSystemName + squal + " " + RomanNumber(ipos+1) + satorbit;
	else
		return solarSystemName + squal + " " + RomanNumber(ipos+1);
}

bool DaWorldGlobe::CustomWorldPosition(int& star, int& planet, int& moon) const
{
	const DaStar* pstar = FindParentStarInEnv();
	if(!pstar)
		return false;
	star = MAX(pstar->StarNumber(), 0);
	moon = 0;
	double myrad = OrbitRadius();
	int orbitIndex;
	if(IsSatellite())
	{
		const DaWorld* parentWorld = dynamic_cast<const DaWorld*>(Parent());
		if(!parentWorld)
			return false;
		DaAtomList almoons;
		parentWorld->ListPlanets(almoons);
		int ipos = 0;
		for(DaAtomList::const_iterator it = almoons.begin(); it != almoons.end(); it++)
		{
			const DaWorld* pb = dynamic_cast<const DaWorld*>(*it);
			if(pb && pb->OrbitRadius() < myrad - (FeetPerMoonOrbit()/2.0))
				ipos++;
		}
		moon = ipos + 1;
		myrad = parentWorld->OrbitRadius();
		orbitIndex = parentWorld->OrbitIndex();
	}
	else
		orbitIndex = m_OrbitIndex;
	int ipos = 0;
	DaAtomList alplanets;
	pstar->ListPlanets(alplanets);
	for(DaAtomList::const_iterator it = alplanets.begin(); it != alplanets.end(); it++)
	{
		const DaWorld* pb = dynamic_cast<const DaWorld*>(*it);
		if(pb && pb->OrbitRadius() < myrad - (FeetPerOrbit()/2.0))
			ipos++;
	}
	planet = ipos + orbitIndex + 1;
	return true;
}

void DaWorldGlobe::ApplyCustomWorld(const QString& systemCatalogName, bool habitableSlot)
{
	if(!AuCustomWorlds::HasAny())
		return;
	const BODY_TYPE body = BodyType();
	if(body != BODY_Planet && body != BODY_Moon && body != BODY_Titan)
		return;
	int star, planet, moon;
	if(!CustomWorldPosition(star, planet, moon))
		return;
	if(habitableSlot && AuCustomWorlds::TagOf(m_TerrainWaterFactor))
		return;
	const AuCustomWorld* cw = habitableSlot ?
			AuCustomWorlds::Match(systemCatalogName, star, AuCustomWorld::HabitablePlanet, 0) :
			AuCustomWorlds::Match(systemCatalogName, star, planet, moon);
	if(!cw && habitableSlot && star)
		cw = AuCustomWorlds::Match(systemCatalogName, 0, AuCustomWorld::HabitablePlanet, 0);
	if(!cw)
		return;
	AuDice dice(cw->m_Seed ? cw->m_Seed : (quint32)cw->m_Tag*2654435761u);

	m_GlobeLock.lockForWrite();
	if(habitableSlot)
		m_OrbitZone = OZONE_Habitable;
	if(cw->m_RadiusKm > 0)
		m_Radius100km = (quint8)MAX(MIN(255, (cw->m_RadiusKm + 50)/100), 1);
	if(cw->m_AtmDensity >= 0)
		m_byAtmDensity = (quint8)cw->m_AtmDensity;
	if(cw->m_AtmType >= 0)
		m_AtmType = (ATMTYPE)cw->m_AtmType;
	if(cw->m_Water >= 0)
		m_byWater = (qint8)cw->m_Water;
	m_GlobeLock.unlock();
	if(cw->m_RadiusKm > 0 || cw->m_Water >= 0 || cw->m_Seed)
		CreateTerrainData(dice);
	dice.Random();
	if(cw->m_RadiusKm > 0)
	{
		m_GlobeLock.lockForWrite();
		if(m_PlantJobs)
			m_PlantJobs->WaitAll();
		if(!m_pFlora)
			m_pFlora = new DePlanetFlora[ResourceZones()];
		AuDice fdice(dice);
		for(int rz=0; rz<ResourceZones(); rz++)
		{
			m_pFlora[rz].Init(m_Radius100km, fdice);
			fdice.Random();
		}
		m_GlobeLock.unlock();
	}
	dice.Random();
	if(CanHaveFauna())
		InitAnimalEncounterTable(dice);
	dice.Random();

	m_GlobeLock.lockForWrite();
	m_TerrainWaterFactor = -(float)cw->m_Tag;
	m_GlobeLock.unlock();

	{
		AuGeologicalFeatures& geof = LockGeologicalFeaturesForWrite();
		qDeleteAll(geof);
		geof.clear();
		UnlockGeologicalFeatures();
	}
	if(cw->m_RandomFeatures)
		CreateGeologicalFeatures(dice);
	dice.Random();
	double deg = PI/180., fm = FeetPerMeter();
	AuGeologicalFeatures& geof = LockGeologicalFeaturesForWrite();
	for(QList<AuCustomWorld::Feature>::const_iterator fi = cw->m_Features.cbegin(); fi != cw->m_Features.cend(); fi++)
	{
		const AuCustomWorld::Feature& f = *fi;
		const AuGlobeLLF ll((float)(f.m_LonDeg*deg), (float)(f.m_LatDeg*deg));
		AuGeologicalFeature* g = 0;
		if(f.m_Type == "crater")
			g = new AuGeoCrater((float)(f.m_RadiusKm*1000*fm), (float)(f.m_HeightM*fm), (float)(f.m_FloorM*fm), ll);
		else if(f.m_Type == "mesa")
			g = new AuGeoMesa((float)(f.m_RadiusKm*1000*fm), (float)(f.m_FloorM*fm), ll);
		else if(f.m_Type == "volcano")
			g = new AuGeoVolcano((float)(f.m_RadiusKm*1000*fm), (float)(f.m_HeightM*fm), ll);
		else if(f.m_Type == "vent")
			g = new AuGeoVent((float)(f.m_RadiusKm*1000*fm), (float)(f.m_HeightM*fm), ll);
		else if(f.m_Type == "valley")
			g = new AuGeoValley((float)(f.m_WidthKm*1000*fm), (float)(f.m_FloorM*fm), ll,
					AuGlobeLLF((float)(f.m_ToLonDeg*deg), (float)(f.m_ToLatDeg*deg)));
		else if(f.m_Type == "landform")
		{
			AuGeoLandform* lf = new AuGeoLandform(AuCustomWorlds::LandformKind(f.m_Kind));
			lf->CustomInit(*this, AuDice(dice.Random()), geof, ll, f.m_Scale, f.m_AngleDeg >= 0 ? f.m_AngleDeg*deg : -1.);
			g = lf;
		}
		else
			qWarning() << "custom worlds:" << cw->m_Key << "unknown feature type" << f.m_Type;
		if(g)
			geof.append(g);
	}
	UnlockGeologicalFeatures();
}

void DaWorldGlobe::ApplyCustomName()
{
	int tag = AuCustomWorlds::TagOf(m_TerrainWaterFactor);
	const AuCustomWorld* cw = tag ? AuCustomWorlds::ByTag(tag) : 0;
	if(cw && !cw->m_Name.isEmpty())
		SetCustomName(cw->m_Name);
}

// Report a longer description of this Atom for examination purposes.
QString DaWorldGlobe::Description() const
{
	QString desc;

	// Planet nature and size.
	desc += BodyTypeName();

	// Include diameter...
	double dia = FROUND(SeaLevelRadius() * 2. / FeetPerMeter(), 100);
	QString sdia = QString(tr(" %L1m dia")).arg(dia);			//...in meters.
	desc += sdia;

	// Parent star name
	const DaStar* star = FindParentStarInEnv();
	if(star)
		desc += tr(", %1").arg(star->Name());

	// Orbit zone around parent star
	const QString ozones[] =
	{
		tr("Inferno zone"),
		tr("Inner zone"),
		tr("Habitable zone"),
		tr("Outer zone"),
		tr("Frigid zone"),
		tr("Deep space"),
		tr("Penumbral zone")
	};
	desc += tr(", %1").arg(ozones[(int)OrbitZone()]);

	return desc;
}

void DaWorldGlobe::CreatePlanet(HABITABILITY hab, const AuDice& Cdice)
{
	AuDice dice(Cdice);
	switch(hab)
	{
	case HABITABLE_Unspecified:
	case HABITABLE_System:
		// Size in 100's of km in diameter.
		m_Radius100km = dice.Roll(2,50,28);	// Range is 30 to 128.
		if(g_Au.m_LogMessages & LOG_AtomCreate)
			qDebug("DaWorldGlobe::CreatePlanet Random hab %d radius %dkm", hab, m_Radius100km*100);
		break;

	case HABITABLE_HomeWorld:
		// Size in 100's of km in radius.
		m_Radius100km = dice.Roll(2,11,52);	// Home planets are always size 54 to 74. RadiusStandard100km() +|- 10.
		if(g_Au.m_LogMessages & LOG_AtomCreate)
			qDebug("DaWorldGlobe::CreatePlanet HomeWorld hab %d radius %dkm", hab, m_Radius100km*100);
		break;

	case HABITABLE_Ringworld:
	case HABITABLE_EmptySystem:
		Q_ASSERT(false);
		break;
	}

	if(const DaStarWorldRules* rules = DaStar::GenRules())
		if(rules->m_SmallWorlds)
			m_Radius100km = 30 + (m_Radius100km - 30)/4;

	CreateEnvironment(hab, dice);
	dice.Random();

	CreateTerrainData(dice);			// Create the 3D terrain data.
	dice.Random();

	// All bodies that could have cities on them must have plant DNA so the farms and orchards can make plants.
	m_GlobeLock.lockForWrite();
	if(m_PlantJobs)
		m_PlantJobs->WaitAll();
	if(!m_pFlora)
		m_pFlora = new DePlanetFlora[ResourceZones()];
	for(int rz=0; rz<ResourceZones(); rz++)
	{
		m_pFlora[rz].Init(m_Radius100km, dice);
		dice.Random();
	}
	m_GlobeLock.unlock();

	// Create animal encounter tables.
	if(CanHaveFauna())
		InitAnimalEncounterTable(dice);
}

void DaWorldGlobe::CreateTitan(HABITABILITY hab, const AuDice& Cdice)
{
	AuDice dice(Cdice);
	switch(hab)
	{
	case HABITABLE_Unspecified:
	case HABITABLE_System:
		// Size in 100's of km in diameter.
		m_Radius100km = dice.Roll(2,36,27);	// Range is 29 to 99.
		if(g_Au.m_LogMessages & LOG_AtomCreate)
			qDebug("DaWorldGlobe::CreatePlanet Random hab %d radius %dkm", hab, m_Radius100km*100);
		break;

	case HABITABLE_HomeWorld:
		// Size in 100's of km in radius.
		m_Radius100km = dice.Roll(2,11,52);	// Home planets are always size 54 to 74. RadiusStandard100km() +|- 10.
		if(g_Au.m_LogMessages & LOG_AtomCreate)
			qDebug("DaWorldGlobe::CreatePlanet HomeWorld hab %d radius %dkm", hab, m_Radius100km*100);
		break;

	case HABITABLE_Ringworld:
	case HABITABLE_EmptySystem:
		Q_ASSERT(false);
		break;
	}

	CreateEnvironment(hab, dice);
	dice.Random();

	CreateTerrainData(dice);			// Create the 3D terrain data.
	dice.Random();

	// All bodies that could have cities on them must have plant DNA so the farms and orchards can make plants.
	m_GlobeLock.lockForWrite();
	if(m_PlantJobs)
		m_PlantJobs->WaitAll();
	if(!m_pFlora)
		m_pFlora = new DePlanetFlora[ResourceZones()];
	for(int rz=0; rz<ResourceZones(); rz++)
	{
		m_pFlora[rz].Init(m_Radius100km, dice);
		dice.Random();
	}
	m_GlobeLock.unlock();

	// Create animal encounter tables.
	if(CanHaveFauna())
		InitAnimalEncounterTable(dice);
}

// Finish creation of this body as a moon.
void DaWorldGlobe::CreateMoon(const AuDice& Cdice)
{
	AuDice dice(Cdice);
	int iroll = dice.Roll(2, 6);
	if(iroll >= 9)
		m_Radius100km = 10;				// Smaller moon (sometimes)
	else
		m_Radius100km = 20;				// Larger moon (usually)
	m_Radius100km += dice.Roll(1,10,-1);	// Add 0 to 9. If the result is 29, I become a titan.
	if(CanHaveAtmosphere())
	{
		CreateEnvironment(HABITABLE_Unspecified, dice);
		dice.Random();
	}
	else
	{
		m_byAtmDensity = 0;					// No atmosphere.
		m_AtmType = ATMTYPE_Standard;
		m_byWater = 0;						// No water.
	}

	CreateTerrainData(dice);				// Create the 3D terrain data.
	dice.Random();

	// All bodies that could have cities on them must have plant DNA so the farms and orchards can make plants.
	m_GlobeLock.lockForWrite();
	if(m_PlantJobs)
		m_PlantJobs->WaitAll();
	if(!m_pFlora)
		m_pFlora = new DePlanetFlora[ResourceZones()];
	for(int rz=0; rz<ResourceZones(); rz++)
	{
		m_pFlora[rz].Init(m_Radius100km, dice);
		dice.Random();
	}
	m_GlobeLock.unlock();

	// Create animal encounter tables.
	if(CanHaveFauna())
		InitAnimalEncounterTable(dice);
}

void DaWorldGlobe::CreateAsteroidBelt(const AuDice& Cdice, quint8 orbitIndex)
{
	AuDice dice(Cdice);
	m_Radius100km += dice.Roll(2,2,6-(orbitIndex+1)/2);	// Primary belt planetoid size is 8 to 10. Then 7-9, 7-9, 6-8, 6-8.
	if(m_Radius100km > 9)
		m_Radius100km = 9;					// Largest planetoid is 9. 10 is a small moon.
	else if(m_Radius100km < 6)
		m_Radius100km = 6;					// 5 proved to be too small.
	m_byAtmDensity = 0;						// No atmosphere.
	m_AtmType = ATMTYPE_Standard;
	m_byWater = 0;							// No water.

	CreateTerrainData(dice);				// Create the 3D terrain data.
	dice.Random();

	// All bodies that could have cities on them must have plant DNA so the farms and orchards can make plants.
	m_GlobeLock.lockForWrite();
	if(m_PlantJobs)
		m_PlantJobs->WaitAll();
	if(!m_pFlora)
		m_pFlora = new DePlanetFlora[ResourceZones()];
	for(int rz=0; rz<ResourceZones(); rz++)
	{
		m_pFlora[rz].Init(m_Radius100km, dice);
		dice.Random();
	}
	m_GlobeLock.unlock();
}

void DaWorldGlobe::CreateEnvironment(HABITABILITY hab, const AuDice& Cdice)
{
	AuDice dice(Cdice);
	int iroll;
	switch(hab)
	{
	case HABITABLE_Unspecified:
		{
			// Determine atmosphere density: 0-100.
			int atmDensity;
			do
			{
				atmDensity = dice.Roll(2, 6, (m_Radius100km - RadiusStandard100km())/10);
				// Generate a ones digit also after the multiply.
				atmDensity = (atmDensity*10) + dice.Roll(1, 10, -1);
			}
			while(atmDensity < 0 || atmDensity > 100);
			m_byAtmDensity = atmDensity;

			// Determine atmosphere type, leaning toward standard.
			ATMTYPE atmTable[] =
			{
				ATMTYPE_Insidious,
				ATMTYPE_Corrosive,
				ATMTYPE_Exotic,
				ATMTYPE_Tainted,
				ATMTYPE_Standard,
				ATMTYPE_Standard,
				ATMTYPE_Standard,
				ATMTYPE_Tainted,
				ATMTYPE_Exotic,
				ATMTYPE_Corrosive,
				ATMTYPE_Insidious,
			};
			iroll = dice.Roll(2, 6, -2);
			m_AtmType = atmTable[iroll];

			// Calculate water percentage. 0 to 100
			do
			{
				m_byWater = dice.Roll(2, 6, (m_Radius100km - RadiusStandard100km() + 10)/10);
				if(m_byAtmDensity <= 20 || m_AtmType > ATMTYPE_Exotic)
					m_byWater -= 4;
				// Generate a ones digit also after the multiply.
				m_byWater = (m_byWater*10) + dice.Roll(1, 10, -1);
			}
			while(m_byWater < 0 || m_byWater > 100);
		}
		break;

	case HABITABLE_System:
		{
			// Determine atmosphere density: 15-85.
			int atmDensity;
			do
			{
				atmDensity = dice.Roll(2, 6, (m_Radius100km - RadiusStandard100km())/10);
				// Generate a ones digit also after the multiply.
				atmDensity = (atmDensity*10) + dice.Roll(1, 10, -1);
			}
			while(atmDensity < 15 || atmDensity > 85);
			m_byAtmDensity = atmDensity;

			// Determine atmosphere type.
			// A habitable world has Standard or Tainted atmosphere.
			iroll = dice.Roll(2, 6);
			if(iroll <= 8)
				m_AtmType = ATMTYPE_Standard;
			else
				m_AtmType = ATMTYPE_Tainted;

			// Calculate water percentage. 10 to 90
			do
			{
				m_byWater = dice.Roll(2, 6, (m_Radius100km - RadiusStandard100km() + 10)/10);
				if(m_byAtmDensity <= 20)
					m_byWater -= 4;
				// Generate a ones digit also after the multiply.
				m_byWater = (m_byWater*10) + dice.Roll(1, 10, -1);
			}
			while(m_byWater < 10 || m_byWater > 90);
		}
		break;

	case HABITABLE_HomeWorld:
		{
			// Home planets always get density 40 - 70;
			int atmDensity;
			do
			{
				atmDensity = dice.Roll(2, 6, (m_Radius100km - RadiusStandard100km())/10);
				// Generate a ones digit also after the multiply.
				atmDensity = (atmDensity*10) + dice.Roll(1, 10, -1);
			}
			while(atmDensity < 40 || atmDensity > 70);
			m_byAtmDensity = atmDensity;

			// Determine atmosphere type.
			// Home planets always get Standard, which is breathable without
			// equipment if density is 15-85.
			m_AtmType = ATMTYPE_Standard;

			// Calculate water percentage. 20 to 80
			do
			{
				m_byWater = dice.Roll(2, 6, (m_Radius100km - RadiusStandard100km() + 10)/10);
				if(m_byAtmDensity <= 20)
					m_byWater -= 4;
				// Generate a ones digit also after the multiply.
				m_byWater = (m_byWater*10) + dice.Roll(1, 10, -1);
			}
			while(m_byWater < 20 || m_byWater > 80);
			//m_Radius100km = RadiusStandard100km();	// Earth is 6,371km in radius
			//m_AtmType = ATMTYPE_Standard;	// Earth
			//m_byWater = 71;	// Earth
		}
		break;

	case HABITABLE_Ringworld:
	case HABITABLE_EmptySystem:
		Q_ASSERT(false);
		break;
	}

	if(OrbitZone() == OZONE_Penumbral)
	{
		m_byAtmDensity = 0;
		m_AtmType = ATMTYPE_Standard;
	}

	if(const DaStarWorldRules* rules = DaStar::GenRules())
	{
		AuDice rdice(dice);
		rdice.Random();
		if(rules->m_Airless)
		{
			m_byAtmDensity = 0;
			m_AtmType = ATMTYPE_Standard;
		}
		else if(rules->m_Lifeless && m_byAtmDensity > 0)
			m_AtmType = rdice.Roll(1,2) == 1 ? ATMTYPE_Corrosive : ATMTYPE_Insidious;
		else if(rules->m_NoBreathable && m_AtmType <= ATMTYPE_Tainted)
			m_AtmType = rdice.Roll(1,2) == 1 ? ATMTYPE_Exotic : ATMTYPE_Corrosive;
	}
}

void DaWorldGlobe::InitAnimalEncounterTable(const AuDice& Cdice)
{
	AuDice dice(Cdice);
	ORBITZONE orbitZone = OrbitZone();
	quint8 atmDensity = m_byAtmDensity;
	quint8 waterPercent = Hydrographics();
	quint16 radius100km = Radius100km();

	m_GlobeLock.lockForWrite();
	if(m_pFauna)
		delete [] m_pFauna;
	m_pFauna = new DePlanetFauna[ResourceZones()];
	for(int rz=0; rz<ResourceZones(); rz++)
	{
		m_pFauna[rz].InitGlobe(orbitZone, atmDensity, waterPercent, radius100km, dice);
		dice.Random();
	}
	m_GlobeLock.unlock();
}

static bool s_VolOverhead = false;

void DaWorldGlobe::RenderEnvironmentObject(const AuMatrix4x4& projection, AuAtomRenderInfo& ari, AuModelMatrixHash& rmod,
		const DaPerson* sceneAtom, AuRenderLastMap& renderLast, RENDERPASS pass, DaAtomList& shadSc, DaAtomList& shadScFog,
		DaAtomList& shadScGlobe, DaAtomList& shadScGlobeFog, DaAtomList& shadScRingworld, DaAtomList& shadScRingworldFog)
{
	if(pass != PASS_Far && IsAsteroidBeltPrimary())
		RenderBeltRocks(projection, rmod.Matrix(Id()), *ari.re);

	if(g_Au.m_DebugSwitches & 0x00001000)
	{
		DaWorldSphere::RenderEnvironmentObject(projection, ari, rmod, sceneAtom, renderLast, pass, shadSc, shadScFog, shadScGlobe,
				shadScGlobeFog, shadScRingworld, shadScRingworldFog);
		return;
	}

	//qDebug() << "DaWorldGlobe::RenderEnvironmentObject" << Id() << Name();
	// Draw orbit ring through planets, not moons or rings.
	// These are only drawn in the far pass.
	if(pass == PASS_Far)
	{
		if(!IsSatellite())
		{
			if(sceneAtom->CanSeeOrbitRings() && ari.m_ShowHUD)
			{
				ari.re->GLSL().LineShader().Select();
				ari.re->GLSL().LineShader().SetProjectionModelView(projection * rmod.Matrix(ParentId()));

				// Ring color indicates solar output zone.
				switch(OrbitZone())
				{
				case OZONE_Inferno:
					ari.re->GLSL().LineShader().SetColor(QColor(96,0,0));
					break;
				case OZONE_Inner:
					ari.re->GLSL().LineShader().SetColor(QColor(72,72,0));
					break;
				case OZONE_Habitable:
					ari.re->GLSL().LineShader().SetColor(QColor(0,96,0));
					break;
				case OZONE_Outer:
					ari.re->GLSL().LineShader().SetColor(QColor(0,72,72));
					break;
				case OZONE_Frigid:
					ari.re->GLSL().LineShader().SetColor(QColor(48,48,48));
					break;
				case OZONE_Penumbral:
					ari.re->GLSL().LineShader().SetColor(QColor(80,48,128));
					break;
				case OZONE_DeepSpace:
					break;
				}

				// Compile a list of vertex locations.
				AuPoint poleVec = Transform().ProjectVector(0,0,FeetPerMoonOrbit());
				AuPointArray verts;
				AuPoint start(Location());
				verts.append(start + poleVec);
				verts.MakeCircle(AuPoint(0,0), start, 128);
				verts.append(verts[1]);
				verts.append(start - poleVec);

				// Make a VAO of the vertex locations.
				AuGLVAO vao;
				vao.CreateForLines(*ari.re, verts, true, GL_STREAM_DRAW);

				// Display the VAO once and clean it up.
				vao.SelectGL();
				vao.DrawGL(GL_LINE_STRIP);
				vao.DeselectGL();
				vao.DeleteGL();

				ari.re->GLSL().LineShader().Deselect();
			}
		}
		else
		{
			if(sceneAtom->CanSeeMoonOrbitRings() && ari.m_ShowHUD)
			{
				ari.re->GLSL().LineShader().Select();
				ari.re->GLSL().LineShader().SetProjectionModelView(projection * rmod.Matrix(ParentId()));

				// Ring color indicates solar output zone.
				switch(OrbitZone())
				{
				case OZONE_Inferno:
					ari.re->GLSL().LineShader().SetColor(QColor(96,0,0));
					break;
				case OZONE_Inner:
					ari.re->GLSL().LineShader().SetColor(QColor(72,72,0));
					break;
				case OZONE_Habitable:
					ari.re->GLSL().LineShader().SetColor(QColor(0,96,0));
					break;
				case OZONE_Outer:
					ari.re->GLSL().LineShader().SetColor(QColor(0,72,72));
					break;
				case OZONE_Frigid:
					ari.re->GLSL().LineShader().SetColor(QColor(48,48,48));
					break;
				case OZONE_Penumbral:
					ari.re->GLSL().LineShader().SetColor(QColor(80,48,128));
					break;
				case OZONE_DeepSpace:
					break;
				}

				// Compile a list of vertex locations.
				AuPoint poleVec = Transform().ProjectVector(0,0,FeetPerMoonOrbit()/2);
				AuPointArray verts;
				AuPoint start(Location());
				verts.append(start + poleVec);
				verts.MakeCircle(AuPoint(0,0), start, 32);
				verts.append(verts[1]);
				verts.append(start - poleVec);

				// Make a VAO of the vertex locations.
				AuGLVAO vao;
				vao.CreateForLines(*ari.re, verts, true, GL_STREAM_DRAW);

				// Display the VAO once and clean it up.
				vao.SelectGL();
				vao.DrawGL(GL_LINE_STRIP);
				vao.DeselectGL();
				vao.DeleteGL();

				ari.re->GLSL().LineShader().Deselect();
			}
		}
	}

	// Determine where the viewer is with respect to this planet.
	const AuPoint& pv = rmod.ViewLoc(Id());
	double viewDistance = pv.Length();
	double airR = AuVolClouds::LightEyeOn() ? AuPoint(rmod.Matrix(Id()).UnProject(AuVolClouds::LightEye())).Length() :
			viewDistance;
	bool bIsInAtm = viewDistance <= AtmosphereRadius();			// true if the viewer is inside my atmosphere.
	m_ViewerNear = viewDistance <= FeetPerOrbit()/2;			// true if all detail must be shown.
	if(m_ViewerNear || bIsInAtm)
	{
		m_DetailUsed.restart();
		m_DetailReleased = false;
	}

	bool cgUnderWater = false;
	bool eyeUnderWater = false;
	bool eyeUnderGround = false;	// true if the person's eye is below the ground surface
	bool lookingThroughWater = false;	// true when viewer's eye is in the water and not inside an enclosure or building.
	float fatmd = 0.f;			// atm density at viewer (.5 at sea level on Earth)
	float fillum = 0.f;			// solar illumination at viewer
	float viewerAlt = 0.f;		// 0 unless inside atmosphere.
	QColor colAtm(0,0,0);
	if(m_ViewerNear)
	{
		viewerAlt = sceneAtom->CGAltitude();
		if(bIsInAtm)
		{
			// The viewer is inside my atmosphere radius, whatever the density.
			fatmd = sceneAtom->AtmosphereDensity();	// Adjusted for altitude.
			fillum = sceneAtom->Illumination();		// Adjusted for sea depth.
			colAtm = sceneAtom->ColorOfAtmosphere();
			if(!sceneAtom->IsInAtmosphere())
			{
				fatmd = AtmosphereDensity((float)(airR - SeaLevelRadius()));
				colAtm = AtmosphereColor();
			}
			cgUnderWater = sceneAtom->IsCGUnderWater();
			eyeUnderWater = sceneAtom->IsEyeUnderWater();
			eyeUnderGround = sceneAtom->IsUnderGround();
			lookingThroughWater = eyeUnderWater && !sceneAtom->IsInsideBd() && !sceneAtom->IsInsideEnclosure();
		}
	}

	// Render according to what the viewer perceives.
	DaSolarSystem* pss = FindParentSolarSystem();
	const float starLight = pss->StarLight();		// Actual starlight level based on local star density.
	if(bIsInAtm)
	{
		// The viewer is a person who is within atmosphere range, even if the density is zero.
		if(pass == PASS_Far)
			return;

		float atmillum = starLight + fillum*2.f;	// illumination of the atmosphere shell
		if(atmillum > 1)
			atmillum = 1;
		fillum += starLight;			// illumination at viewer
		float fogDensity = 0;			// Fog density for GL_EXP fog computation.
		float fogcol[4] = {0.f, 0.f, 0.f, 0.f};
		float florafogDensity = 0;		// Fog density for GL_EXP fog computation.
		float florafogcol[4] = {0.f, 0.f, 0.f, 0.f};
		m_ViewFogDensity = 0;
		if(!ari.IsViewTopDown())
		{
			if(lookingThroughWater)
			{
				// Viewer's eye is under water.
				// Setup atmospheric fog to present underwater environment.
				fogDensity = SeaFogDensity();

				QColor colSea(SeaColor());
				fogcol[0] = colSea.redF() * fillum;
				fogcol[1] = colSea.greenF() * fillum;
				fogcol[2] = colSea.blueF() * fillum;
				fogcol[3] = 1.0f;

				// Could be inside an under sea city.
				if(sceneAtom->IsInsideEnclosure())
				{
					fogDensity /= 5;

					// Under sea inside enclosure. The only visible plants are not in the water.
					florafogDensity = fatmd/1000.f;
					florafogcol[0] = colAtm.redF() * fillum;
					florafogcol[1] = colAtm.greenF() * fillum;
					florafogcol[2] = colAtm.blueF() * fillum;
					florafogcol[3] = 1.0f;
				}
				else
				{
					florafogDensity = fogDensity;
					florafogcol[0] = fogcol[0];
					florafogcol[1] = fogcol[1];
					florafogcol[2] = fogcol[2];
					florafogcol[3] = fogcol[3];
				}
			}
			else if(fatmd > 0.0)
			{
				// Viewer is inside an atmosphere but not under water.
				// They could be in top down view but we open the sea for them to see to the bottom.
				// Setup atmospheric fog based on atmosphere density.
				fogDensity = fatmd/1000.f;
				//qDebug() << "fogDensity" << fogDensity << "fatmd" << fatmd << "atmDen" << m_byAtmDensity;
				fogcol[0] = colAtm.redF() * fillum;
				fogcol[1] = colAtm.greenF() * fillum;
				fogcol[2] = colAtm.blueF() * fillum;
				fogcol[3] = 1.0f;
				if(!sceneAtom->IsInsideBd() && !sceneAtom->IsInsideSpacecraft())
				{
					float wxAmbR = 0.f, wxAmbG = 0.f, wxAmbB = 0.f;
					WeatherFog(sceneAtom->GlobeLL(), (float)sceneAtom->AltitudeMSL(), fogDensity, fogcol[0], fogcol[1], fogcol[2],
							wxAmbR, wxAmbG, wxAmbB, fillum);
				}
				m_ViewFogDensity = fogDensity;

				florafogDensity = fogDensity;
				florafogcol[0] = fogcol[0];
				florafogcol[1] = fogcol[1];
				florafogcol[2] = fogcol[2];
				florafogcol[3] = fogcol[3];
			}
		}

		// Configure ambient lighting for scene near viewer.
		// Ambient light is modulated to 50% so the noon-day sun doesn't wash out all detail.
		float ambientLight = fillum*.5f;
		if(AuVolClouds::AtmMode() == 1)
		{
			double high = (airR - SeaLevelRadius())/MAX(AtmosphereRadius() - SeaLevelRadius(), 1.);
			high = MAX(MIN(1., (high - .45)/.55), 0.);
			float ease = (float)(high*high*(3. - 2.*high));
			ambientLight += (starLight - ambientLight)*ease;
			fogDensity *= 1.f - ease;
			florafogDensity *= 1.f - ease;
		}

		AuPoint viewerPos;
		sceneAtom->GetLocationRelativeToParent(viewerPos, this);

		// Render close up globe model.
		const AuMatrix4x4& model = rmod.Matrix(Id());
		RenderAtGlobe(projection, model, ari, viewerPos, ambientLight, fogDensity, fogcol[0], fogcol[1], fogcol[2]);

		// Render plants
		if(m_pFlora)
			RenderFlora(projection, model, *ari.re, ari.mm, viewerPos, ambientLight, florafogDensity, florafogcol[0],
					florafogcol[1], florafogcol[2]);

		// Render rocks.
		RenderRocks(projection, model, *ari.re, ari.mm, viewerPos, ambientLight, fogDensity, fogcol[0], fogcol[1], fogcol[2]);

		// Render henges
		RenderHenges(projection, model, ari, ambientLight, ambientLight, ambientLight, fogDensity, fogcol[0], fogcol[1],
				fogcol[2]);

		// Render claim flag.
		RenderScWorld(projection, model, ari, sceneAtom);

		// Render atoms inside the atmosphere after terrain and globe so we don't see space through the windshield of the
		// motor bike and other such anomalies.
		DaAtomList subs;
		ListSubatoms(subs);
		for(DaAtomList::const_iterator it = subs.cbegin(); it != subs.cend(); it++)
			if((*it)->DoesQueryEnvironment() && (*it)->IsInAtmosphere())
				(*it)->RenderEnvironmentObject(projection, ari, rmod, sceneAtom, renderLast, pass, shadSc, shadScFog,
						shadScGlobe, shadScGlobeFog, shadScRingworld, shadScRingworldFog);

		if(eyeUnderWater)
		{
			// Eye is under water.
			// Render atmosphere opaque when eye is under water.
			m_VolUnderWater = true;
			RenderAtmosphere(projection, model, *ari.re, ari.mm, 0, viewerAlt, !ari.IsViewTopDown(), atmillum, 1);
			m_VolUnderWater = false;

			// When eye is under water, we must render the sea surface after the atmosphere or the atmosphere doesn't work.
			// Sea globe is not rendered when we do not have the low tessellation model or the polygon collisions look bad.
			if(m_AtGlobe.m_Low.VAO() && OrbitZone() != OZONE_Penumbral)
				RenderSea(projection, model, *ari.re, eyeUnderWater, cgUnderWater, fillum, ambientLight, fogDensity,
						fogcol[0], fogcol[1], fogcol[2], ari.IsViewTopDown());
		}
		else
		{
			// Eye is not under water.
			// Sea globe is not rendered when eye is under the surface of the ground.
			// Sea globe is not rendered when we do not have the low tessellation model or the polygon collisions look bad.
			if(m_byWater && (ari.IsViewTopDown() || !eyeUnderGround) && m_AtGlobe.m_Low.VAO() && OrbitZone() != OZONE_Penumbral)
				RenderSea(projection, model, *ari.re, eyeUnderWater, cgUnderWater, fillum, ambientLight, fogDensity,
						fogcol[0], fogcol[1], fogcol[2], ari.IsViewTopDown());

			// Render non-ring satellites and ships in orbit.
			DaAtomList rings;		// Save rings for last.
			for(DaAtomList::const_iterator it = subs.cbegin(); it != subs.cend(); it++)
			{
				DaWorldGlobe* moon = dynamic_cast<DaWorldGlobe*>(*it);
				if(moon)
				{
					moon->RenderEnvironmentObject(projection, ari, rmod, sceneAtom, renderLast, pass, shadSc, shadScFog,
							shadScGlobe, shadScGlobeFog, shadScRingworld, shadScRingworldFog);
					continue;
				}

				DaAsteroid* roid = dynamic_cast<DaAsteroid*>(*it);
				if(roid)
				{
					roid->RenderEnvironmentObject(projection, ari, rmod, sceneAtom, renderLast, pass, shadSc, shadScFog,
							shadScGlobe, shadScGlobeFog, shadScRingworld, shadScRingworldFog);
					continue;
				}

				DaWorldRing* ring = dynamic_cast<DaWorldRing*>(*it);
				if(ring)
				{
					rings.append(ring);
					continue;
				}

				// Remaining atoms are not rendered when the viewer is under the ground surface.
				if(eyeUnderGround)
					continue;

				DaVessel* ship = dynamic_cast<DaVessel*>(*it);
				if(ship && !ship->IsInAtmosphere())
				{
					ship->RenderEnvironmentObject(projection, ari, rmod, sceneAtom, renderLast, pass, shadSc, shadScFog,
							shadScGlobe, shadScGlobeFog, shadScRingworld, shadScRingworldFog);
					continue;
				}
			}

			// Render ONLY rings subordinate to this planet.
			for(DaAtomList::const_iterator it = rings.begin(); it != rings.end(); it++)
				(*it)->RenderEnvironmentObject(projection, ari, rmod, sceneAtom, renderLast, pass, shadSc, shadScFog,
						shadScGlobe, shadScGlobeFog, shadScRingworld, shadScRingworldFog);
		}

		// Render the atmosphere last because my parent gas giant, if I have one, is going to render its atmosphere last. If
		// I don't render mine after that, the gas giant's atmosphere is clipped by my atmosphere.
		// Don't render the atmosphere until we have a globe model.
		// Render terrain info sprites last.
		renderLast.Insert(rmod, this);
	}
	else if(m_ViewerNear)
	{
		// The viewer is outside my atmosphere but close enough to see planet details.
		if(rmod.RenderThisPass(pass, viewDistance))
		{
			// Render globe, viewer near atmos.
			RenderNearGlobe(projection, rmod.Matrix(Id()), ari, starLight);

			// Render the atmosphere last due to transparency.
			renderLast.Insert(rmod, this);
		}

		// Render rings and moons and units outside the atmosphere that are subordinate to this planet.
		DaAtomList subs;
		ListSubatoms(subs);
		for(DaAtomList::const_iterator it = subs.cbegin(); it != subs.cend(); it++)
			if((*it)->IsVisibleNearWorld())
				(*it)->RenderEnvironmentObject(projection, ari, rmod, sceneAtom, renderLast, pass, shadSc, shadScFog,
						shadScGlobe, shadScGlobeFog, shadScRingworld, shadScRingworldFog);
	}
	else
	{
		// The viewer is outside my atmosphere.
		if(pv.z < 0 && rmod.RenderThisPass(pass, viewDistance) && !DaSolarSystem::FarHidden(pv, AtmosphereRadius()*1.25))
		{
			// This planet is in front of the camera plane.
			// We don't need the globe itself at this distance.
			RenderAtmosphere(projection, rmod.Matrix(Id()), *ari.re, ari.mm, 2, 0, false, starLight,1);
			RenderAtmScatter(projection, rmod.Matrix(Id()), *ari.re, 1.f);
		}

		// Render rings and moons and units outside the atmosphere that are subordinate to this planet.
		DaAtomList subs;
		ListSubatoms(subs);
		for(DaAtomList::const_iterator it = subs.cbegin(); it != subs.cend(); it++)
			if((*it)->IsVisibleFarWorld())
				(*it)->RenderEnvironmentObject(projection, ari, rmod, sceneAtom, renderLast, pass, shadSc, shadScFog,
						shadScGlobe, shadScGlobeFog, shadScRingworld, shadScRingworldFog);
	}

	if(!m_PlanetoidModels.empty())
	{
		// Render my Planetoids.
		// Starlight is my only ambient light.
		float starLight;
		const DaSolarSystem* pss = FindParentSolarSystemInEnv();
		if(pss)
			starLight = pss->StarLight();							// Actual starlight level based on local star density.
		else
			starLight = 0.2f;	// Designer preview?
		double rot = m_RotationAngle * 4;
		double spin = m_SpinAngle * 3;
		AuPoint spinAxis(m_SpinAxis);
		const AuMatrix4x4& mpar = rmod.Matrix(ParentId());
		int idx=0;
		double angToMe = AngleToPlanet();

		GLuint curTex = 0;
		ari.re->GLSL().ModelTexShader().Select(projection, *ari.re);
		ari.re->GLSL().ModelTexShader().SetAmbientLight(starLight, starLight, starLight);
		for(QMultiMap<GLuint, QMap<AuPoint, Au3dsGLSLModelInstance*>::iterator>::const_iterator pi = m_PlanetoidsSorted.cbegin();
				pi != m_PlanetoidsSorted.cend(); pi++)
		{
			QMap<AuPoint, Au3dsGLSLModelInstance*>::iterator ai = *pi;

			bool zpos = idx&1;
			bool apos = idx&2;
			idx++;

			AuPoint vrock = ai.key().RotateZ(angToMe);
			AuMatrix4x4 tOb(mpar);
			tOb.Translate(vrock);
			if(zpos)
				tOb.RotateZ(rot);
			else
				tOb.RotateZ(-rot);
			if(apos)
				tOb.RotateAxis(spin, spinAxis);
			else
				tOb.RotateAxis(-spin, spinAxis);

			// Calculate up direction for ambient light.
			AuPoint ambientUp = tOb.ProjectVector(-vrock);
			ambientUp.Unit();

			// Set shader texture when it changes.
			if(curTex != pi.key())
			{
				curTex = pi.key();
				ari.re->GLSL().ModelTexShader().SetTexture(curTex);
			}

			(*ai)->RenderGLSLModelTexShader(tOb, *ari.re, ambientUp, false, 1, false);
		}
		ari.re->GLSL().ModelTexShader().Deselect();
	}

	// Base atom class needs to render special effects.
	DaWorldSphere::RenderEnvironmentObject(projection, ari, rmod, sceneAtom, renderLast, pass, shadSc, shadScFog, shadScGlobe,
			shadScGlobeFog, shadScRingworld, shadScRingworldFog);
}

double DaWorldGlobe::FarOccluderRadius() const
{
	if(!m_AtGlobe.m_Low.VAO())
		return 0;
	double span = fabs((double)m_AtGlobe.m_MaxAltMSL - (double)m_AtGlobe.m_MinAltMSL);
	double radius = SeaLevelRadius() + m_AtGlobe.m_MinAltMSL - (span*.5 + 3000.);
	return radius > SeaLevelRadius()*.5 ? radius : 0.;
}

// Render atmosphere and weather.
// We "know" the scene atom is at this planet, either inside or outside the atmosphere.
void DaWorldGlobe::RenderBeltRocks(const AuMatrix4x4& projection, const AuMatrix4x4& model, AuGLEffects& re)
{
	if(AuVolClouds::BeltMode() < 0)
		AuVolClouds::SetBeltMode(g_Au.Settings().readNumEntry("/Settings/BeltMode", 1));
	if(AuVolClouds::BeltMode() != 1)
		return;
	static GLuint s_TexBeltRock = 0;
	if(!s_TexBeltRock)
		s_TexBeltRock = re.CreateTextureFromBitmap(STATIC_TEXTURE_ID, "Asteroids", ":data/txAsteroids.png");
	double rad = Location().Length();
	double width = FeetPerOrbit()/2;
	AuVolRing belt;
	memset(&belt, 0, sizeof(belt));
	belt.id = Id().GetID();
	belt.beltOnly = true;
	belt.rockTex = s_TexBeltRock;
	belt.inner = (float)(rad - width);
	belt.outer = (float)(rad + width);
	belt.thickness = (float)(width/3);
	belt.seed = (float)(Id().GetID()%1009)/1009.f;
	belt.ambient = FindParentSolarSystem()->StarLight();
	re.VolClouds()->DrawRing(belt, projection, model*Transform().Inverse());
}

static bool ExpAirOn(AuGLEffects& re);

static bool ExpAirlessOn(AuGLEffects& re)
{
	static AuTimedSetting s_ExpAirless("/Settings/ExpAirlessGlobe", 0);
	return AuGLSLShader::ExpGraphics() && AuExpPost::FrameActive() && s_ExpAirless.Value() >= 1 && re.VolCloudView()
			&& re.VolClouds()->Ready();
}

static double ExpAirlessPixels(const AuMatrix4x4& projection, const AuMatrix4x4& model, double radius, AuGLEffects& re)
{
	GLint viewport[4] = { 0, 0, 0, 0 };
	re.glGetIntegerv(GL_VIEWPORT, viewport);
	double d = AuPoint(model.UnProject(re.EyeLocation())).Length();
	return d > radius ? radius/sqrt(d*d - radius*radius)*fabs(projection[5])*viewport[3]*.5 : 1000000000.;
}

static void ExpAirlessFill(AuVolCloudWorld& w, AuGLEffects& re, const AuMatrix4x4& model, double sea,
		const DaAtomList& subs)
{
	w.ringId = 0;
	w.ringInner = 0.f;
	w.ringOuter = 0.f;
	w.ringSeed = 0.f;
	for(DaAtomList::const_iterator si = subs.cbegin(); si != subs.cend(); si++)
	{
		const DaWorldRing* ring = dynamic_cast<const DaWorldRing*>(*si);
		if(!ring)
			continue;
		double inside, outside;
		ring->Radii(inside, outside);
		double rad = ring->Location().Length();
		w.ringId = ring->Id().GetID();
		w.ringInner = (float)(rad - inside);
		w.ringOuter = (float)(rad + outside);
		w.ringSeed = (float)(ring->GenSeed()%1009)/1009.f;
		break;
	}
	w.cells[0] = w.cells[1] = 1.f;
	w.surfRadius = (float)sea;
	w.layerRadius = w.surfRadius;
	w.liftFeet = 0.f;
	const AuGLSun& sun = re.Sun(0);
	w.sunPos = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);
	w.sunColor[0] = sun.m_Enabled ? sun.m_ColorR : 0.f;
	w.sunColor[1] = sun.m_Enabled ? sun.m_ColorG : 0.f;
	w.sunColor[2] = sun.m_Enabled ? sun.m_ColorB : 0.f;
	w.sunAtten = sun.m_Attenuation > 0.f ? sun.m_Attenuation : 1.f;
	w.sunRadius = sun.m_DiskRadius;
}

void AuGLSLExpEye(AuOpenGLFunctions& GLf, float x, float y, float z, float lunar);

void DaWorldGlobe::RenderFarFade(const AuMatrix4x4& projection, const AuMatrix4x4& model, AuGLEffects& re, float ambient)
{
	AuGpuPassScope gpuPass(AuPerfTimers::GP_Atmosphere);
	if(AuVolClouds::AtmMode() != 1 || (m_byAtmDensity && ExpAirOn(re)))
		return;
	if(!m_byAtmDensity && m_Atmosphere.VAO() && ExpAirlessOn(re))
	{
		double sw = FeetPerOrbit()/2;
		float hand = (float)((AuPoint(model.UnProject(re.EyeLocation())).Length() - sw*.08)/(sw*.17));
		hand = hand < 0.f ? 0.f : hand > 1.f ? 1.f : hand;
		hand = hand*hand*(3.f - 2.f*hand);
		if(hand <= 0.f)
			return;
		bool drawn = false;
		if(re.VolClouds()->Capture(projection, model))
		{
			re.VolClouds()->DepthReuseWindow(false);
			DaAtomList subs;
			ListSubatoms(subs);
			AuVolCloudWorld volWorld;
			ExpAirlessFill(volWorld, re, model, SeaLevelRadius(), subs);
			QColor air = AtmosphereColor();
			AuExpSurf surf;
			AuVolClouds::SetExpSurface(ExpSurfFill(surf) ? &surf : 0);
			m_Atmosphere.SelectGL();
			drawn = re.VolClouds()->DrawExpGlobe(volWorld, m_Atmosphere, projection, model, Id().GetID(), 0,
					SeaLevelEquatorDivisions(), m_glTexFarSurface, air.redF(), air.greenF(), air.blueF(), 0.f, 0.f,
					OrbitZone() == OZONE_Inferno, hand, true, 0);
			m_Atmosphere.DeselectGL();
			AuVolClouds::SetExpSurface(0);
		}
		if(drawn)
			return;
	}
	if(AuGLSLShader::ExpGraphics() && AuExpPost::FrameActive())
		ambient = 0.f;
	double viewDistance = AuPoint(model.UnProject(re.EyeLocation())).Length();
	float fade = (float)MAX(MIN(1., (viewDistance - FeetPerOrbit()/4)/(FeetPerOrbit()/4)), 0.);
	if(m_byAtmDensity)
	{
		double top = AtmosphereRadius();
		double rise = MAX(MIN(1., (viewDistance - top)/MAX(top - SeaLevelRadius(), 1.)), 0.);
		rise = rise*rise*(3. - 2.*rise);
		float tint = (float)m_byAtmDensity/200.f*(float)rise;
		if(tint > .004f)
		{
			AuVolAtm tintAtm;
			tintAtm.seaRadius = (float)SeaLevelRadius();
			tintAtm.atmRadius = (float)top;
			tintAtm.density = 1.f;
			QColor tintAir = AtmosphereColor();
			tintAtm.air[0] = (float)tintAir.redF();
			tintAtm.air[1] = (float)tintAir.greenF();
			tintAtm.air[2] = (float)tintAir.blueF();
			re.VolClouds()->DrawFarTint(tintAtm, tint, MIN(ambient, .15f), projection, model);
		}
	}
	if(!m_glTexFarSurface || fade <= .004f)
		return;
	AuVolAtm atm;
	atm.seaRadius = (float)SeaLevelRadius();
	atm.atmRadius = (float)AtmosphereRadius();
	atm.density = 1.f;
	QColor air = AtmosphereColor();
	atm.air[0] = (float)air.redF();
	atm.air[1] = (float)air.greenF();
	atm.air[2] = (float)air.blueF();
	re.VolClouds()->DrawFarFade(m_glTexFarSurface, atm, (float)m_byAtmDensity/200.f, MIN(ambient, .15f), fade, projection, model);
}

static int ExpAirSetting()
{
	static AuTimedSetting s_ExpAtmosphere("/Settings/ExpAtmosphere", 2);
	return s_ExpAtmosphere.Value();
}

static bool ExpAirOn(AuGLEffects& re)
{
	return AuGLSLShader::ExpGraphics() && AuExpPost::FrameActive() && ExpAirSetting() >= 1
			&& AuVolClouds::AtmMode() == 1 && AuExpAtmo::Ready(re);
}

static int ExpCloudShellSize()
{
	static AuTimedSetting s_ExpCloudShell("/Settings/ExpCloudShell", 1);
	int mode = s_ExpCloudShell.Value();
	return mode >= 2 ? 2048 : mode == 1 ? 1024 : 0;
}

static int ExpSurfaceSize()
{
	static AuTimedSetting s_ExpSurface("/Settings/ExpSurface", 1);
	int mode = s_ExpSurface.Value();
	return mode >= 2 ? 2048 : mode == 1 ? 1024 : 0;
}

bool DaWorldGlobe::ExpSurfFill(AuExpSurf& s) const
{
	s.key = Id().GetID();
	s.size = ExpSurfaceSize();
	if(!s.size || !m_glTexFarSurface)
		return false;
	m_GlobeLock.lockForRead();
	int customTag = AuCustomWorlds::TagOf(m_TerrainWaterFactor);
	const AuCustomWorld* custom = customTag ? AuCustomWorlds::ByTag(customTag) : 0;
	if(custom && custom->HasHeightmap())
	{
		m_GlobeLock.unlock();
		return false;
	}
	const AuTerrainGen::Params gen = m_TerrainGenCache.Get(m_TerrainXOff, m_TerrainYOff, m_TerrainFrequency,
			m_TerrainPersistence, m_Radius100km, m_byWater, 0, custom ? custom->m_Style : -1);
	m_GlobeLock.unlock();
	s.domain[0] = (float)(gen.frequency/PI);
	s.domain[1] = (float)(gen.xoff*.0137);
	s.domain[2] = (float)(gen.yoff*.0137);
	s.domain[3] = (float)((gen.xoff - gen.yoff)*.0091);
	s.seed = AuTerrainGen::Hash((int32_t)(gen.xoff*100.), (int32_t)(gen.yoff*100.), 7, 0x2545f491u);
	s.style = gen.style;
	s.gain = (float)AuTerrainGen::Gain(gen);
	s.sea[0] = (float)gen.seaShift;
	s.sea[1] = (float)gen.landTop;
	s.sea[2] = (float)gen.seaBottom;
	s.water = m_byWater > 0;
	s.reliefK = (float)(TreeLineMSL()/MAX(SeaLevelRadius(), 1.));
	s.airless = m_byAtmDensity == 0;
	s.frigid = OrbitZone() == OZONE_Frigid;
	s.seedC = (float)(Id().GetID()%997)*.37f;
	return true;
}

static void ExpAirFill(AuExpAtmWorld& w, double sea, double top, int density, int type, bool giant, ORBITZONE zone,
		const QColor& air)
{
	w.seaRadius = sea;
	w.atmRadius = top;
	w.densityByte = density;
	w.atmType = type;
	w.giant = giant;
	w.frigid = zone == OZONE_Frigid;
	w.inferno = zone == OZONE_Inferno;
	w.air[0] = (float)air.redF();
	w.air[1] = (float)air.greenF();
	w.air[2] = (float)air.blueF();
}

void DaWorldGlobe::RenderAtmScatter(const AuMatrix4x4& projection, const AuMatrix4x4& model, AuGLEffects& re, float strength)
{
	AuGpuPassScope gpuPass(AuPerfTimers::GP_Atmosphere);
	if(!m_byAtmDensity)
		return;
	if(AuVolClouds::AtmMode() < 0)
		AuVolClouds::SetAtmMode(g_Au.Settings().readNumEntry("/Settings/AtmosphereMode", 1));
	if(AuVolClouds::AtmMode() != 1)
		return;
	AuVolAtm atm;
	atm.seaRadius = (float)SeaLevelRadius();
	atm.atmRadius = (float)AtmosphereRadius();
	atm.density = MAX(MIN(3.f, m_byAtmDensity/40.f), .15f)*strength;
	atm.groundFog = m_ViewFogDensity;
	m_ViewFogDensity = 0;
	QColor air = AtmosphereColor();
	atm.air[0] = (float)air.redF();
	atm.air[1] = (float)air.greenF();
	atm.air[2] = (float)air.blueF();
	if(!m_VolUnderWater && ExpAirOn(re))
	{
		AuExpAtmWorld w;
		w.seaRadius = SeaLevelRadius();
		w.atmRadius = AtmosphereRadius();
		w.densityByte = m_byAtmDensity;
		w.atmType = (int)AtmosphereType();
		w.giant = IsGasGiant();
		w.frigid = OrbitZone() == OZONE_Frigid;
		w.inferno = OrbitZone() == OZONE_Inferno;
		w.key = Id().GetID();
		w.air[0] = atm.air[0];
		w.air[1] = atm.air[1];
		w.air[2] = atm.air[2];
		const AuWxProfile wxp = WxProfile();
		w.aurora = wxp.aurora;
		for(int i=0; i<3; i++)
			w.auroraColor[i] = wxp.auroraColor[i];
		if(re.VolClouds()->DrawExpAtmosphere(atm, w, projection, model, ExpAirSetting() == 2))
			return;
	}
	re.VolClouds()->DrawAtmosphere(atm, projection, model);
}

void DaWorldGlobe::RenderLast(const AuMatrix4x4& projection, AuAtomRenderInfo& ari, AuModelMatrixHash& rmod,
		const DaPerson* sceneAtom, DaAtomList& shadSc, DaAtomList& shadScFog, DaAtomList& shadScGlobe, DaAtomList& shadScGlobeFog,
		DaAtomList& shadScRingworld, DaAtomList& shadScRingworldFog)
{
	const AuMatrix4x4& model = rmod.Matrix(Id());
	// Render this planet's atmosphere.
	DaSolarSystem* pss = FindParentSolarSystem();
	GLfloat starLight = pss->StarLight();
	bool envInAir = sceneAtom->IsInAtmosphere();
	if((envInAir || rmod.ViewLoc(Id()).Length() <= AtmosphereRadius()) &&
			sceneAtom->FindParentPlanetInEnv() == this)
	{
		// The scene atom is inside my atmosphere and their eye is above water or we wouldn't be rendering the atmosphere last.
		double viewerAlt = sceneAtom->CGAltitude();				// Viewer altitude above center of globe.
		float fatmd = sceneAtom->AtmosphereDensity();			// Adjusted for altitude.
		if(!envInAir)
		{
			viewerAlt = AuVolClouds::LightEyeOn() ? AuPoint(model.UnProject(AuVolClouds::LightEye())).Length() :
					rmod.ViewLoc(Id()).Length();
			fatmd = AtmosphereDensity((float)(viewerAlt - SeaLevelRadius()));
		}
		float fillum = sceneAtom->Illumination();				// Adjusted for sea depth.
		float atmillum = starLight + fillum*2.f;				// illumination of the atmosphere shell
		if(atmillum > 1)
			atmillum = 1;
		else if(atmillum < 0)
			atmillum = 0;

		float atmalpha = 0;
		if(fatmd > 0.0)
		{
			// Viewer is inside an atmosphere but not under water.
			// Adjust alpha for altitude so atmosphere becomes less opaque.
			fillum += starLight;								// illumination at viewer
			atmalpha = fillum * fatmd/MSLAtmosphereDensity();
			if(atmalpha > 1)
				atmalpha = 1;
		}

		//qDebug() << "DaWorldGlobe::RenderLast" << Id() << Name();
		double high = (viewerAlt - SeaLevelRadius())/MAX(AtmosphereRadius() - SeaLevelRadius(), 1.);
		high = MAX(MIN(1., high), 0.);
		if(AuVolClouds::AtmMode() == 1)
		{
			double skyHigh = MAX(MIN(1., (high - .45)/.55), 0.);
			atmalpha *= 1.f - (float)(skyHigh*skyHigh*(3. - 2.*skyHigh));
		}
		AuVolClouds* volHold = AuVolClouds::AtmMode() == 1 ? ari.re->VolClouds() : 0;
		quint32 volSerial = volHold ? volHold->CaptureSerial() : 0;
		bool eyeWet = sceneAtom->IsEyeUnderWater();
		m_VolUnderWater = eyeWet;
		s_VolOverhead = ari.IsViewTopDown() && AuVolClouds::LightEyeOn();
		RenderAtmosphere(projection, model, *ari.re, ari.mm, 0, viewerAlt, !ari.IsViewTopDown() || s_VolOverhead, atmillum, atmalpha);
		s_VolOverhead = false;
		m_VolUnderWater = false;
		if(volHold)
			volHold->HoldDepth(volHold->CaptureSerial() != volSerial);
		if(!eyeWet)
			RenderAtmScatter(projection, model, *ari.re, .5f + .5f*(float)(high*high*(3. - 2.*high)));
		if(volHold)
			volHold->HoldDepth(false);

		// Render smoke at volcanos, vents and bomb craters.
		if(HasAtmosphere())
		{
			QMap<AuGlobeLLF, float> smokers;	// Key=LL, value=radius
			bool plumesOn = WxFxPlumesOn(Id().GetID());
			const AuGeologicalFeatures& geof = LockGeologicalFeatures();
			for(AuGeologicalFeatures::const_iterator gi = geof.cbegin(); gi != geof.cend(); gi++)
				if((*gi)->IsSmokey() && !(plumesOn && dynamic_cast<const AuGeoVolcano*>(*gi)))
					smokers.insert((*gi)->LL(), (*gi)->SmokeRadius());
			UnlockGeologicalFeatures();
			if(!smokers.empty())
			{
				QColor atmColor = AtmosphereColor();
				for(QMap<AuGlobeLLF, float>::const_iterator vi = smokers.cbegin(); vi != smokers.cend(); vi++)
				{
					QPointF wind = WindAt(vi.key());	// Use wind at cone center.
					wind /= ((OrbitZone()+1) * 2);
					const double smokeRadius = *vi;
					AuPoint loc = GetTerrainLocation(vi.key());
					float smokeIllum = QuerySunlight(loc);
					if(smokeIllum > 1)
						smokeIllum = 1;
					RenderSmoke(vi.key(), projection, model, *ari.re, loc, smokeRadius, wind, smokeIllum*atmColor.redF(),
							smokeIllum*atmColor.greenF(), smokeIllum*atmColor.blueF());
				}
			}
		}

		// Render various overlays of information onto the scene.
		if(ari.IsViewTopDown())
			RenderTerrainInfo(model, ari, sceneAtom);
	}
	else
	{
		// Render smoke at volcanos, vents and bomb craters.
		if(HasAtmosphere())
		{
			QMap<AuGlobeLLF, float> smokers;	// Key=LL, value=radius
			bool plumesOn = WxFxPlumesOn(Id().GetID());
			const AuGeologicalFeatures& geof = LockGeologicalFeatures();
			for(AuGeologicalFeatures::const_iterator gi = geof.cbegin(); gi != geof.cend(); gi++)
				if((*gi)->IsSmokey() && !(plumesOn && dynamic_cast<const AuGeoVolcano*>(*gi)))
					smokers.insert((*gi)->LL(), (*gi)->SmokeRadius());
			UnlockGeologicalFeatures();
			if(!smokers.empty())
			{
				QColor atmColor = AtmosphereColor();
				for(QMap<AuGlobeLLF, float>::const_iterator vi = smokers.cbegin(); vi != smokers.cend(); vi++)
				{
					QPointF wind = WindAt(vi.key());	// Use wind at cone center.
					wind /= ((OrbitZone()+1) * 2);
					const double smokeRadius = *vi;
					AuPoint loc = GetTerrainLocation(vi.key());
					float smokeIllum = QuerySunlight(loc);
					if(smokeIllum > 1)
						smokeIllum = 1;
					RenderSmoke(vi.key(), projection, model, *ari.re, loc, smokeRadius, wind, smokeIllum*atmColor.redF(),
							smokeIllum*atmColor.greenF(), smokeIllum*atmColor.blueF());
				}
			}
		}

		// The scene atom is near this planet but not inside my atmosphere.
		AuVolClouds* reuseDepth = AuVolClouds::AtmMode() == 1 ? ari.re->VolClouds() : 0;
		if(reuseDepth)
			reuseDepth->DepthReuseWindow(true);
		RenderFarFade(projection, model, *ari.re, starLight);
		RenderAtmosphere(projection, model, *ari.re, ari.mm, 1, 0, true, starLight, starLight);
		if(reuseDepth)
			reuseDepth->DepthReuseWindow(false);
		RenderAtmScatter(projection, model, *ari.re, 1.f);
	}
	m_NearCapDrew = false;

	DaWorldSphere::RenderLast(projection, ari, rmod, sceneAtom, shadSc, shadScFog, shadScGlobe, shadScGlobeFog, shadScRingworld,
			shadScRingworldFog);
}

static const double ORBIT_CAP_MARGIN = 2.*PI/180.;
static const double ORBIT_CAP_JOIN = 5.*PI/180.;
static const int ORBIT_CAP_MAX_TRIS = 1024;

static AuPoint OrbitCapDir(const GLfloat* p, int v)
{
	const AuPoint d(p[v*3], p[v*3 + 1], p[v*3 + 2]);
	double l = d.Length();
	return l > 0. ? d/l : AuPoint(0, 0, 0);
}

static bool OrbitEye(const AuMatrix4x4& pmv, AuPoint& eye)
{
	const double r[3][4] = { { pmv[0], pmv[4], pmv[8], pmv[12] }, { pmv[1], pmv[5], pmv[9], pmv[13] },
			{ pmv[3], pmv[7], pmv[11], pmv[15] } };
	double n[4];
	for(int j=0; j<4; j++)
	{
		int c[3], k = 0;
		for(int i=0; i<4; i++)
			if(i != j)
				c[k++] = i;
		double m = r[0][c[0]]*(r[1][c[1]]*r[2][c[2]] - r[1][c[2]]*r[2][c[1]])
				- r[0][c[1]]*(r[1][c[0]]*r[2][c[2]] - r[1][c[2]]*r[2][c[0]])
				+ r[0][c[2]]*(r[1][c[0]]*r[2][c[1]] - r[1][c[1]]*r[2][c[0]]);
		n[j] = (j & 1) ? -m : m;
	}
	double len = sqrt(n[0]*n[0] + n[1]*n[1] + n[2]*n[2]);
	if(!(fabs(n[3]) > 0.) || !(len/fabs(n[3]) < 1000000000000.))
		return false;
	eye = AuPoint(n[0]/n[3], n[1]/n[3], n[2]/n[3]);
	return true;
}

static bool OrbitDepthHides(AuGLEffects& re, bool writes)
{
	if(!re.glIsEnabled(GL_DEPTH_TEST))
		return false;
	GLint func = 0;
	re.glGetIntegerv(GL_DEPTH_FUNC, &func);
	if(func != GL_LESS && func != GL_LEQUAL)
		return false;
	if(!writes)
		return true;
	GLboolean mask = GL_FALSE;
	re.glGetBooleanv(GL_DEPTH_WRITEMASK, &mask);
	return mask == GL_TRUE;
}

static bool OrbitDrawsOutside(AuGLEffects& re, const AuMatrix4x4& pmv, const AuPoint& eye, int orient)
{
	if(!orient || !re.glIsEnabled(GL_CULL_FACE))
		return false;
	GLint mode = 0, front = 0;
	re.glGetIntegerv(GL_CULL_FACE_MODE, &mode);
	re.glGetIntegerv(GL_FRONT_FACE, &front);
	if((mode != GL_BACK && mode != GL_FRONT) || (front != GL_CW && front != GL_CCW))
		return false;
	double s = MAX(eye.Length()*.1, 1.);
	const AuPoint p[3] = { AuPoint(eye.x + s, eye.y, eye.z), AuPoint(eye.x, eye.y + s, eye.z), AuPoint(eye.x, eye.y, eye.z + s) };
	double m[3][3];
	for(int i=0; i<3; i++)
	{
		m[i][0] = pmv[0]*p[i].x + pmv[4]*p[i].y + pmv[8]*p[i].z + pmv[12];
		m[i][1] = pmv[1]*p[i].x + pmv[5]*p[i].y + pmv[9]*p[i].z + pmv[13];
		m[i][2] = pmv[3]*p[i].x + pmv[7]*p[i].y + pmv[11]*p[i].z + pmv[15];
	}
	double det = m[0][0]*(m[1][1]*m[2][2] - m[1][2]*m[2][1]) - m[0][1]*(m[1][0]*m[2][2] - m[1][2]*m[2][0])
			+ m[0][2]*(m[1][0]*m[2][1] - m[1][1]*m[2][0]);
	double facing = (p[1] - p[0]).Cross(p[2] - p[0]).Dot(eye - p[0]);
	if(!(det != 0.) || !(facing != 0.))
		return false;
	bool ccw = (det > 0.) == (facing > 0.);
	bool drawn = (ccw == (front == GL_CCW)) == (mode == GL_BACK);
	return drawn == (orient > 0);
}

static bool OrbitBound(AuGLEffects& re, const AuGLVAO& vao)
{
	GLint bound = 0;
	re.glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &bound);
	return vao.VAO() && (GLuint)bound == vao.VAO();
}

static double OrbitCenterDistance(const AuPoint& a, const AuPoint& b, const AuPoint& c)
{
	AuPoint ab = b - a, ac = c - a;
	double d1 = -ab.Dot(a), d2 = -ac.Dot(a);
	if(d1 <= 0. && d2 <= 0.)
		return a.Length();
	double d3 = -ab.Dot(b), d4 = -ac.Dot(b);
	if(d3 >= 0. && d4 <= d3)
		return b.Length();
	double vc = d1*d4 - d3*d2;
	if(vc <= 0. && d1 >= 0. && d3 <= 0.)
		return (a + ab*(d1/(d1 - d3))).Length();
	double d5 = -ab.Dot(c), d6 = -ac.Dot(c);
	if(d6 >= 0. && d5 <= d6)
		return c.Length();
	double vb = d5*d2 - d1*d6;
	if(vb <= 0. && d2 >= 0. && d6 <= 0.)
		return (a + ac*(d2/(d2 - d6))).Length();
	double va = d3*d6 - d5*d4;
	if(va <= 0. && d4 - d3 >= 0. && d5 - d6 >= 0.)
		return (b + (c - b)*((d4 - d3)/((d4 - d3) + (d5 - d6)))).Length();
	double denom = 1./(va + vb + vc);
	return (a + ab*(vb*denom) + ac*(vc*denom)).Length();
}

static void OrbitCapRelease(AuGLEffects& re, AuOrbitCap& cap)
{
	if(cap.indexBuffer)
		re.glDeleteBuffers(1, &cap.indexBuffer);
	cap = AuOrbitCap();
}

static void OrbitCapBuild(AuGLEffects& re, const AuGLVAO& vao, AuOrbitCap& cap, bool planes)
{
	if(cap.vao == vao.VAO() && cap.buffer == vao.Buffer(0))
		return;
	OrbitCapRelease(re, cap);
	cap.vao = vao.VAO();
	cap.buffer = vao.Buffer(0);
	cap.failed = true;
	GLint prev = 0, bytes = 0;
	re.glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prev);
	re.glBindBuffer(GL_ARRAY_BUFFER, cap.buffer);
	re.glGetBufferParameteriv(GL_ARRAY_BUFFER, GL_BUFFER_SIZE, &bytes);
	int tris = bytes/(int)(9*sizeof(GLfloat));
	QVector<GLfloat> pos;
	if(tris >= 2)
	{
		pos.resize(tris*9);
		re.glGetBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)(pos.count()*sizeof(GLfloat)), pos.data());
	}
	re.glBindBuffer(GL_ARRAY_BUFFER, (GLuint)prev);
	if(tris < 2)
		return;

	int out = 0, in = 0;
	double rIn = 1e300, rhoMax = 0.;
	for(int t=0; t<tris; t++)
	{
		const GLfloat* f = pos.constData() + t*9;
		const AuPoint a(f[0], f[1], f[2]), b(f[3], f[4], f[5]), c(f[6], f[7], f[8]);
		rhoMax = MAX(MAX(MAX(c.Length(), b.Length()), a.Length()), rhoMax);
		if(!planes)
			rIn = MIN(rIn, OrbitCenterDistance(a, b, c));
		AuPoint n = (b - a).Cross(c - a);
		double len = n.Length();
		if(!(len > 0.))
			continue;
		double h = n.Dot(a)/len;
		if(h > 0.)
			out++;
		else
			in++;
		if(planes)
			rIn = MIN(rIn, fabs(h));
	}
	if(!(rhoMax > 0.) || !(rIn <= rhoMax))
		return;
	cap.rIn = rIn*(1. - .000001);
	cap.rhoMax = rhoMax;
	cap.orient = in == 0 ? 1 : out == 0 ? -1 : 0;

	double cosJoin = cos(ORBIT_CAP_JOIN);
	const GLfloat* const p = pos.constData();
	for(int first=0; first<tris; )
	{
		AuPoint anchor[2];
		int end = first;
		while(end < tris && end - first < ORBIT_CAP_MAX_TRIS)
		{
			int par = (end - first) & 1;
			bool fits = true;
			if(end - first < 2)
				anchor[par] = OrbitCapDir(p, end*3);
			else
				for(int v=0; v<3 && fits; v++)
					fits = OrbitCapDir(p, end*3 + v).Dot(anchor[par]) >= cosJoin;
			if(!fits)
				break;
			end++;
		}
		for(int par=0; par<2; par++)
		{
			AuOrbitCapCone cone;
			AuPoint sum(0, 0, 0);
			double rho = 0.;
			for(int t=first + par; t<end; t+=2)
				for(int v=0; v<3; v++)
				{
					sum += OrbitCapDir(p, t*3 + v);
					const GLfloat* f = pos.constData() + t*9 + v*3;
					rho = MAX(AuPoint(f[0], f[1], f[2]).Length(), rho);
				}
			if(first + par < end)
			{
				cone.used = true;
				double sl = sum.Length();
				if(sl > .000000001)
				{
					AuPoint u = sum/sl;
					double beta = 0.;
					for(int t=first + par; t<end; t+=2)
						for(int v=0; v<3; v++)
							beta = MAX(acos(MAX(MIN(1., u.Dot(OrbitCapDir(p, t*3 + v))), -1.)), beta);
					if(beta < PI/2 - ORBIT_CAP_MARGIN)
					{
						cone.ux = u.x;
						cone.uy = u.y;
						cone.uz = u.z;
						cone.a = acos(MIN(1., rIn/MAX(1e-30, rho))) + beta;
						cone.b = beta;
						cone.cosA = cos(cone.a);
						cone.sinA = sin(cone.a);
						cone.cosB = cos(cone.b);
						cone.sinB = sin(cone.b);
					}
				}
			}
			cap.cones.append(cone);
		}
		cap.firsts.append(first*3);
		cap.counts.append((end - first)*3);
		first = end;
	}
	cap.failed = false;

	if(!OrbitBound(re, vao))
		return;
	QVector<GLuint> indices;
	indices.reserve(tris*3);
	for(int k=0; k<cap.firsts.count(); k++)
	{
		int first = cap.firsts.at(k)/3, end = first + cap.counts.at(k)/3;
		for(int par=0; par<2; par++)
		{
			int start = indices.count();
			for(int t=first + par; t<end; t+=2)
				indices << (GLuint)(t*3) << (GLuint)(t*3 + 1) << (GLuint)(t*3 + 2);
			cap.coneOffsets.append((qintptr)(start*sizeof(GLuint)));
			cap.coneCounts.append((GLsizei)(indices.count() - start));
		}
	}
	re.glGenBuffers(1, &cap.indexBuffer);
	re.glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, cap.indexBuffer);
	re.glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(indices.count()*sizeof(GLuint)), indices.constData(), GL_STATIC_DRAW);
}

static inline bool OrbitConeShows(const AuOrbitCapCone& c, const AuPoint& eyeDir, double theta, double ct, double st, bool external)
{
	if(theta + (external ? c.b : c.a) >= PI)
		return true;
	return c.ux*eyeDir.x + c.uy*eyeDir.y + c.uz*eyeDir.z >= (external ? ct*c.cosB - st*c.sinB : ct*c.cosA - st*c.sinA);
}

static bool OrbitCapSelect(AuOrbitCap& cap, const AuPoint& eyeDir, double theta, bool external)
{
	cap.drawFirsts.clear();
	cap.drawCounts.clear();
	double ct = cos(theta), st = sin(theta);
	bool all = true;
	int chunks = cap.firsts.count();
	for(int k=0; k<chunks; k++)
	{
		bool keep = false;
		for(int p=0; p<2 && !keep; p++)
		{
			const AuOrbitCapCone& c = cap.cones.at(k*2 + p);
			keep = c.used && OrbitConeShows(c, eyeDir, theta, ct, st, external);
		}
		if(!keep)
		{
			all = false;
			continue;
		}
		int n = cap.drawFirsts.count();
		if(n && cap.drawFirsts.at(n - 1) + cap.drawCounts.at(n - 1) == cap.firsts.at(k))
			cap.drawCounts[n - 1] += cap.counts.at(k);
		else
		{
			cap.drawFirsts.append(cap.firsts.at(k));
			cap.drawCounts.append(cap.counts.at(k));
		}
	}
	return !all;
}

static bool OrbitCapSelectCones(AuOrbitCap& cap, const AuPoint& eyeDir, double theta, bool external)
{
	cap.drawOffsets.clear();
	cap.drawIndexCounts.clear();
	double ct = cos(theta), st = sin(theta);
	bool all = true;
	int cones = MIN(cap.cones.count(), cap.coneOffsets.count());
	for(int i=0; i<cones; i++)
	{
		const AuOrbitCapCone& c = cap.cones.at(i);
		if(!c.used || !cap.coneCounts.at(i))
			continue;
		if(!OrbitConeShows(c, eyeDir, theta, ct, st, external))
		{
			all = false;
			continue;
		}
		const qintptr offset = cap.coneOffsets.at(i);
		int n = cap.drawOffsets.count();
		if(n && (qintptr)cap.drawOffsets.at(n - 1) + (qintptr)(cap.drawIndexCounts.at(n - 1)*sizeof(GLuint)) == offset)
			cap.drawIndexCounts[n - 1] += cap.coneCounts.at(i);
		else
		{
			cap.drawOffsets.append((const void*)offset);
			cap.drawIndexCounts.append(cap.coneCounts.at(i));
		}
	}
	return !all;
}

void DaWorldGlobe::DrawNearGlobeCapped(AuGLEffects& re, const AuMatrix4x4& pmv)
{
	m_NearCapDrew = false;
	bool hides = OrbitDepthHides(re, true) && OrbitBound(re, m_NearGlobe);
	AuPoint eye;
	if(hides && OrbitEye(pmv, eye))
	{
		OrbitCapBuild(re, m_NearGlobe, m_NearCap, false);
		double d = eye.Length();
		if(!m_NearCap.failed && m_NearCap.rIn > 0. && d > m_NearCap.rhoMax*1.0001)
		{
			AuPoint dir = eye/d;
			double theta = acos(m_NearCap.rIn/d) + ORBIT_CAP_MARGIN;
			if(m_NearCap.indexBuffer && !re.glIsEnabled(GL_BLEND))
			{
				if(OrbitCapSelectCones(m_NearCap, dir, theta, false))
				{
					m_NearGlobe.DrawGLSpareMulti(m_NearCap.drawIndexCounts.constData(), m_NearCap.drawOffsets.constData(),
							m_NearCap.drawOffsets.count());
					m_NearCapDrew = true;
					return;
				}
			}
			else if(OrbitCapSelect(m_NearCap, dir, theta, false))
			{
				m_NearGlobe.DrawGLRanges(m_NearCap.drawFirsts.constData(), m_NearCap.drawCounts.constData(),
						m_NearCap.drawFirsts.count());
				m_NearCapDrew = true;
				return;
			}
		}
	}
	m_NearGlobe.DrawGL();
	m_NearCapDrew = hides;
}

void DaWorldGlobe::DrawAtmosphereCapped(AuGLEffects& re, const AuMatrix4x4& pmv, double radiusHi, bool shell)
{
	AuPoint eye;
	if(radiusHi > 0. && OrbitBound(re, m_Atmosphere) && OrbitEye(pmv, eye))
	{
		OrbitCapBuild(re, m_Atmosphere, m_AtmCap, true);
		double d = eye.Length();
		if(!m_AtmCap.failed && m_AtmCap.rIn > 0. && d > 0.)
		{
			double theta = -1.;
			bool external = false;
			if(shell && d > m_AtmCap.rhoMax*radiusHi*1.0001 && OrbitDrawsOutside(re, pmv, eye, m_AtmCap.orient))
			{
				theta = acos(MIN(1., m_AtmCap.rIn*radiusHi/d)) + ORBIT_CAP_MARGIN;
				if(m_AtmCap.indexBuffer)
				{
					if(OrbitCapSelectCones(m_AtmCap, eye/d, theta, false))
						m_Atmosphere.DrawGLSpareMulti(m_AtmCap.drawIndexCounts.constData(), m_AtmCap.drawOffsets.constData(),
								m_AtmCap.drawOffsets.count());
					else
						m_Atmosphere.DrawGL();
					return;
				}
			}
			else if(m_NearCapDrew && m_NearCap.rIn > 0. && d > m_NearCap.rhoMax*1.0001 && OrbitDepthHides(re, false))
			{
				theta = acos(m_NearCap.rIn/d) + acos(MIN(1., m_NearCap.rIn/(m_AtmCap.rhoMax*radiusHi))) + ORBIT_CAP_MARGIN;
				external = true;
			}
			if(theta >= 0. && OrbitCapSelect(m_AtmCap, eye/d, theta, external))
			{
				m_Atmosphere.DrawGLRanges(m_AtmCap.drawFirsts.constData(), m_AtmCap.drawCounts.constData(),
						m_AtmCap.drawFirsts.count());
				return;
			}
		}
	}
	m_Atmosphere.DrawGL();
}

static void BuildSeaPatches(AuGLVAO& vao, AuSeaPatches& patches, const GLfloat* pos, int triangles)
{
	enum { Bands = 32, Segments = 64 };
	patches = AuSeaPatches();
	QVector<QVector<GLuint> > buckets(Bands*Segments);
	for(int t=0; t<triangles; t++)
	{
		const float* a = pos + t*9;
		double x = a[0] + a[3] + a[6], y = a[1] + a[4] + a[7], z = a[2] + a[5] + a[8];
		double len = sqrt(x*x + y*y + z*z);
		if(len <= 0.)
			continue;
		double lat = asin(MAX(MIN(1., z/len), -1.));
		double lon = atan2(y, x);
		int band = MAX(MIN(Bands - 1, (int)((lat/PI + .5)*Bands)), 0);
		int segment = MAX(MIN(Segments - 1, (int)((lon/(2*PI) + .5)*Segments)), 0);
		QVector<GLuint>& bucket = buckets[band*Segments + segment];
		bucket << (GLuint)(t*3) << (GLuint)(t*3 + 1) << (GLuint)(t*3 + 2);
	}
	QVector<GLuint> indices;
	for(int b=0; b<buckets.count(); b++)
	{
		const QVector<GLuint>& bucket = buckets.at(b);
		if(bucket.isEmpty())
			continue;
		double lo[3] = { 1e30, 1e30, 1e30 }, hi[3] = { -1e30, -1e30, -1e30 };
		for(int i=0; i<bucket.count(); i++)
		{
			const GLuint v = bucket[i];
			for(int c=0; c<3; c++)
			{
				lo[c] = MIN(lo[c], (double)pos[v*3 + c]);
				hi[c] = MAX((double)pos[v*3 + c], hi[c]);
			}
		}
		const AuPoint center((lo[0] + hi[0])*.5, (lo[1] + hi[1])*.5, (lo[2] + hi[2])*.5);
		double r2 = 0.;
		for(int i=0; i<bucket.count(); i++)
		{
			const GLuint v = bucket[i];
			double dx = pos[v*3] - center.x, dy = pos[v*3 + 1] - center.y, dz = pos[v*3 + 2] - center.z;
			r2 = MAX(dx*dx + dy*dy + dz*dz, r2);
		}
		patches.firsts.append((qintptr)(indices.count()*sizeof(GLuint)));
		patches.counts.append(bucket.count());
		patches.centers.append(center);
		patches.radii.append((float)sqrt(r2));
		indices += bucket;
	}
	if(indices.isEmpty())
	{
		patches = AuSeaPatches();
		return;
	}
	vao.SetSpareIndices(indices);
}

// Render the sea surface.
// Lights have already been set up.
// View and World transforms have already been set up.
// This model is only displayed when the viewer is in the atmosphere.
void DaWorldGlobe::RenderSeaGlobe(const AuMatrix4x4& projection, const AuMatrix4x4& model, AuGLEffects& re,
		bool bothLayers, float illumination, float ambientLight, bool showUndersideOfSurface, float fogDensity,
		float fogR, float fogG, float fogB, bool topDownView)
{
	AuGpuPassScope gpuPass(AuPerfTimers::GP_Water);
	if(g_Au.m_DebugSwitches & 0x00000400)
		return;

	if(!m_SeaGlobe.VAO() || (bothLayers && !m_UnderseaGlobe.VAO()))
	{
		// We need to create one or both of the sea globe vertex array objects.
		// Tessellate a globe for the sea surfaces. This tessellation only expresses latitude and longitude, not altitude of points.
		//qDebug() << "DaWorldGlobe::RenderSeaGlobe" << Id() << Name() << "tessellating...";
		AuGlobeLLTriList seaTris;
		seaTris.CreateGlobeTriangles(SeaLevelEquatorDivisions()*6);
		//qDebug() << "DaWorldGlobe::RenderSeaGlobe" << Id() << Name() << "done tessellating" << seaTris.count() << "tris";

		double radius = SeaLevelRadius();

		if(!m_SeaGlobe.VAO())
		{
			// Create the sea surface globe vertex array object.
			int texreps = SeaLevelEquatorDivisions() * 3;			// More than the lower layer makes this layer move more quickly.

			// Turn the globe tessellation into globe surface triangles with 3D coordinates and texture coordinates.
			QList<AuGlobeTriTex> tris;							// Triangles that make up this model.
			for(AuGlobeLLTriList::const_iterator ti = seaTris.cbegin(); ti != seaTris.cend(); ti++)
			{
				//if(VirginTerrainAltitudeMSL((*ti).m_LL0) > 1 &&
						//VirginTerrainAltitudeMSL((*ti).m_LL1) > 1 &&
						//VirginTerrainAltitudeMSL((*ti).m_LL2) > 1)
					//continue;

				// Calculate triangle vertex coordinates.
				AuPoint terCoord0 = (*ti).m_LL0.GlobeLocation(radius);
				AuPoint terCoord1 = (*ti).m_LL1.GlobeLocation(radius);
				AuPoint terCoord2 = (*ti).m_LL2.GlobeLocation(radius);

				// Wrap texture properly at the seam.
				float ll0long = (*ti).m_LL0.Longitude();
				if(FuzzyEquals((float)(*ti).m_LL0.Longitude(), -PIf) && ((*ti).m_LL1.Longitude() > 0 || (*ti).m_LL2.Longitude() > 0))
					ll0long = PIf;
				float ll1long = (*ti).m_LL1.Longitude();
				if(FuzzyEquals((float)(*ti).m_LL1.Longitude(), -PIf) && ((*ti).m_LL0.Longitude() > 0 || (*ti).m_LL2.Longitude() > 0))
					ll1long = PIf;
				float ll2long = (*ti).m_LL2.Longitude();
				if(FuzzyEquals((float)(*ti).m_LL2.Longitude(), -PIf) && ((*ti).m_LL0.Longitude() > 0 || (*ti).m_LL1.Longitude() > 0))
					ll2long = PIf;

				// Calculate texture coordinates.
				QPointF terTex0;
				terTex0.setX((ll0long)/(PIf*2) * texreps * cosf((*ti).m_LL0.Latitude()));
				terTex0.setY(((*ti).m_LL0.Latitude() + PIf/2)/PIf * texreps);
				QPointF terTex1;
				terTex1.setX((ll1long)/(PIf*2) * texreps * cosf((*ti).m_LL1.Latitude()));
				terTex1.setY(((*ti).m_LL1.Latitude() + PIf/2)/PIf * texreps);
				QPointF terTex2;
				terTex2.setX((ll2long)/(PIf*2) * texreps * cosf((*ti).m_LL2.Latitude()));
				terTex2.setY(((*ti).m_LL2.Latitude() + PIf/2)/PIf * texreps);

				// Construct a globe triangle.
				AuGlobeTriTex tri;
				tri.m_Vert0 = AuGlobeVertTex(terCoord0, terTex0);
				tri.m_Vert1 = AuGlobeVertTex(terCoord1, terTex1);
				tri.m_Vert2 = AuGlobeVertTex(terCoord2, terTex2);

				// Append the globe triangle to the list.
				tris.append(tri);
			}

			// Store count of triangles in the far globe vertex array object.
			unsigned int vertices = tris.count()*3;

			// Copy surface triangles into gl array buffers.
			GLfloat* globePos = new GLfloat[vertices*3];		// vertices for triangles that make up the model.
			GLfloat* globeTex = new GLfloat[vertices*2];		// texture coords for each of the vertices
			GLfloat* globeTan = new GLfloat[vertices*3];		// tangent vectors

			unsigned int globePosIdx = 0;
			unsigned int globeTexIdx = 0;
			unsigned int globeTanIdx = 0;
			for(QList<AuGlobeTriTex>::const_iterator vi = tris.cbegin(); vi != tris.cend(); vi++)
			{
				// Calculate tangent vectors.
				AuPoint n0 = (*vi).m_Vert0.m_Loc;
				n0.Unit();
				AuPoint t0;
				n0.ArbitraryAxis(t0);
				AuPoint n1 = (*vi).m_Vert1.m_Loc;
				n1.Unit();
				AuPoint t1;
				n1.ArbitraryAxis(t1);
				AuPoint n2 = (*vi).m_Vert2.m_Loc;
				n2.Unit();
				AuPoint t2;
				n2.ArbitraryAxis(t2);

				globePos[globePosIdx++] = (float)(*vi).m_Vert0.m_Loc.x;
				globePos[globePosIdx++] = (float)(*vi).m_Vert0.m_Loc.y;
				globePos[globePosIdx++] = (float)(*vi).m_Vert0.m_Loc.z;

				globeTex[globeTexIdx++] = (*vi).m_Vert0.m_TexCoord.x();
				globeTex[globeTexIdx++] = (*vi).m_Vert0.m_TexCoord.y();

				globeTan[globeTanIdx++] = (float)t0.x;
				globeTan[globeTanIdx++] = (float)t0.y;
				globeTan[globeTanIdx++] = (float)t0.z;

				globePos[globePosIdx++] = (float)(*vi).m_Vert1.m_Loc.x;
				globePos[globePosIdx++] = (float)(*vi).m_Vert1.m_Loc.y;
				globePos[globePosIdx++] = (float)(*vi).m_Vert1.m_Loc.z;

				globeTex[globeTexIdx++] = (*vi).m_Vert1.m_TexCoord.x();
				globeTex[globeTexIdx++] = (*vi).m_Vert1.m_TexCoord.y();

				globeTan[globeTanIdx++] = (float)t1.x;
				globeTan[globeTanIdx++] = (float)t1.y;
				globeTan[globeTanIdx++] = (float)t1.z;

				globePos[globePosIdx++] = (float)(*vi).m_Vert2.m_Loc.x;
				globePos[globePosIdx++] = (float)(*vi).m_Vert2.m_Loc.y;
				globePos[globePosIdx++] = (float)(*vi).m_Vert2.m_Loc.z;

				globeTex[globeTexIdx++] = (*vi).m_Vert2.m_TexCoord.x();
				globeTex[globeTexIdx++] = (*vi).m_Vert2.m_TexCoord.y();

				globeTan[globeTanIdx++] = (float)t2.x;
				globeTan[globeTanIdx++] = (float)t2.y;
				globeTan[globeTanIdx++] = (float)t2.z;
			}

			// Generate vertex array(s) for this object. We only need one.
			m_SeaGlobe.CreateGL(re, vertices, 3);

			// Select vertex array to construct.
			m_SeaGlobe.SelectGL();

			// bind buffer for vertices and copy data into buffer.
			re.glBindBuffer(GL_ARRAY_BUFFER, m_SeaGlobe.Buffer(0));
			re.glBufferData(GL_ARRAY_BUFFER, globePosIdx*sizeof(GLfloat), globePos, GL_STATIC_DRAW);
			re.glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);		// Describe the data in the buffer.

			// bind buffer for colors and copy data into buffer.
			re.glBindBuffer(GL_ARRAY_BUFFER, m_SeaGlobe.Buffer(1));
			re.glBufferData(GL_ARRAY_BUFFER, globeTexIdx*sizeof(GLfloat), globeTex, GL_STATIC_DRAW);
			re.glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, 0);		// Describe the data in the buffer.

			// bind buffer for tangent vectors and copy data into buffer.
			re.glBindBuffer(GL_ARRAY_BUFFER, m_SeaGlobe.Buffer(2));
			re.glBufferData(GL_ARRAY_BUFFER, globeTanIdx*sizeof(GLfloat), globeTan, GL_STATIC_DRAW);
			re.glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, 0, 0);		// Describe the data in the buffer.

			re.glBindBuffer(GL_ARRAY_BUFFER, 0);

			// Disable the vertex array object.
			m_SeaGlobe.DeselectGL();
			BuildSeaPatches(m_SeaGlobe, m_SeaPatches, globePos, (int)(vertices/3));

			delete [] globePos;
			delete [] globeTex;
			delete [] globeTan;
		}

		// Sometimes we need to obscure the sea bottom.
		// This is done by displaying an opaque darker smaller copy of the sea surface model.
		if(bothLayers && !m_UnderseaGlobe.VAO())
		{
			// Create the undersea subsurface globe vertex array object.
			seaTris.CreateGlobeTriangles(SeaLevelEquatorDivisions());
			int texreps = SeaLevelEquatorDivisions();				// Less than the upper layer makes this layer move more slowly.

			switch(OrbitZone())
			{
			case OZONE_Inferno:
				// NOTE: This radius drop must always be at least the distance between the viewer's eye position and body cg.
				radius -= 4;			// depth of opaque lower lava layer
				break;
			case OZONE_Inner:
			case OZONE_Habitable:
			case OZONE_Outer:
				radius -= 7;			// depth of opaque lower water layer
				break;
			case OZONE_Frigid:
			case OZONE_Penumbral:
				radius -= 5;			// depth of opaque lower liquid layer
				break;
			case OZONE_DeepSpace:
				break;
			}

			// Turn the globe tessellation into globe surface triangles with 3D coordinates and texture coordinates.
			QList<AuGlobeTriTex> tris;							// Triangles that make up this model.
			for(AuGlobeLLTriList::const_iterator ti = seaTris.cbegin(); ti != seaTris.cend(); ti++)
			{
				//if(VirginTerrainAltitudeMSL((*ti).m_LL0) > 1 &&
						//VirginTerrainAltitudeMSL((*ti).m_LL1) > 1 &&
						//VirginTerrainAltitudeMSL((*ti).m_LL2) > 1)
					//continue;

				// Calculate triangle vertex coordinates.
				AuPoint terCoord0 = (*ti).m_LL0.GlobeLocation(radius);
				AuPoint terCoord1 = (*ti).m_LL1.GlobeLocation(radius);
				AuPoint terCoord2 = (*ti).m_LL2.GlobeLocation(radius);

				// Wrap texture properly at the seam.
				float ll0long = (*ti).m_LL0.Longitude();
				if(FuzzyEquals((float)(*ti).m_LL0.Longitude(), -PIf) && ((*ti).m_LL1.Longitude() > 0 || (*ti).m_LL2.Longitude() > 0))
					ll0long = PIf;
				float ll1long = (*ti).m_LL1.Longitude();
				if(FuzzyEquals((float)(*ti).m_LL1.Longitude(), -PIf) && ((*ti).m_LL0.Longitude() > 0 || (*ti).m_LL2.Longitude() > 0))
					ll1long = PIf;
				float ll2long = (*ti).m_LL2.Longitude();
				if(FuzzyEquals((float)(*ti).m_LL2.Longitude(), -PIf) && ((*ti).m_LL0.Longitude() > 0 || (*ti).m_LL1.Longitude() > 0))
					ll2long = PIf;

				// Calculate texture coordinates.
				QPointF terTex0;
				terTex0.setX((ll0long)/(PIf*2) * texreps * cosf((*ti).m_LL0.Latitude()));
				terTex0.setY(((*ti).m_LL0.Latitude() + PIf/2)/PIf * texreps);
				QPointF terTex1;
				terTex1.setX((ll1long)/(PIf*2) * texreps * cosf((*ti).m_LL1.Latitude()));
				terTex1.setY(((*ti).m_LL1.Latitude() + PIf/2)/PIf * texreps);
				QPointF terTex2;
				terTex2.setX((ll2long)/(PIf*2) * texreps * cosf((*ti).m_LL2.Latitude()));
				terTex2.setY(((*ti).m_LL2.Latitude() + PIf/2)/PIf * texreps);

				// Construct a globe triangle.
				AuGlobeTriTex tri;
				tri.m_Vert0 = AuGlobeVertTex(terCoord0, terTex0);
				tri.m_Vert1 = AuGlobeVertTex(terCoord1, terTex1);
				tri.m_Vert2 = AuGlobeVertTex(terCoord2, terTex2);

				// Append the globe triangle to the list.
				tris.append(tri);
			}

			// Store count of triangles in the far globe vertex array object.
			unsigned int vertices = tris.count()*3;

			// Copy surface triangles into gl array buffers.
			GLfloat* globePos = new GLfloat[vertices*3];		// vertices for triangles that make up the model.
			GLfloat* globeTex = new GLfloat[vertices*2];		// texture coords for each of the vertices
			GLfloat* globeTan = new GLfloat[vertices*3];		// tangent vectors

			unsigned int globePosIdx = 0;
			unsigned int globeTexIdx = 0;
			unsigned int globeTanIdx = 0;
			for(QList<AuGlobeTriTex>::const_iterator vi = tris.cbegin(); vi != tris.cend(); vi++)
			{
				// Calculate tangent vectors.
				AuPoint n0 = (*vi).m_Vert0.m_Loc;
				n0.Unit();
				AuPoint t0;
				n0.ArbitraryAxis(t0);
				AuPoint n1 = (*vi).m_Vert1.m_Loc;
				n1.Unit();
				AuPoint t1;
				n1.ArbitraryAxis(t1);
				AuPoint n2 = (*vi).m_Vert2.m_Loc;
				n2.Unit();
				AuPoint t2;
				n2.ArbitraryAxis(t2);

				globePos[globePosIdx++] = (float)(*vi).m_Vert0.m_Loc.x;
				globePos[globePosIdx++] = (float)(*vi).m_Vert0.m_Loc.y;
				globePos[globePosIdx++] = (float)(*vi).m_Vert0.m_Loc.z;

				globeTex[globeTexIdx++] = (*vi).m_Vert0.m_TexCoord.x();
				globeTex[globeTexIdx++] = (*vi).m_Vert0.m_TexCoord.y();

				globeTan[globeTanIdx++] = (float)t0.x;
				globeTan[globeTanIdx++] = (float)t0.y;
				globeTan[globeTanIdx++] = (float)t0.z;

				globePos[globePosIdx++] = (float)(*vi).m_Vert1.m_Loc.x;
				globePos[globePosIdx++] = (float)(*vi).m_Vert1.m_Loc.y;
				globePos[globePosIdx++] = (float)(*vi).m_Vert1.m_Loc.z;

				globeTex[globeTexIdx++] = (*vi).m_Vert1.m_TexCoord.x();
				globeTex[globeTexIdx++] = (*vi).m_Vert1.m_TexCoord.y();

				globeTan[globeTanIdx++] = (float)t1.x;
				globeTan[globeTanIdx++] = (float)t1.y;
				globeTan[globeTanIdx++] = (float)t1.z;

				globePos[globePosIdx++] = (float)(*vi).m_Vert2.m_Loc.x;
				globePos[globePosIdx++] = (float)(*vi).m_Vert2.m_Loc.y;
				globePos[globePosIdx++] = (float)(*vi).m_Vert2.m_Loc.z;

				globeTex[globeTexIdx++] = (*vi).m_Vert2.m_TexCoord.x();
				globeTex[globeTexIdx++] = (*vi).m_Vert2.m_TexCoord.y();

				globeTan[globeTanIdx++] = (float)t2.x;
				globeTan[globeTanIdx++] = (float)t2.y;
				globeTan[globeTanIdx++] = (float)t2.z;
			}

			// Generate vertex array(s) for this object. We only need one.
			m_UnderseaGlobe.CreateGL(re, vertices, 3);

			// Select vertex array to construct.
			m_UnderseaGlobe.SelectGL();

			// bind buffer for vertices and copy data into buffer.
			re.glBindBuffer(GL_ARRAY_BUFFER, m_UnderseaGlobe.Buffer(0));
			re.glBufferData(GL_ARRAY_BUFFER, globePosIdx*sizeof(GLfloat), globePos, GL_STATIC_DRAW);
			re.glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);		// Describe the data in the buffer.

			// bind buffer for colors and copy data into buffer.
			re.glBindBuffer(GL_ARRAY_BUFFER, m_UnderseaGlobe.Buffer(1));
			re.glBufferData(GL_ARRAY_BUFFER, globeTexIdx*sizeof(GLfloat), globeTex, GL_STATIC_DRAW);
			re.glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, 0);		// Describe the data in the buffer.

			// bind buffer for colors and copy data into buffer.
			re.glBindBuffer(GL_ARRAY_BUFFER, m_UnderseaGlobe.Buffer(2));
			re.glBufferData(GL_ARRAY_BUFFER, globeTanIdx*sizeof(GLfloat), globeTan, GL_STATIC_DRAW);
			re.glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, 0, 0);		// Describe the data in the buffer.

			re.glBindBuffer(GL_ARRAY_BUFFER, 0);

			// Disable the vertex array object.
			m_UnderseaGlobe.DeselectGL();

			delete [] globePos;
			delete [] globeTex;
			delete [] globeTan;
		}
	}

	if(g_Au.BumpMapSeas())
	{
		// Use bump mapping.
		if(OrbitZone() == OZONE_Inferno)
		{
			if(bothLayers)
			{
				// Display the opaque lower layer without costly bump mapping or blending.
				// Render the lava globe vertex array object.
				re.GLSL().LavaNoBumpShader().Select(projection);
				re.GLSL().LavaNoBumpShader().SetModelView(model);
				re.GLSL().LavaNoBumpShader().SetTexture(s_texSea[OrbitZone()]);
				re.GLSL().LavaNoBumpShader().SetTexOffset(m_WaterOffX/5, m_WaterOffY/5);
				re.GLSL().LavaNoBumpShader().SetFog(fogDensity, fogR, fogG, fogB);

				// Set eye position in object space for specular lighting calculations.
				AuPoint eyeLoc = model.UnProject(re.EyeLocation());
				re.GLSL().LavaNoBumpShader().SetEyeLocation(eyeLoc.x, eyeLoc.y, eyeLoc.z);

				// Ambient light
				re.GLSL().LavaNoBumpShader().SetAmbientLight(ambientLight);

				re.GLSL().LavaNoBumpShader().SetShadowBodiesLocal(model);

				// Suns
				for(int sunIndex=0; sunIndex<MAX_SUNS; sunIndex++)
				{
					// Sun location was stored in eye space. Shaders want it in the space of this object for lighting calculations.
					const AuGLSun& sun = re.Sun(sunIndex);
					AuPoint sunLoc = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);	// Sun location relative to me.

					// Configure shader for object space lighting.
					re.GLSL().LavaNoBumpShader().SetSun(sunIndex, sun.m_Enabled, sun.m_Attenuation, sun.m_ColorR, sun.m_ColorG,
							sun.m_ColorB, sunLoc.x, sunLoc.y, sunLoc.z, sun.m_DiskRadius);
				}

				// Point lights
				for(unsigned int lightIndex=0; lightIndex<re.MaxLights(); lightIndex++)
				{
					// Light location was stored in eye space. Shaders want it in the space of this object for lighting calculations.
					const AuGLLight& light = re.Light(lightIndex);
					AuPoint lightLoc = model.UnProject(light.m_Position);					// Light location relative to me.
					AuPoint spotDir;
					if(!light.m_Direction.IsZero())
						spotDir = model.UnProjectVector(light.m_Direction);					// Light direction relative to me.

					// Configure shader for object space lighting.
					re.GLSL().LavaNoBumpShader().SetLight(lightIndex, light.m_bEnabled, light.m_kL, light.m_kQ, light.m_ColorR,
							light.m_ColorG, light.m_ColorB, lightLoc.x, lightLoc.y, lightLoc.z,
							light.m_cosOuter, light.m_cosInner, spotDir.x, spotDir.y, spotDir.z);
				}

				// Display the opaque lower layer.
				m_UnderseaGlobe.SelectGL();
				m_UnderseaGlobe.DrawGL();
				m_UnderseaGlobe.DeselectGL();

				re.GLSL().LavaNoBumpShader().Deselect();
			}

			if(AuVolClouds::WaterMode() < 0)
				AuVolClouds::SetWaterMode(g_Au.Settings().readNumEntry("/Settings/WaterMode", 1));
			if(AuVolClouds::WaterMode() > 0 && !showUndersideOfSurface && bothLayers)
			{
				AuVolSea sea;
				memset(&sea, 0, sizeof(sea));
				sea.texSea = s_texSea[OrbitZone()];
				sea.texBump = s_texSeaN[OrbitZone()];
				sea.fog[0] = fogDensity;
				sea.fog[1] = fogR;
				sea.fog[2] = fogG;
				sea.fog[3] = fogB;
				sea.ambient = ambientLight;
				sea.seaRadius = (float)SeaLevelRadius();
				sea.gravity = 32.f;
				sea.lava = true;
				sea.patches = &m_SeaPatches;
				if(re.VolClouds()->DrawSea(sea, m_SeaGlobe, projection, model))
					return;
			}

			// Render the lava globe vertex array object.
			re.GLSL().LavaShader().Select(projection);
			re.GLSL().LavaShader().SetModelView(model);
			re.GLSL().LavaShader().SetShadowBodiesLocal(model);
			re.GLSL().LavaShader().SetTexture(s_texSea[OrbitZone()]);
			re.GLSL().LavaShader().SetBumpMap(s_texSeaN[OrbitZone()]);
			re.GLSL().LavaShader().SetTexOffset(m_WaterOffX/5, m_WaterOffY/5);
			re.GLSL().LavaShader().SetFog(fogDensity, fogR, fogG, fogB);

			// Set eye position in object space for specular lighting calculations.
			AuPoint eyeLoc = model.UnProject(re.EyeLocation());
			re.GLSL().LavaShader().SetEyeLocation(eyeLoc.x, eyeLoc.y, eyeLoc.z);

			// Ambient light
			re.GLSL().LavaShader().SetAmbientLight(ambientLight);

			// Suns
			for(int sunIndex=0; sunIndex<MAX_SUNS; sunIndex++)
			{
				// Sun location was stored in eye space. Shaders want it in the space of this object for lighting calculations.
				const AuGLSun& sun = re.Sun(sunIndex);
				AuPoint sunLoc = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);	// Sun location relative to me.

				// Configure shader for object space lighting.
				re.GLSL().LavaShader().SetSun(sunIndex, sun.m_Enabled, sun.m_Attenuation, sun.m_ColorR, sun.m_ColorG,
						sun.m_ColorB, sunLoc.x, sunLoc.y, sunLoc.z, sun.m_DiskRadius);
			}

			// Point lights
			for(unsigned int lightIndex=0; lightIndex<re.MaxLights(); lightIndex++)
			{
				// Light location was stored in eye space. Shaders want it in the space of this object for lighting calculations.
				const AuGLLight& light = re.Light(lightIndex);
				AuPoint lightLoc = model.UnProject(light.m_Position);					// Light location relative to me.
				AuPoint spotDir;
				if(!light.m_Direction.IsZero())
					spotDir = model.UnProjectVector(light.m_Direction);					// Light direction relative to me.

				// Configure shader for object space lighting.
				re.GLSL().LavaShader().SetLight(lightIndex, light.m_bEnabled, light.m_kL, light.m_kQ, light.m_ColorR, light.m_ColorG,
						light.m_ColorB, lightLoc.x, lightLoc.y, lightLoc.z,
						light.m_cosOuter, light.m_cosInner, spotDir.x, spotDir.y, spotDir.z);
			}

			// Prepare for rendering the sea surface.
			// Face culling is disabled in situations that enable the viewer to see the underside of the transparent surface layer,
			// such as when the camera is close to the water line.
			if(showUndersideOfSurface)
				re.glDisable(GL_CULL_FACE);

			// Inferno zone. Lava is not transparent.
			m_SeaGlobe.SelectGL();
			m_SeaGlobe.DrawGL();
			m_SeaGlobe.DeselectGL();

			// Restore face culling if we changed it.
			if(showUndersideOfSurface)
				re.glEnable(GL_CULL_FACE);

			re.GLSL().LavaShader().Deselect();
		}
		else
		{
			if(!bothLayers && topDownView)
			{
				// Render with aperture.
				// Render the sea globe vertex array object.
				re.GLSL().WaterShader().Select(projection);
				re.GLSL().WaterShader().SetModelView(model);
				re.GLSL().WaterShader().SetShadowBodiesLocal(model);
				re.GLSL().WaterShader().SetTexture(s_texSea[OrbitZone()]);
				{
					float seaTint[4];
					GetSeaTint(*this, seaTint);
					re.GLSL().WaterShader().SetSeaTint(seaTint);
				}
				re.GLSL().WaterShader().SetBumpMap(s_texSeaN[OrbitZone()]);
				re.GLSL().WaterShader().SetTexOffset(m_WaterOffX/5, m_WaterOffY/5);
				re.GLSL().WaterShader().SetFog(fogDensity, fogR, fogG, fogB);

				// Set eye position in object space for specular lighting calculations.
				AuPoint eyeLoc = model.UnProject(re.EyeLocation());
				re.GLSL().WaterShader().SetEyeLocation(eyeLoc.x, eyeLoc.y, eyeLoc.z);

				// Top down view aperture.
				float arcAngle = 250*FeetPerMeter() / GlobeRadius();	// Angle of arc to the detailed terrain creation range.
				float clipCos = cosf(arcAngle);
				AuPoint clipUp = eyeLoc;
				clipUp.Unit();
				re.GLSL().WaterShader().SetClip(clipCos, clipUp.x, clipUp.y, clipUp.z);

				// Suns
				for(int sunIndex=0; sunIndex<MAX_SUNS; sunIndex++)
				{
					// Sun location was stored in eye space. Shaders want it in the space of this object for lighting calculations.
					const AuGLSun& sun = re.Sun(sunIndex);
					AuPoint sunLoc = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);	// Sun location relative to me.

					// Configure shader for object space lighting.
					re.GLSL().WaterShader().SetSun(sunIndex, sun.m_Enabled, sun.m_Attenuation, sun.m_ColorR, sun.m_ColorG,
							sun.m_ColorB, sunLoc.x, sunLoc.y, sunLoc.z, sun.m_DiskRadius);
				}

				// Point lights
				for(unsigned int lightIndex=0; lightIndex<re.MaxLights(); lightIndex++)
				{
					// Light location was stored in eye space. Shaders want it in the space of this object for lighting calculations.
					const AuGLLight& light = re.Light(lightIndex);
					AuPoint lightLoc = model.UnProject(light.m_Position);					// Light location relative to me.
					AuPoint spotDir;
					if(!light.m_Direction.IsZero())
						spotDir = model.UnProjectVector(light.m_Direction);					// Light direction relative to me.

					// Configure shader for object space lighting.
					re.GLSL().WaterShader().SetLight(lightIndex, light.m_bEnabled, light.m_kL, light.m_kQ, light.m_ColorR,
							light.m_ColorG, light.m_ColorB, lightLoc.x, lightLoc.y, lightLoc.z,
							light.m_cosOuter, light.m_cosInner, spotDir.x, spotDir.y, spotDir.z);
				}

				// Prepare for rendering the sea surface.
				// Face culling is disabled in situations that enable the viewer to see the underside of the transparent surface layer,
				// such as when the camera is close to the water line.
				if(showUndersideOfSurface)
					re.glDisable(GL_CULL_FACE);

				// Prepare for rendering sea surface transparently.
				re.GLSL().WaterShader().SetOpacity(WaterOpacity(illumination));

				// Ambient light is modulated to 80% so the noon-day sun doesn't wash out all detail.
				re.GLSL().WaterShader().SetAmbientLight(illumination*.8f);

				// Alpha blending is enabled for transparent effect.
				re.glEnable(GL_BLEND);
				re.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

				m_SeaGlobe.SelectGL();
				m_SeaGlobe.DrawGL();
				m_SeaGlobe.DeselectGL();

				re.glDisable(GL_BLEND);

				// Restore face culling if we changed it.
				if(showUndersideOfSurface)
					re.glEnable(GL_CULL_FACE);

				re.GLSL().WaterShader().Deselect();
			}
			else
			{
				// No aperture.
				if(bothLayers)
				{
					// Display the opaque lower layer without costly bump mapping or blending.
					// Render the sea globe vertex array object.
					re.GLSL().WaterNoBumpNoHoleShader().Select(projection);
					re.GLSL().WaterNoBumpNoHoleShader().SetModelView(model);
					re.GLSL().WaterNoBumpNoHoleShader().SetTexture(s_texSea[OrbitZone()]);
					re.GLSL().WaterNoBumpNoHoleShader().SetTexOffset(m_WaterOffX/5, m_WaterOffY/5);
					re.GLSL().WaterNoBumpNoHoleShader().SetOpacity(1);
					re.GLSL().WaterNoBumpNoHoleShader().SetFog(fogDensity, fogR, fogG, fogB);

					// Set eye position in object space for specular lighting calculations.
					AuPoint eyeLoc = model.UnProject(re.EyeLocation());
					re.GLSL().WaterNoBumpNoHoleShader().SetEyeLocation(eyeLoc.x, eyeLoc.y, eyeLoc.z);

					// Ambient light
					re.GLSL().WaterNoBumpNoHoleShader().SetAmbientLight(ambientLight);

					re.GLSL().WaterNoBumpNoHoleShader().SetShadowBodiesLocal(model);

					// Suns
					for(int sunIndex=0; sunIndex<MAX_SUNS; sunIndex++)
					{
						// Sun location was stored in eye space. Shaders want it in the space of this object.
						const AuGLSun& sun = re.Sun(sunIndex);
						AuPoint sunLoc = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);	// Sun location relative to me.

						// Configure shader for object space lighting.
						re.GLSL().WaterNoBumpNoHoleShader().SetSun(sunIndex, sun.m_Enabled, sun.m_Attenuation, sun.m_ColorR,
								sun.m_ColorG, sun.m_ColorB, sunLoc.x, sunLoc.y, sunLoc.z, sun.m_DiskRadius);
					}

					// Point lights
					for(unsigned int lightIndex=0; lightIndex<re.MaxLights(); lightIndex++)
					{
						// Light location was stored in eye space. Shaders want it in the space of this object.
						const AuGLLight& light = re.Light(lightIndex);
						AuPoint lightLoc = model.UnProject(light.m_Position);					// Light location relative to me.
						AuPoint spotDir;
						if(!light.m_Direction.IsZero())
							spotDir = model.UnProjectVector(light.m_Direction);					// Light direction relative to me.

						// Configure shader for object space lighting.
						re.GLSL().WaterNoBumpNoHoleShader().SetLight(lightIndex, light.m_bEnabled, light.m_kL, light.m_kQ,
								light.m_ColorR, light.m_ColorG, light.m_ColorB, lightLoc.x, lightLoc.y, lightLoc.z,
								light.m_cosOuter, light.m_cosInner, spotDir.x, spotDir.y, spotDir.z);
					}

					// Display the opaque lower layer.
					if(AuVolClouds::WaterMode() < 0)
						AuVolClouds::SetWaterMode(g_Au.Settings().readNumEntry("/Settings/WaterMode", 1));
					bool newWaterHere = AuVolClouds::WaterMode() > 0 && !showUndersideOfSurface &&
							AuPoint(model.UnProject(re.EyeLocation())).Length() > SeaLevelRadius();
					if(!newWaterHere)
					{
						m_UnderseaGlobe.SelectGL();
						m_UnderseaGlobe.DrawGL();
						m_UnderseaGlobe.DeselectGL();
					}

					re.GLSL().WaterNoBumpNoHoleShader().Deselect();
				}

				if(AuVolClouds::WaterMode() < 0)
					AuVolClouds::SetWaterMode(g_Au.Settings().readNumEntry("/Settings/WaterMode", 1));
				if(AuVolClouds::WaterMode() > 0 && !showUndersideOfSurface &&
						AuPoint(model.UnProject(re.EyeLocation())).Length() > SeaLevelRadius())
				{
					AuVolSea sea;
					sea.texSea = s_texSea[OrbitZone()];
					sea.texBump = s_texSeaN[OrbitZone()];
					sea.texWx = HasAtmosphere() ? m_glTexWx : 0;
					GetSeaTint(*this, sea.tint);
					sea.texOff[0] = m_WaterOffX/5;
					sea.texOff[1] = m_WaterOffY/5;
					sea.fog[0] = fogDensity;
					sea.fog[1] = fogR;
					sea.fog[2] = fogG;
					sea.fog[3] = fogB;
					QColor seaAir = HasAtmosphere() ? AtmosphereColor() : QColor(0, 0, 0);
					sea.air[0] = (float)seaAir.redF();
					sea.air[1] = (float)seaAir.greenF();
					sea.air[2] = (float)seaAir.blueF();
					sea.ambient = illumination*.8f;
					sea.skyLevel = illumination;
					sea.offWx[0] = m_WxSPOffset;
					sea.offWx[1] = m_WxVPOffset;
					sea.minWx[0] = m_WxMinSP;
					sea.minWx[1] = m_WxMinVP;
					sea.maxWx[0] = m_WxMaxSP;
					sea.maxWx[1] = m_WxMaxVP;
					sea.cloudRadius = HasAtmosphere() ? SeaLevelAltitude() + m_Wx.LayerAltitude(*this,
							AuWeather::LowClouds) : 0.f;
					AuPoint seaEye = model.UnProject(re.EyeLocation());
					QPointF seaWind = WindAt(AuGlobeLLF((float)atan2(seaEye.y, seaEye.x),
							(float)asin(seaEye.z/seaEye.Length())));
					sea.windE = (float)seaWind.x();
					sea.windN = (float)seaWind.y();
					sea.storm = WxProfile().storm;
					sea.seaRadius = (float)SeaLevelRadius();
					sea.ringR = 0.f;
					sea.gravity = (float)Gravity(SeaLevelRadius());
					sea.thick = OrbitZone() == OZONE_Frigid;
					sea.lava = false;
					{
						float rh = 0.f, oat = 0.f, bar = 0.f, intensity = 0.f;
						WeatherAt(AuGlobeLLF((float)atan2(seaEye.y, seaEye.x), (float)asin(seaEye.z/seaEye.Length())), 0.f, rh, oat, bar);
						int condition = WxProfile().Condition(rh, oat, sqrtf(sea.windE*sea.windE + sea.windN*sea.windN), intensity);
						sea.rain = (condition == AuWxProfile::WXC_Rain || condition == AuWxProfile::WXC_Storm) && oat > 0.f
								? MIN(1.f, .4f + intensity) : 0.f;
					}
					sea.patches = &m_SeaPatches;
					if(re.VolClouds()->DrawSea(sea, m_SeaGlobe, projection, model))
						return;
				}

				// Render the sea globe vertex array object.
				re.GLSL().WaterNoHoleShader().Select(projection);
				re.GLSL().WaterNoHoleShader().SetModelView(model);
				re.GLSL().WaterNoHoleShader().SetShadowBodiesLocal(model);
				re.GLSL().WaterNoHoleShader().SetTexture(s_texSea[OrbitZone()]);
				re.GLSL().WaterNoHoleShader().SetBumpMap(s_texSeaN[OrbitZone()]);
				re.GLSL().WaterNoHoleShader().SetTexOffset(m_WaterOffX/5, m_WaterOffY/5);
				re.GLSL().WaterNoHoleShader().SetFog(fogDensity, fogR, fogG, fogB);

				// Set eye position in object space for specular lighting calculations.
				AuPoint eyeLoc = model.UnProject(re.EyeLocation());
				re.GLSL().WaterNoHoleShader().SetEyeLocation(eyeLoc.x, eyeLoc.y, eyeLoc.z);

				// Suns
				for(int sunIndex=0; sunIndex<MAX_SUNS; sunIndex++)
				{
					// Sun location was stored in eye space. Shaders want it in the space of this object for lighting calculations.
					const AuGLSun& sun = re.Sun(sunIndex);
					AuPoint sunLoc = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);	// Sun location relative to me.

					// Configure shader for object space lighting.
					re.GLSL().WaterNoHoleShader().SetSun(sunIndex, sun.m_Enabled, sun.m_Attenuation, sun.m_ColorR, sun.m_ColorG,
							sun.m_ColorB, sunLoc.x, sunLoc.y, sunLoc.z, sun.m_DiskRadius);
				}

				// Point lights
				for(unsigned int lightIndex=0; lightIndex<re.MaxLights(); lightIndex++)
				{
					// Light location was stored in eye space. Shaders want it in the space of this object for lighting calculations.
					const AuGLLight& light = re.Light(lightIndex);
					AuPoint lightLoc = model.UnProject(light.m_Position);					// Light location relative to me.
					AuPoint spotDir;
					if(!light.m_Direction.IsZero())
						spotDir = model.UnProjectVector(light.m_Direction);					// Light direction relative to me.

					// Configure shader for object space lighting.
					re.GLSL().WaterNoHoleShader().SetLight(lightIndex, light.m_bEnabled, light.m_kL, light.m_kQ, light.m_ColorR,
							light.m_ColorG, light.m_ColorB, lightLoc.x, lightLoc.y, lightLoc.z,
							light.m_cosOuter, light.m_cosInner, spotDir.x, spotDir.y, spotDir.z);
				}

				// Prepare for rendering the sea surface.
				// Face culling is disabled in situations that enable the viewer to see the underside of the transparent surface layer,
				// such as when the camera is close to the water line.
				if(showUndersideOfSurface)
					re.glDisable(GL_CULL_FACE);

				// Prepare for rendering sea surface transparently.
				re.GLSL().WaterNoHoleShader().SetOpacity(WaterOpacity(illumination));

				// Ambient light is modulated to 80% so the noon-day sun doesn't wash out all detail.
				re.GLSL().WaterNoHoleShader().SetAmbientLight(illumination*.8f);

				// Alpha blending is enabled for transparent effect.
				re.glEnable(GL_BLEND);
				re.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

				m_SeaGlobe.SelectGL();
				m_SeaGlobe.DrawGL();
				m_SeaGlobe.DeselectGL();

				re.glDisable(GL_BLEND);

				// Restore face culling if we changed it.
				if(showUndersideOfSurface)
					re.glEnable(GL_CULL_FACE);

				re.GLSL().WaterNoHoleShader().Deselect();
			}
		}
	}
	else
	{
		// No bump mapping.
		if(OrbitZone() == OZONE_Inferno)
		{
			// Render the lava globe vertex array object.
			re.GLSL().LavaNoBumpShader().Select(projection);
			re.GLSL().LavaNoBumpShader().SetModelView(model);
			re.GLSL().LavaNoBumpShader().SetTexture(s_texSea[OrbitZone()]);
			re.GLSL().LavaNoBumpShader().SetTexOffset(m_WaterOffX/5, m_WaterOffY/5);
			re.GLSL().LavaNoBumpShader().SetFog(fogDensity, fogR, fogG, fogB);

			// Set eye position in object space for specular lighting calculations.
			AuPoint eyeLoc = model.UnProject(re.EyeLocation());
			re.GLSL().LavaNoBumpShader().SetEyeLocation(eyeLoc.x, eyeLoc.y, eyeLoc.z);

			// Ambient light
			re.GLSL().LavaNoBumpShader().SetAmbientLight(ambientLight);

			re.GLSL().LavaNoBumpShader().SetShadowBodiesLocal(model);

			// Suns
			for(int sunIndex=0; sunIndex<MAX_SUNS; sunIndex++)
			{
				// Sun location was stored in eye space. Shaders want it in the space of this object for lighting calculations.
				const AuGLSun& sun = re.Sun(sunIndex);
				AuPoint sunLoc = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);	// Sun location relative to me.

				// Configure shader for object space lighting.
				re.GLSL().LavaNoBumpShader().SetSun(sunIndex, sun.m_Enabled, sun.m_Attenuation, sun.m_ColorR, sun.m_ColorG,
						sun.m_ColorB, sunLoc.x, sunLoc.y, sunLoc.z, sun.m_DiskRadius);
			}

			// Point lights
			for(unsigned int lightIndex=0; lightIndex<re.MaxLights(); lightIndex++)
			{
				// Light location was stored in eye space. Shaders want it in the space of this object for lighting calculations.
				const AuGLLight& light = re.Light(lightIndex);
				AuPoint lightLoc = model.UnProject(light.m_Position);					// Light location relative to me.
				AuPoint spotDir;
				if(!light.m_Direction.IsZero())
					spotDir = model.UnProjectVector(light.m_Direction);					// Light direction relative to me.

				// Configure shader for object space lighting.
				re.GLSL().LavaNoBumpShader().SetLight(lightIndex, light.m_bEnabled, light.m_kL, light.m_kQ, light.m_ColorR,
						light.m_ColorG, light.m_ColorB, lightLoc.x, lightLoc.y, lightLoc.z,
						light.m_cosOuter, light.m_cosInner, spotDir.x, spotDir.y, spotDir.z);
			}

			if(bothLayers)
			{
				// Display the opaque lower layer.
				m_UnderseaGlobe.SelectGL();
				m_UnderseaGlobe.DrawGL();
				m_UnderseaGlobe.DeselectGL();
			}

			// Prepare for rendering the sea surface.
			// Face culling is disabled in situations that enable the viewer to see the underside of the transparent surface layer,
			// such as when the camera is close to the water line.
			if(showUndersideOfSurface)
				re.glDisable(GL_CULL_FACE);

			// Inferno zone. Lava is not transparent.
			m_SeaGlobe.SelectGL();
			m_SeaGlobe.DrawGL();
			m_SeaGlobe.DeselectGL();

			// Restore face culling if we changed it.
			if(showUndersideOfSurface)
				re.glEnable(GL_CULL_FACE);

			re.GLSL().LavaNoBumpShader().Deselect();
		}
		else
		{
			// Render the sea globe vertex array object.
			if(!bothLayers && topDownView)
			{
				// Render with aperture.
				re.GLSL().WaterNoBumpShader().Select(projection);
				re.GLSL().WaterNoBumpShader().SetModelView(model);
				re.GLSL().WaterNoBumpShader().SetTexture(s_texSea[OrbitZone()]);
				re.GLSL().WaterNoBumpShader().SetTexOffset(m_WaterOffX/5, m_WaterOffY/5);
				re.GLSL().WaterNoBumpShader().SetOpacity(1);
				re.GLSL().WaterNoBumpShader().SetFog(fogDensity, fogR, fogG, fogB);

				// Set eye position in object space for specular lighting calculations.
				AuPoint eyeLoc = model.UnProject(re.EyeLocation());
				re.GLSL().WaterNoBumpShader().SetEyeLocation(eyeLoc.x, eyeLoc.y, eyeLoc.z);

				// Top down view aperture.
				float arcAngle = 250*FeetPerMeter() / GlobeRadius();	// Angle of arc to the detailed terrain creation range.
				float clipCos = cosf(arcAngle);
				AuPoint clipUp = eyeLoc;
				clipUp.Unit();
				re.GLSL().WaterNoBumpShader().SetClip(clipCos, clipUp.x, clipUp.y, clipUp.z);

				re.GLSL().WaterNoBumpShader().SetShadowBodiesLocal(model);

				// Suns
				for(int sunIndex=0; sunIndex<MAX_SUNS; sunIndex++)
				{
					// Sun location was stored in eye space. Shaders want it in the space of this object for lighting calculations.
					const AuGLSun& sun = re.Sun(sunIndex);
					AuPoint sunLoc = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);	// Sun location relative to me.

					// Configure shader for object space lighting.
					re.GLSL().WaterNoBumpShader().SetSun(sunIndex, sun.m_Enabled, sun.m_Attenuation, sun.m_ColorR, sun.m_ColorG,
							sun.m_ColorB, sunLoc.x, sunLoc.y, sunLoc.z, sun.m_DiskRadius);
				}

				// Point lights
				for(unsigned int lightIndex=0; lightIndex<re.MaxLights(); lightIndex++)
				{
					// Light location was stored in eye space. Shaders want it in the space of this object for lighting calculations.
					const AuGLLight& light = re.Light(lightIndex);
					AuPoint lightLoc = model.UnProject(light.m_Position);					// Light location relative to me.
					AuPoint spotDir;
					if(!light.m_Direction.IsZero())
						spotDir = model.UnProjectVector(light.m_Direction);					// Light direction relative to me.

					// Configure shader for object space lighting.
					re.GLSL().WaterNoBumpShader().SetLight(lightIndex, light.m_bEnabled, light.m_kL, light.m_kQ, light.m_ColorR,
							light.m_ColorG, light.m_ColorB, lightLoc.x, lightLoc.y, lightLoc.z,
							light.m_cosOuter, light.m_cosInner, spotDir.x, spotDir.y, spotDir.z);
				}

				if(bothLayers)
				{
					// Ambient light
					re.GLSL().WaterNoBumpShader().SetAmbientLight(ambientLight);

					// Display the opaque lower layer.
					m_UnderseaGlobe.SelectGL();
					m_UnderseaGlobe.DrawGL();
					m_UnderseaGlobe.DeselectGL();
				}

				// Prepare for rendering the sea surface.
				// Face culling is disabled in situations that enable the viewer to see the underside of the transparent surface layer,
				// such as when the camera is close to the water line.
				if(showUndersideOfSurface)
					re.glDisable(GL_CULL_FACE);

				// Prepare for rendering sea surface transparently.
				re.GLSL().WaterNoBumpShader().SetOpacity(WaterOpacity(illumination));

				// Ambient light is modulated to 80% so the noon-day sun doesn't wash out all detail.
				re.GLSL().WaterNoBumpShader().SetAmbientLight(illumination*.8f);

				// Alpha blending is enabled for transparent effect.
				re.glEnable(GL_BLEND);
				re.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

				m_SeaGlobe.SelectGL();
				m_SeaGlobe.DrawGL();
				m_SeaGlobe.DeselectGL();

				re.glDisable(GL_BLEND);

				// Restore face culling if we changed it.
				if(showUndersideOfSurface)
					re.glEnable(GL_CULL_FACE);

				re.GLSL().WaterNoBumpShader().Deselect();
			}
			else
			{
				// No aperture.
				re.GLSL().WaterNoBumpNoHoleShader().Select(projection);
				re.GLSL().WaterNoBumpNoHoleShader().SetModelView(model);
				re.GLSL().WaterNoBumpNoHoleShader().SetTexture(s_texSea[OrbitZone()]);
				re.GLSL().WaterNoBumpNoHoleShader().SetTexOffset(m_WaterOffX/5, m_WaterOffY/5);
				re.GLSL().WaterNoBumpNoHoleShader().SetOpacity(1);
				re.GLSL().WaterNoBumpNoHoleShader().SetFog(fogDensity, fogR, fogG, fogB);

				// Set eye position in object space for specular lighting calculations.
				AuPoint eyeLoc = model.UnProject(re.EyeLocation());
				re.GLSL().WaterNoBumpNoHoleShader().SetEyeLocation(eyeLoc.x, eyeLoc.y, eyeLoc.z);

				re.GLSL().WaterNoBumpNoHoleShader().SetShadowBodiesLocal(model);

				// Suns
				for(int sunIndex=0; sunIndex<MAX_SUNS; sunIndex++)
				{
					// Sun location was stored in eye space. Shaders want it in the space of this object for lighting calculations.
					const AuGLSun& sun = re.Sun(sunIndex);
					AuPoint sunLoc = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);	// Sun location relative to me.

					// Configure shader for object space lighting.
					re.GLSL().WaterNoBumpNoHoleShader().SetSun(sunIndex, sun.m_Enabled, sun.m_Attenuation, sun.m_ColorR, sun.m_ColorG,
							sun.m_ColorB, sunLoc.x, sunLoc.y, sunLoc.z, sun.m_DiskRadius);
				}

				// Point lights
				for(unsigned int lightIndex=0; lightIndex<re.MaxLights(); lightIndex++)
				{
					// Light location was stored in eye space. Shaders want it in the space of this object for lighting calculations.
					const AuGLLight& light = re.Light(lightIndex);
					AuPoint lightLoc = model.UnProject(light.m_Position);					// Light location relative to me.
					AuPoint spotDir;
					if(!light.m_Direction.IsZero())
						spotDir = model.UnProjectVector(light.m_Direction);					// Light direction relative to me.

					// Configure shader for object space lighting.
					re.GLSL().WaterNoBumpNoHoleShader().SetLight(lightIndex, light.m_bEnabled, light.m_kL, light.m_kQ, light.m_ColorR,
							light.m_ColorG, light.m_ColorB, lightLoc.x, lightLoc.y, lightLoc.z,
							light.m_cosOuter, light.m_cosInner, spotDir.x, spotDir.y, spotDir.z);
				}

				if(bothLayers)
				{
					// Ambient light
					re.GLSL().WaterNoBumpNoHoleShader().SetAmbientLight(ambientLight);

					// Display the opaque lower layer.
					m_UnderseaGlobe.SelectGL();
					m_UnderseaGlobe.DrawGL();
					m_UnderseaGlobe.DeselectGL();
				}

				// Prepare for rendering the sea surface.
				// Face culling is disabled in situations that enable the viewer to see the underside of the transparent surface layer,
				// such as when the camera is close to the water line.
				if(showUndersideOfSurface)
					re.glDisable(GL_CULL_FACE);

				// Prepare for rendering sea surface transparently.
				re.GLSL().WaterNoBumpNoHoleShader().SetOpacity(WaterOpacity(illumination));

				// Ambient light is modulated to 80% so the noon-day sun doesn't wash out all detail.
				re.GLSL().WaterNoBumpNoHoleShader().SetAmbientLight(illumination*.8f);

				// Alpha blending is enabled for transparent effect.
				re.glEnable(GL_BLEND);
				re.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

				m_SeaGlobe.SelectGL();
				m_SeaGlobe.DrawGL();
				m_SeaGlobe.DeselectGL();

				re.glDisable(GL_BLEND);

				// Restore face culling if we changed it.
				if(showUndersideOfSurface)
					re.glEnable(GL_CULL_FACE);

				re.GLSL().WaterNoBumpNoHoleShader().Deselect();
			}
		}
	}
}

bool DaWorldGlobe::VolCloudsActive(AuGLEffects& re)
{
	if(!re.VolCloudView() || !HasAtmosphere() || !m_glTexWx)
	{
		VolCloudsRelease(re);
		return false;
	}
	if(!re.VolClouds()->Ready())
		return false;
	if(!m_glTexVolWx)
	{
		const unsigned int wxwid = m_Wx.Width(), wxht = m_Wx.Height();
		if(!wxwid || !wxht)
			return false;
		QVector<float> wxdata(wxwid*wxht*3);
		float maxSP = 0, maxVP = 0, minSP = 0, minVP = 0;
		AuDice dice;
		dice.Seed(GenSeed());
		m_Wx.ShaderData(*this, wxdata.data(), maxSP, maxVP, minSP, minVP, AuWeather::LowClouds, dice);
		QVector<float> logs(wxwid*wxht*2);
		QVector<float> inside;
		for(unsigned int y=0; y<wxht; y++)
			for(unsigned int x=0; x<wxwid; x++)
			{
				const float* d = wxdata.constData() + ((wxht - 1 - y)*wxwid + x)*3;
				float sp = minSP + d[0]*(maxSP - minSP), vp = minVP + d[1]*(maxVP - minVP);
				logs[(y*wxwid + x)*2] = sp > 0 ? logf(sp) : 80.f;
				logs[(y*wxwid + x)*2 + 1] = vp > 0 ? logf(vp) : -120.f;
				if(sp > 0 && vp > sp)
					inside.append(logf(vp/sp));
			}
		if(!inside.isEmpty())
		{
			std::sort(inside.begin(), inside.end());
			m_VolLogRh = MAX(.4f, inside[inside.size()*85/100]);
		}
		const unsigned int windW = wxwid/2, windH = wxht/2;
		QVector<float> wind(windW*windH*4);
		QVector<float> speeds;
		speeds.reserve(windW*windH);
		for(unsigned int y=0; y<windH; y++)
			for(unsigned int x=0; x<windW; x++)
			{
				float lon = (x + .5f)/windW*PIf*2.f;
				float lat = (y + .5f)/windH*PIf - PIf/2.f;
				const AuGlobeLLF ll(lon, lat);
				QPointF w = m_Wx.WindAt(this, ll, 0);
				float speed = (float)sqrt(w.x()*w.x() + w.y()*w.y());
				float* out = wind.data() + (y*windW + x)*4;
				out[0] = speed;
				out[1] = (float)w.x();
				out[2] = (float)w.y();
				out[3] = m_Wx.TemperatureAt(*this, ll, 0, 0) - 273.f;
				speeds.append(speed);
			}
		std::sort(speeds.begin(), speeds.end());
		m_VolWindLo = speeds[speeds.size()*30/100];
		m_VolWindHi = MAX(m_VolWindLo + 1.f, speeds[speeds.size()*97/100]);

		GLint saved = 0;
		re.glGetIntegerv(GL_TEXTURE_BINDING_2D, &saved);
		re.glGenTextures(1, &m_glTexVolWx);
		re.glBindTexture(GL_TEXTURE_2D, m_glTexVolWx);
		re.glTexImage2D(GL_TEXTURE_2D, 0, GL_RG32F, wxwid, wxht, 0, GL_RG, GL_FLOAT, logs.constData());
		re.glGenerateMipmap(GL_TEXTURE_2D);
		re.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
		re.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		re.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
		re.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		re.glGenTextures(1, &m_glTexVolWind);
		re.glBindTexture(GL_TEXTURE_2D, m_glTexVolWind);
		re.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, windW, windH, 0, GL_RGBA, GL_FLOAT, wind.constData());
		re.glGenerateMipmap(GL_TEXTURE_2D);
		re.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
		re.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		re.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
		re.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		re.glBindTexture(GL_TEXTURE_2D, saved);
	}
	if(!m_WxStorms)
		m_WxStorms = new AuWxStorms(Id().GetID());
	return true;
}

void DaWorldGlobe::VolCloudsRelease(AuGLEffects& re)
{
	if(m_glTexVolWx)
	{
		re.glDeleteTextures(1, &m_glTexVolWx);
		m_glTexVolWx = 0;
	}
	if(m_glTexVolWind)
	{
		re.glDeleteTextures(1, &m_glTexVolWind);
		m_glTexVolWind = 0;
	}
	delete m_WxStorms;
	m_WxStorms = 0;
}

void DaWorldGlobe::VolCloudStormWork(double viewDistance)
{
	if(!m_WxStorms)
		return;
	if(viewDistance > FeetPerOrbit()*2)
	{
		m_WxStorms->Clear();
		return;
	}
	double slotPos = m_WxUDays*AuWxStorms::SlotsPerDay;
	if(!m_WxStorms->Working())
	{
		qint64 slot = m_WxStorms->WantedSlot(slotPos);
		if(slot >= 0)
			m_WxStorms->BeginWork(slot);
	}
	if(m_WxStorms->Working())
	{
		qint64 slot = m_WxStorms->WorkSlot();
		double days = (double)slot/AuWxStorms::SlotsPerDay;
		double spper = m_WxSPDay*days, vpper = m_WxVPDay*days;
		float spOff = (float)(spper - (qint64)spper), vpOff = (float)(vpper - (qint64)vpper);
		if(!(Id().GetID()&0x01))
		{
			spOff = -spOff;
			vpOff = -vpOff;
		}
		const AuWxProfile profile = WxProfile();
		for(int row=0; row<2 && m_WxStorms->Working(); row++)
		{
			int y = m_WxStorms->WorkRow();
			float lat = (y + .5f)/AuWxStorms::GridH*PIf - PIf/2.f;
			for(int x=0; x<AuWxStorms::GridW; x++)
			{
				float lon = (x + .5f)/AuWxStorms::GridW*PIf*2.f - PIf;
				const AuGlobeLLF ll(lon, lat);
				float rh = 0.f, oat = 0.f, bar = 0.f, intensity = 0.f;
				m_Wx.ConditionsAt(*this, ll, 0.f, spOff, vpOff, rh, oat, bar);
				QPointF w = m_Wx.WindAt(this, ll, spOff);
				int condition = profile.Condition(rh, oat, (float)sqrt(w.x()*w.x() + w.y()*w.y()), intensity);
				m_WxStorms->StoreCell(x, condition, intensity);
			}
			m_WxStorms->RowDone();
		}
	}
	m_WxStorms->Blend(slotPos);
}

#include <QElapsedTimer>
#include <QHash>
#include <algorithm>
#include <climits>

namespace
{
quint32 s_WxFxFogTrimWorld = 0;
qint64 s_WxFxFogTrimMs = 0;
quint32 s_WxFxPlumeWorld = 0;
qint64 s_WxFxPlumeMs = 0;

struct WxFxVolcano
{
	AuPoint								vent;
	AuGlobeLLF							ll;
	float								radius;
	QPointF								wind;
};

struct WxFxWorldCache
{
	int									geoCount;
	std::vector<WxFxVolcano>			volcanoes;
	QElapsedTimer						windAge;
	double								groundR;
	float								groundLat;
	float								groundLon;
	QElapsedTimer						groundAge;

	WxFxWorldCache() : geoCount(INT_MIN), groundR(0), groundLat(99.f), groundLon(99.f)
	{
	}
};
QHash<quint32, WxFxWorldCache> s_WxFxWorlds;

quint32 WxFxHash(quint32 a, quint32 b, quint32 c, quint32 d)
{
	quint32 h = a*0x9E3779B1u ^ b*0x85EBCA77u ^ c*0xC2B2AE3Du ^ d*0x27D4EB2Fu;
	h ^= h >> 15;
	h *= 0x2C1B3C6Du;
	h ^= h >> 12;
	h *= 0x297A2D39u;
	h ^= h >> 15;
	return h;
}

float WxFxRand(quint32 h, int k)
{
	return (float)((WxFxHash(h, (quint32)k, 0x51ED27u, 7u) >> 8) & 0xffff)/65535.f;
}

float WxFxSmooth(float e0, float e1, float x)
{
	float t = MAX(MIN(1.f, (x - e0)/(e1 - e0)), 0.f);
	return t*t*(3.f - 2.f*t);
}

bool WxFxPlumesOn(quint32 worldId)
{
	return s_WxFxPlumeWorld == worldId && QDateTime::currentMSecsSinceEpoch() - s_WxFxPlumeMs < 500;
}

void WxFxPlumesDrawn(quint32 worldId)
{
	s_WxFxPlumeWorld = worldId;
	s_WxFxPlumeMs = QDateTime::currentMSecsSinceEpoch();
}

void WxFxBasis(const AuPoint& up, AuPoint& east, AuPoint& north)
{
	east = AuPoint(0, 0, 1).Cross(up);
	if(east.Length() < .000001)
		east = AuPoint(1, 0, 0);
	east.Unit();
	north = up.Cross(east);
	north.Unit();
}

struct WxFxFunnel
{
	double								dist;
	AuPoint								base;
	AuPoint								up;
	float								height;
	float								rb;
	float								rt;
	int									kind;
	float								phase;
	float								strength;
	float								color[3];
	float								debris;
};

bool WxFxNearer(const WxFxFunnel& a, const WxFxFunnel& b)
{
	return a.dist < b.dist;
}

void WxFxSetColor(float col[3], float r, float g, float b)
{
	col[0] = r;
	col[1] = g;
	col[2] = b;
}

void WxFxAddFunnels(AuVolWx& fx, std::vector<WxFxFunnel>& list, const AuPoint& eye, int maxCount)
{
	std::sort(list.begin(), list.end(), WxFxNearer);
	for(size_t i=0; i<list.size() && (int)i<maxCount && fx.funnelCount<AuVolWx::FunnelMax; i++)
	{
		const WxFxFunnel& f = list[i];
		int n = fx.funnelCount++;
		AuPoint rel = f.base - eye;
		fx.funnelA[n*4] = (float)rel.x;
		fx.funnelA[n*4 + 1] = (float)rel.y;
		fx.funnelA[n*4 + 2] = (float)rel.z;
		fx.funnelA[n*4 + 3] = f.height;
		fx.funnelU[n*4] = (float)f.up.x;
		fx.funnelU[n*4 + 1] = (float)f.up.y;
		fx.funnelU[n*4 + 2] = (float)f.up.z;
		fx.funnelU[n*4 + 3] = f.rb;
		fx.funnelB[n*4] = f.rt;
		fx.funnelB[n*4 + 1] = (float)f.kind;
		fx.funnelB[n*4 + 2] = f.phase;
		fx.funnelB[n*4 + 3] = f.strength;
		for(int c=0; c<3; c++)
			fx.funnelC[n*4 + c] = f.color[c];
		fx.funnelC[n*4 + 3] = f.debris;
	}
}
}

void DaWorldGlobe::VolWxFill(AuVolWx& fx, AuGLEffects& re, const AuMatrix4x4& model, const AuVolCloudWorld& w, bool inside)
{
	WxFxWorldCache& cache = s_WxFxWorlds[Id().GetID()];
	AuPoint eye = model.UnProject(re.EyeLocation());
	double eyeR = eye.Length();
	if(eyeR <= 0.)
		return;
	AuPoint up = eye;
	up.Unit();
	AuPoint toSun(w.sunPos.x - eye.x, w.sunPos.y - eye.y, w.sunPos.z - eye.z);
	toSun.Unit();
	double sunUp = up.Dot(toSun);
	const AuWxProfile wx = WxProfile();
	qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
	float timeS = (float)(nowMs % 86400000)/1000.f;
	const float dustCol[3] = { wx.dustColor[0]*.65f + .82f*.35f, wx.dustColor[1]*.65f + .68f*.35f,
			wx.dustColor[2]*.65f + .46f*.35f };

	if(inside)
	{
		AuGlobeLLF ll;
		if(LLOfLoc(ll, eye))
		{
			if(!cache.groundAge.isValid() || cache.groundAge.elapsed() > 250 || fabs(ll.Latitude() - cache.groundLat) > .00002f ||
					fabs(ll.Longitude() - cache.groundLon) > .00002f)
			{
				cache.groundR = MAX(SeaLevelRadius(), GetTerrainLocation(ll).Length());
				cache.groundLat = ll.Latitude();
				cache.groundLon = ll.Longitude();
				cache.groundAge.restart();
			}
			AuPoint east, north;
			WxFxBasis(up, east, north);
			QPointF wind = WindAt(ll);
			double windMph = sqrt(wind.x()*wind.x() + wind.y()*wind.y());

			float dens = 0.f, top = 300.f, grain = 1.f, forward = .5f;
			float col[3] = { .8f, .82f, .84f };
			float glow[3] = { 0.f, 0.f, 0.f };
			float amt = m_WxFogAmount;
			switch(m_WxFogKind)
			{
			case AuWxProfile::WXC_Fog:
				dens = .011f*amt;
				top = 40.f + 80.f*amt;
				WxFxSetColor(col, .82f, .84f, .86f);
				forward = .35f;
				grain = .8f;
				break;
			case AuWxProfile::WXC_Dust:
				dens = .005f*amt;
				top = 400.f + 500.f*amt;
				WxFxSetColor(col, dustCol[0], dustCol[1], dustCol[2]);
				forward = 1.2f;
				break;
			case AuWxProfile::WXC_Ash:
				dens = .003f*amt;
				top = 300.f + 400.f*amt;
				WxFxSetColor(col, .38f, .36f, .35f);
				forward = .6f;
				break;
			case AuWxProfile::WXC_IceHaze:
				dens = .0015f*amt;
				top = 40.f + 60.f*amt;
				WxFxSetColor(col, .86f, .92f, 1.f);
				forward = 2.f;
				grain = .6f;
				break;
			case AuWxProfile::WXC_Blizzard:
				dens = .006f*amt;
				top = 100.f + 100.f*amt;
				WxFxSetColor(col, .92f, .94f, .97f);
				grain = .7f;
				break;
			default:
				break;
			}

			const ATMTYPE air = AtmosphereType();
			if((air == ATMTYPE_Tainted || air == ATMTYPE_Corrosive || air == ATMTYPE_Insidious) &&
					m_WxFogKind != AuWxProfile::WXC_Dust && m_WxFogKind != AuWxProfile::WXC_Blizzard)
			{
				float calm = 1.f - MAX(MIN(1.f, (float)windMph/25.f), 0.f);
				float md = (air == ATMTYPE_Tainted ? .0012f : air == ATMTYPE_Corrosive ? .0025f : .002f)*(.35f
						+ .65f*calm);
				if(md > dens)
				{
					if(air == ATMTYPE_Tainted)
						WxFxSetColor(col, .74f, .8f, .6f);
					else if(air == ATMTYPE_Corrosive)
						WxFxSetColor(col, .78f, .8f, .42f);
					else
						WxFxSetColor(col, .62f, .52f, .76f);
					dens = md;
					top = 45.f;
					forward = .4f;
					grain = .7f;
				}
			}

			float hz = 0.f;
			bool hzActive = false;
			int hzKind = AuWxHazard::At(*this, g_Au.CoordinatedTime().MSecsSinceEpoch(), hz, hzActive);
			if(hzKind && hz > 0.f)
			{
				float hc[3], boost, dim[3];
				AuWxHazard::FogLook(hzKind, hc, boost, dim);
				float hd = (hzKind == AuWxHazard::HZ_AcidRain ? .003f : hzKind == AuWxHazard::HZ_Firestorm
						? .004f : .006f)*hz;
				float ht = hzKind == AuWxHazard::HZ_Firestorm ? 600.f : hzKind == AuWxHazard::HZ_AcidRain ? 300.f : 250.f;
				float k = hd/(hd + dens + .000000001f);
				for(int c=0; c<3; c++)
					col[c] += (hc[c] - col[c])*k;
				top += (ht - top)*k;
				dens = MAX(hd, dens) + MIN(dens, hd)*.3f;
				if(hzKind == AuWxHazard::HZ_Firestorm)
				{
					float flicker = .8f + .2f*sinf(timeS*7.3f)*sinf(timeS*2.9f + 1.f);
					glow[0] = 1.f*.35f*hz*flicker;
					glow[1] = .36f*.35f*hz*flicker;
					glow[2] = .08f*.35f*hz*flicker;
					forward = .4f;
				}
				else if(hzKind == AuWxHazard::HZ_CryoStorm)
				{
					forward = 1.5f;
					grain = .6f;
				}
			}

			if(dens > 0.f)
			{
				fx.groundDensity = dens;
				for(int c=0; c<3; c++)
				{
					fx.groundColor[c] = col[c];
					fx.groundGlow[c] = glow[c];
				}
				fx.groundTop = top;
				fx.groundEyeH = (float)(eyeR - cache.groundR);
				fx.groundReach = MIN(6.f/dens, 20000.f);
				AuPoint wv = (east*wind.x() + north*wind.y())*1.4667;
				fx.groundWind[0] = (float)wv.x;
				fx.groundWind[1] = (float)wv.y;
				fx.groundWind[2] = (float)wv.z;
				fx.groundGrain = grain;
				fx.groundForward = forward;
				s_WxFxFogTrimWorld = Id().GetID();
				s_WxFxFogTrimMs = nowMs;
			}

			if(w.stormCount > 0)
				fx.shaftAmount = 1.f;

			std::vector<WxFxFunnel> funnels;
			if(m_WxStorms)
			{
				const std::vector<AuWxStorms::Cell>& cells = m_WxStorms->Cells();
				for(size_t i=0; i<cells.size(); i++)
				{
					const AuWxStorms::Cell& s = cells[i];
					if(s.kind != AuWxProfile::WXC_Storm && s.kind != AuWxProfile::WXC_Hail)
						continue;
					float strength = WxFxSmooth(.6f, .8f, s.strength)*WxFxSmooth(.55f, .75f, s.intensity);
					if(strength <= 0.f)
						continue;
					double cl = cos(s.lat);
					const AuPoint c(cl*cos(s.lon), cl*sin(s.lon), sin(s.lat));
					AuPoint ce, cn;
					WxFxBasis(c, ce, cn);
					double a = (s.lat + s.lon)*37. + timeS*.0015;
					AuPoint p = c + (ce*cos(a) + cn*sin(a))*(s.radius*.3);
					p.Unit();
					double dist = acos(MAX(MIN(1., p.Dot(up)), -1.))*eyeR;
					if(dist > 30000.)
						continue;
					const AuGlobeLL fll(atan2(p.y, p.x), asin(MAX(MIN(1., p.z), -1.)));
					double altMSL = TerrainAltitudeMSL(fll);
					bool sea = altMSL < 0.;
					double baseR = SeaLevelRadius() + (sea ? 0. : altMSL);
					float height = (float)(w.layerRadius - baseR + w.liftFeet*.3f);
					if(height < 150.f)
						continue;
					quint32 h = WxFxHash(Id().GetID(), (quint32)(s.lat*1000.f), (quint32)(s.lon*1000.f), 11u);
					WxFxFunnel f;
					f.dist = dist;
					f.base = p*baseR;
					f.up = p;
					f.height = height;
					f.kind = sea ? 1 : 0;
					f.rb = sea ? 5.f + 5.f*s.intensity : 8.f + 14.f*s.intensity;
					f.rt = sea ? 35.f + 30.f*WxFxRand(h, 1) : 60.f + 90.f*WxFxRand(h, 1);
					f.phase = WxFxRand(h, 2)*6.2832f;
					f.strength = strength;
					float g = sea ? .78f : .4f;
					f.color[0] = g*(.7f + .3f*w.cloudColor[0]);
					f.color[1] = g*(.7f + .3f*w.cloudColor[1]);
					f.color[2] = g*(.7f + .3f*w.cloudColor[2]) + (sea ? .04f : .03f);
					f.debris = sea ? .7f : 1.f;
					funnels.push_back(f);
				}
			}
			WxFxAddFunnels(fx, funnels, eye, 3);

			bool devilWeather = m_WxFogKind == AuWxProfile::WXC_Clear || m_WxFogKind == AuWxProfile::WXC_Dust;
			if(wx.dust > 0.f && devilWeather && sunUp > .1 && windMph > 3. && windMph < 30. && eyeR - cache.groundR < 600.)
			{
				std::vector<WxFxFunnel> devils;
				double cs = 400./cache.groundR;
				double lat = ll.Latitude(), lon = ll.Longitude();
				double coslat = MAX(.05, cos(lat));
				int ilat0 = (int)floor(lat/cs), ilon0 = (int)floor(lon*coslat/cs);
				double chance = .1 + .25*MIN(1.f, wx.dust);
				for(int di=-2; di<=2; di++)
					for(int dj=-2; dj<=2; dj++)
					{
						int ilat = ilat0 + di, ilon = ilon0 + dj;
						quint32 cellKey = WxFxHash(Id().GetID(), (quint32)ilat, (quint32)ilon, 3u);
						float off = WxFxRand(cellKey, 0)*150.f;
						float cyc = (timeS + off)/150.f;
						quint32 h = WxFxHash(cellKey, (quint32)floorf(cyc), 5u, 9u);
						if(WxFxRand(h, 1) > chance)
							continue;
						float age = cyc - floorf(cyc);
						if(age > .6f)
							continue;
						float life = sinf(3.14159f*age/.6f);
						double driftFt = age*150.*1.4667*.3;
						double dLat = ((ilat + WxFxRand(h, 2))*cs) + wind.y()*driftFt/cache.groundR*(1./MAX(1., windMph));
						double dLon = ((ilon + WxFxRand(h, 3))*cs)/coslat +
								wind.x()*driftFt/cache.groundR/coslat*(1./MAX(1., windMph));
						const AuGlobeLL dll(dLon, dLat);
						if(TerrainAltitudeMSL(dll) < 0.)
							continue;
						WxFxFunnel f;
						f.base = GetTerrainLocation(dll);
						f.up = f.base;
						f.up.Unit();
						f.dist = (f.base - eye).Length();
						f.height = 60.f + 120.f*WxFxRand(h, 4);
						f.rb = 5.f + 4.f*WxFxRand(h, 5);
						f.rt = f.rb*5.f + 20.f*WxFxRand(h, 4);
						f.kind = 2;
						f.phase = WxFxRand(h, 6)*6.2832f;
						f.strength = life;
						for(int c=0; c<3; c++)
							f.color[c] = MIN(1.f, dustCol[c]*1.08f);
						f.debris = 0.f;
						devils.push_back(f);
					}
				WxFxAddFunnels(fx, devils, eye, 3);
			}
		}
	}

	int geoCount = GeoWriteCount();
	if(geoCount != cache.geoCount)
	{
		cache.geoCount = geoCount;
		cache.volcanoes.clear();
		std::vector<std::pair<AuGlobeLLF, float> > found;
		{
			const AuGeologicalFeatures& geof = LockGeologicalFeatures();
			for(AuGeologicalFeatures::const_iterator gi = geof.cbegin(); gi != geof.cend(); gi++)
				if(dynamic_cast<const AuGeoVolcano*>(*gi))
					found.push_back(std::make_pair((*gi)->LL(), (float)(*gi)->SmokeRadius()));
			UnlockGeologicalFeatures();
		}
		for(size_t i=0; i<found.size(); i++)
		{
			WxFxVolcano v;
			v.ll = found[i].first;
			v.radius = found[i].second;
			v.vent = GetTerrainLocation(v.ll);
			cache.volcanoes.push_back(v);
		}
		cache.windAge.invalidate();
	}
	if(!cache.volcanoes.empty())
	{
		if(!cache.windAge.isValid() || cache.windAge.elapsed() > 5000)
		{
			for(size_t i=0; i<cache.volcanoes.size(); i++)
				cache.volcanoes[i].wind = WindAt(cache.volcanoes[i].ll);
			cache.windAge.restart();
		}
		std::vector<std::pair<double, int> > order;
		for(size_t i=0; i<cache.volcanoes.size(); i++)
			order.push_back(std::make_pair((cache.volcanoes[i].vent - eye).Length(), (int)i));
		std::sort(order.begin(), order.end());
		bool inferno = OrbitZone() == OZONE_Inferno;
		for(size_t k=0; k<order.size() && fx.plumeCount<AuVolWx::PlumeMax; k++)
		{
			const WxFxVolcano& v = cache.volcanoes[order[k].second];
			int n = fx.plumeCount++;
			AuPoint vup = v.vent;
			vup.Unit();
			AuPoint east, north;
			WxFxBasis(vup, east, north);
			double speed = sqrt(v.wind.x()*v.wind.x() + v.wind.y()*v.wind.y());
			AuPoint W = speed > .1 ? (east*v.wind.x() + north*v.wind.y())*(1./speed) : east;
			float r0 = MAX(MIN(250.f, v.radius*.35f), 40.f);
			float ventAlt = (float)(v.vent.Length() - SeaLevelRadius());
			float height = MAX(MIN(4000.f, ((float)AtmosphereTopMSL() - ventAlt)*(inferno ? .75f : .6f)), 800.f);
			AuPoint rel = v.vent - eye;
			fx.plumeA[n*4] = (float)rel.x;
			fx.plumeA[n*4 + 1] = (float)rel.y;
			fx.plumeA[n*4 + 2] = (float)rel.z;
			fx.plumeA[n*4 + 3] = height;
			fx.plumeU[n*4] = (float)vup.x;
			fx.plumeU[n*4 + 1] = (float)vup.y;
			fx.plumeU[n*4 + 2] = (float)vup.z;
			fx.plumeU[n*4 + 3] = r0;
			fx.plumeW[n*4] = (float)W.x;
			fx.plumeW[n*4 + 1] = (float)W.y;
			fx.plumeW[n*4 + 2] = (float)W.z;
			fx.plumeW[n*4 + 3] = MAX(MIN(.9f, (float)speed/35.f), .1f);
			float g = inferno ? .9f : .35f;
			fx.plumeC[n*4] = 1.f*g;
			fx.plumeC[n*4 + 1] = .42f*g;
			fx.plumeC[n*4 + 2] = .12f*g;
			fx.plumeC[n*4 + 3] = 1.f;
		}
	}
}

void DaWorldGlobe::VolCloudFill(AuVolCloudWorld& w, AuGLEffects& re, const AuMatrix4x4& model, bool scatter) const
{
	const AuWxProfile wx = WxProfile();
	w.ringId = 0;
	w.ringInner = 0.f;
	w.ringOuter = 0.f;
	w.ringSeed = 0.f;
	{
		DaAtomList worldSubs;
		ListSubatoms(worldSubs);
		for(DaAtomList::const_iterator si = worldSubs.cbegin(); si != worldSubs.cend(); si++)
		{
			const DaWorldRing* ring = dynamic_cast<const DaWorldRing*>(*si);
			if(!ring)
				continue;
			double inside, outside;
			ring->Radii(inside, outside);
			double rad = ring->Location().Length();
			w.ringId = ring->Id().GetID();
			w.ringInner = (float)(rad - inside);
			w.ringOuter = (float)(rad + outside);
			w.ringSeed = (float)(ring->GenSeed()%1009)/1009.f;
			break;
		}
	}
	w.texLogWx = m_glTexVolWx;
	w.texWind = m_glTexVolWind;
	w.offSP = m_WxSPOffset;
	w.offVP = m_WxVPOffset;
	w.cells[0] = (float)m_Wx.Width();
	w.cells[1] = (float)m_Wx.Height();
	float low = m_Wx.LayerAltitude(*this, AuWeather::LowClouds);
	w.surfRadius = (float)SeaLevelRadius();
	w.layerRadius = w.surfRadius + low;
	w.liftFeet = (m_Wx.LayerAltitude(*this, AuWeather::MiddleClouds) - low)*.5f;
	w.profA[0] = wx.storm;
	w.profA[1] = wx.hail;
	w.profA[2] = wx.blizzard;
	w.profA[3] = wx.dust;
	w.profB[0] = wx.ash;
	w.profB[1] = wx.iceHaze;
	w.profB[2] = wx.fog;
	w.profB[3] = (float)wx.special;
	for(int c=0; c<3; c++)
	{
		w.dustColor[c] = wx.dustColor[c];
		w.cloudColor[c] = wx.cloudColor[c];
	}
	float hz = 0.f;
	bool hzActive = false;
	int hzKind = AuWxHazard::At(*this, g_Au.CoordinatedTime().MSecsSinceEpoch(), hz, hzActive);
	if(hzKind >= AuWxHazard::HZ_AcidRain && hzKind <= AuWxHazard::HZ_CryoStorm && hz > 0.f)
	{
		const float tint[3][3] = { { .62f, .66f, .3f }, { .3f, .22f, .18f }, { .84f, .91f, 1.f } };
		const float* t = tint[hzKind - AuWxHazard::HZ_AcidRain];
		for(int c=0; c<3; c++)
			w.cloudColor[c] += (t[c] - w.cloudColor[c])*.75f*hz;
	}
	w.cloudScale = MAX(MIN(1.f, (wx.cloudScale - .35f)/1.85f), 0.f);
	w.logRh = m_VolLogRh;
	w.windLo = m_VolWindLo;
	w.windHi = m_VolWindHi;
	const AuGLSun& sun = re.Sun(0);
	w.sunPos = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);
	w.sunColor[0] = sun.m_Enabled ? sun.m_ColorR : 0.f;
	w.sunColor[1] = sun.m_Enabled ? sun.m_ColorG : 0.f;
	w.sunColor[2] = sun.m_Enabled ? sun.m_ColorB : 0.f;
	w.sunAtten = sun.m_Attenuation > 0.f ? sun.m_Attenuation : 1.f;
	w.sunRadius = sun.m_DiskRadius;
	double eyeAlt = AuPoint(model.UnProject(AuVolClouds::LightEyeOn()
			? AuVolClouds::LightEye() : re.EyeLocation())).Length() - SeaLevelRadius();
	re.VolClouds()->FillAir(w, AtmosphereColor(), MSLAtmosphereDensity(), wx.fog, eyeAlt, (float)AtmosphereTopMSL(), scatter);
	re.VolClouds()->FillLights(w, model, Id().GetID(), SeaLevelRadius(), FindParentSolarSystem()->StarLight());
	if(m_WxStorms)
	{
		const std::vector<AuWxStorms::Cell>& cells = m_WxStorms->Cells();
		qint64 now = QDateTime::currentMSecsSinceEpoch();
		float flashT = expf(-(float)(now%700)/90.f);
		for(size_t i=0; i<cells.size(); i++)
		{
			const AuWxStorms::Cell& s = cells[i];
			int n = w.stormCount;
			float cl = cosf(s.lat);
			w.stormC[n*4] = cl*cosf(s.lon);
			w.stormC[n*4 + 1] = cl*sinf(s.lon);
			w.stormC[n*4 + 2] = sinf(s.lat);
			w.stormC[n*4 + 3] = s.radius;
			w.stormP[n*4] = s.strength;
			w.stormP[n*4 + 1] = s.swirl;
			w.stormP[n*4 + 2] = m_WxStorms->Phase();
			w.stormP[n*4 + 3] = s.intensity;
			w.stormCount++;
			if(s.strength < .3f || s.kind == AuWxProfile::WXC_Blizzard)
				continue;
			for(int j=0; j<3 && w.flashCount<8; j++)
			{
				quint32 h = 0;
				if(!AuWxProfile::Lightning(now/700, Id().GetID() ^ (quint32)(i*7919 + j*104729), MIN(1.f, s.intensity + .15f), h))
					continue;
				float r = ((h >> 8) & 255)/255.f*s.radius*.8f + .02f, ang = ((h >> 16) & 255)/255.f*6.2832f;
				AuPoint c(cl*cosf(s.lon), cl*sinf(s.lon), sinf(s.lat));
				AuPoint e = AuPoint(0, 0, 1).Cross(c);
				e.Unit();
				AuPoint nv = c.Cross(e);
				AuPoint p = c + (e*cosf(ang) + nv*sinf(ang))*r;
				p.Unit();
				w.flash[w.flashCount*4] = (float)p.x;
				w.flash[w.flashCount*4 + 1] = (float)p.y;
				w.flash[w.flashCount*4 + 2] = (float)p.z;
				w.flash[w.flashCount*4 + 3] = flashT*s.strength*(.6f + ((h >> 24) & 255)/255.f*.8f);
				w.flashCount++;
			}
		}
	}
}

void DaWorldGlobe::CreateWeatherRenderData(AuGLEffects& re, AuGLModelMaker& mm)
{
	if(HasAtmosphere() && m_glTexWx == 0)
	{
		//qDebug() << "DaWorldGlobe::CreateWeatherRenderData" << Id() << Name();
		if(!mm.Weather(m_Wx, this))
			return;
		AuDice dice;
		dice.Seed(GenSeed());

		unsigned int wxwid = m_Wx.Width();
		unsigned int wxht = m_Wx.Height();
		unsigned int wxsize = wxwid * wxht;
		wxsize *= 3;	// 3 floats at each wx cell
		float* wxdata = new float[wxsize];
		m_Wx.ShaderData(*this, wxdata,
				m_WxMaxSP, m_WxMaxVP,
				m_WxMinSP, m_WxMinVP,
				AuWeather::LowClouds, dice);
		QString stid(Id().StringId());
		stid += "WX";	// Make an ID unique to this planet.
		m_glTexWx = re.CreateTextureFromFloats(Id().GetID(), stid, wxdata, wxwid, wxht);
		delete [] wxdata;
		mm.DeleteWeather(Id());
		//qDebug() << "DaWorldGlobe::CreateWeatherRenderData" << Id() << Name() << "done";
	}
}

// Render the atmosphere.
// Lights have already been set up.
// View and World transforms have already been set up.
// 'viewerAlt' is altitude of viewer when they are inside the atmosphere, otherwise 0.
// 'clouds' is true to render cloud layers
// viewerContext: 0=in atmosphere, 1=outside nearby, 2=outside at a distance, 3=at globe but at model not ready yet.
void DaWorldGlobe::RenderAtmosphere(const AuMatrix4x4& projection, const AuMatrix4x4& model, AuGLEffects& re, AuGLModelMaker& mm,
		int viewerContext, double viewerAlt, bool clouds, float atmIllumination, float atmOpacity)
{
	AuGpuPassScope gpuPass(AuPerfTimers::GP_Atmosphere);
	if(viewerContext >= 2 && AuGLSLShader::ExpGraphics() && AuExpPost::FrameActive())
		atmIllumination *= .1f;
	if(viewerContext >= 2 && AuGLSLShader::ExpGraphics() && AuExpPost::FrameActive())
		atmIllumination = 0.f;
	if(viewerContext == 2)
	{
		// Far Globe
		if(g_Au.m_DebugSwitches & 0x00000080)
			return;
	}
	else
	{
		// Atmosphere
		if(g_Au.m_DebugSwitches & 0x00000100)
			return;
	}

	if(viewerContext < 2)
	{
		// Some worlds have no atmosphere at all.
		// In viewer context 2, this call to render the atmosphere is the only call to render this world. We end up drawing a
		// composite of the planet surface texture, combined with clouds and atmosphere onto a single atmosphere-sized sphere.
		if(!m_byAtmDensity)
			return;
	}

	if(!m_Atmosphere.VAO())
	{
		// Create a vertex array object to be used for all of our layers. It will be created with a radius of 1 for easy scaling.
		// Tessellate a globe for the atmosphere. This tessellation only expresses latitude and longitude, not altitude of points.
		AuGlobeLLTriList atmoTris;
		atmoTris.CreateGlobeTriangles(SeaLevelEquatorDivisions());

		// Turn the globe tessellation into globe surface triangles with 3D coordinates and texture coordinates.
		QList<AuGlobeTriTex> tris;							// Triangles that make up this model.
		for(AuGlobeLLTriList::const_iterator ti = atmoTris.cbegin(); ti != atmoTris.cend(); ti++)
		{
			// Calculate triangle vertex coordinates.
			AuPoint terCoord0 = (*ti).m_LL0.GlobeLocation(1);		// Location at radius 1.
			AuPoint terCoord1 = (*ti).m_LL1.GlobeLocation(1);		// Location at radius 1.
			AuPoint terCoord2 = (*ti).m_LL2.GlobeLocation(1);		// Location at radius 1.

			// Wrap texture properly at the seam.
			float ll0long = (*ti).m_LL0.Longitude();			// Range is -PI to PI
			if(FuzzyEquals((float)(*ti).m_LL0.Longitude(), -PIf) && ((*ti).m_LL1.Longitude() > 0 || (*ti).m_LL2.Longitude() > 0))
				ll0long = PIf;
			float ll1long = (*ti).m_LL1.Longitude();
			if(FuzzyEquals((float)(*ti).m_LL1.Longitude(), -PIf) && ((*ti).m_LL0.Longitude() > 0 || (*ti).m_LL2.Longitude() > 0))
				ll1long = PIf;
			float ll2long = (*ti).m_LL2.Longitude();
			if(FuzzyEquals((float)(*ti).m_LL2.Longitude(), -PIf) && ((*ti).m_LL0.Longitude() > 0 || (*ti).m_LL1.Longitude() > 0))
				ll2long = PIf;

			// Calculate texture coordinates.
			QPointF terTex0;
			terTex0.setX(ll0long/(PIf*2));						// Range is -.5 to .5. -.5 is -PI, 0 is 0, .5 is PI.
			terTex0.setY(((*ti).m_LL0.Latitude() + PIf/2)/PIf);	// Range is 1 to 0. 1 is at the north pole, 0 is at the south pole.
			QPointF terTex1;
			terTex1.setX(ll1long/(PIf*2));
			terTex1.setY(((*ti).m_LL1.Latitude() + PIf/2)/PIf);
			QPointF terTex2;
			terTex2.setX(ll2long/(PIf*2));
			terTex2.setY(((*ti).m_LL2.Latitude() + PIf/2)/PIf);

			// Construct a globe triangle with texture coordinates.
			AuGlobeTriTex tri;
			tri.m_Vert0 = AuGlobeVertTex(terCoord0, terTex0);
			tri.m_Vert1 = AuGlobeVertTex(terCoord1, terTex1);
			tri.m_Vert2 = AuGlobeVertTex(terCoord2, terTex2);

			// Append the globe triangle to the list.
			tris.append(tri);
		}

		// Store count of triangles in the far globe vertex array object.
		GLuint vertices = tris.count()*3;

		// Copy surface triangles into gl array buffers.
		GLfloat* globePos = new GLfloat[vertices*3];			// vertices for triangles that make up the model.
		GLfloat* globeTex = new GLfloat[vertices*2];			// texture coords for each of the vertices

		unsigned int globePosIdx = 0;
		unsigned int globeTexIdx = 0;
		for(QList<AuGlobeTriTex>::const_iterator vi = tris.cbegin(); vi != tris.cend(); vi++)
		{
			globePos[globePosIdx++] = (float)(*vi).m_Vert0.m_Loc.x;
			globePos[globePosIdx++] = (float)(*vi).m_Vert0.m_Loc.y;
			globePos[globePosIdx++] = (float)(*vi).m_Vert0.m_Loc.z;

			globeTex[globeTexIdx++] = (*vi).m_Vert0.m_TexCoord.x();
			globeTex[globeTexIdx++] = (*vi).m_Vert0.m_TexCoord.y();

			globePos[globePosIdx++] = (float)(*vi).m_Vert1.m_Loc.x;
			globePos[globePosIdx++] = (float)(*vi).m_Vert1.m_Loc.y;
			globePos[globePosIdx++] = (float)(*vi).m_Vert1.m_Loc.z;

			globeTex[globeTexIdx++] = (*vi).m_Vert1.m_TexCoord.x();
			globeTex[globeTexIdx++] = (*vi).m_Vert1.m_TexCoord.y();

			globePos[globePosIdx++] = (float)(*vi).m_Vert2.m_Loc.x;
			globePos[globePosIdx++] = (float)(*vi).m_Vert2.m_Loc.y;
			globePos[globePosIdx++] = (float)(*vi).m_Vert2.m_Loc.z;

			globeTex[globeTexIdx++] = (*vi).m_Vert2.m_TexCoord.x();
			globeTex[globeTexIdx++] = (*vi).m_Vert2.m_TexCoord.y();
		}

		// Generate vertex array(s) for this object. We only need one.
		m_Atmosphere.CreateGL(re, vertices, 2);

		// Select vertex array to construct.
		m_Atmosphere.SelectGL();

		// bind buffer for vertices and copy data into buffer.
		re.glBindBuffer(GL_ARRAY_BUFFER, m_Atmosphere.Buffer(0));
		re.glBufferData(GL_ARRAY_BUFFER, globePosIdx*sizeof(GLfloat), globePos, GL_STATIC_DRAW);
		re.glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);		// Describe the data in the buffer.

		// bind buffer for colors and copy data into buffer.
		re.glBindBuffer(GL_ARRAY_BUFFER, m_Atmosphere.Buffer(1));
		re.glBufferData(GL_ARRAY_BUFFER, globeTexIdx*sizeof(GLfloat), globeTex, GL_STATIC_DRAW);
		re.glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, 0);		// Describe the data in the buffer.

		re.glBindBuffer(GL_ARRAY_BUFFER, 0);

		// Disable the vertex array object.
		m_Atmosphere.DeselectGL();

		delete [] globePos;
		delete [] globeTex;
	}

	switch(viewerContext)
	{
	case 0:		// The viewer is inside the atmosphere.
		{
			// Insure weather render data has been created. This way we only create it when we need it.
			if(g_Au.DrawClouds())
				CreateWeatherRenderData(re, mm);

			GLfloat a = (float)m_byAtmDensity/100.f;			// Range is 0.0 for 0% density to 1.0 for 100% density.

			bool vol = clouds && !m_VolUnderWater && VolCloudsActive(re);
			AuVolCloudWorld volWorld;
			bool volCaptured = false;
			if(vol)
			{
				VolCloudStormWork(AuPoint(model.UnProject(re.EyeLocation())).Length());
				VolCloudFill(volWorld, re, model, true);
				volCaptured = re.VolClouds()->Capture(projection, model);
				if(volCaptured)
					re.VolClouds()->DrawShadow(volWorld, .62f);
			}

			// Atmosphere and clouds require blending.
			re.glEnable(GL_BLEND);
			re.glBlendFunc(GL_SRC_ALPHA, GL_ONE);

			QColor atmColor = AtmosphereColor();
			atmColor.setAlphaF(a*.6f);	// Change the atmosphere color opacity value.

			// Configure atmosphere shader.
			re.GLSL().AtmosphereShader().Select();
			re.GLSL().AtmosphereShader().SetProjectionModelView(projection * model);
			re.GLSL().AtmosphereShader().SetAtmosphereAlpha(atmOpacity);
			re.GLSL().AtmosphereShader().SetAtmosphereColor(atmColor);
			re.GLSL().AtmosphereShader().SetAtmosphereRadius(AtmosphereRadius());

			// Suns
			for(int sunIndex=0; sunIndex<MAX_SUNS; sunIndex++)
			{
				// Sun location was stored in eye space. Shaders want it in the space of this object for lighting calculations.
				const AuGLSun& sun = re.Sun(sunIndex);
				AuPoint sunLoc = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);	// Sun location relative to me.

				// Configure shader for object space lighting.
				re.GLSL().AtmosphereShader().SetSun(sunIndex, sun.m_Enabled, sun.m_Attenuation, sun.m_ColorR, sun.m_ColorG,
						sun.m_ColorB, sunLoc.x, sunLoc.y, sunLoc.z, sun.m_DiskRadius);
			}

			// Render outer atmosphere shell.
			// Render outer atmosphere shell with culling reversed so it is visible from the inside.
			re.glFrontFace(GL_CCW);

			if(m_VolUnderWater || !ExpAirOn(re))
			{
				m_Atmosphere.SelectGL();
				m_Atmosphere.DrawGL();
			}

			re.GLSL().AtmosphereShader().Deselect();

			const AuWxProfile wx = WxProfile();
			if(wx.aurora > 0.f && (m_VolUnderWater || !ExpAirOn(re)))
			{
				const AuGLSun& sun0 = re.Sun(0);
				AuPoint sunDir = model.UnProject(sun0.m_LocX, sun0.m_LocY, sun0.m_LocZ);
				re.GLSL().AuroraShader().Select();
				re.GLSL().AuroraShader().SetProjectionModelView(projection * model);
				re.GLSL().AuroraShader().SetAtmosphereRadius((float)AtmosphereRadius()*.995f);
				re.GLSL().AuroraShader().SetAurora(wx.auroraColor[0], wx.auroraColor[1], wx.auroraColor[2], wx.aurora,
						(float)(QDateTime::currentMSecsSinceEpoch() % 3600000)/1000.f);
				re.GLSL().AuroraShader().SetSunDirection((float)sunDir.x, (float)sunDir.y, (float)sunDir.z);
				m_Atmosphere.SelectGL();
				m_Atmosphere.DrawGL();
				re.GLSL().AuroraShader().Deselect();
			}

			// Restore normal clockwise triangle facing.
			re.glFrontFace(GL_CW);

			// Cloud layers.
			if(vol && volCaptured)
			{
				re.VolClouds()->SetOverhead(s_VolOverhead);
				if(volWorld.airStrength > 0.f)
					re.VolClouds()->DrawScatter(volWorld);
				re.VolClouds()->DrawHaze(volWorld, m_Atmosphere, projection * model, atmIllumination*.7f);
				if(!s_VolOverhead ||
						AuPoint(model.UnProject(re.EyeLocation())).Length() < volWorld.layerRadius - .1*volWorld.liftFeet)
					re.VolClouds()->DrawVolume(volWorld, atmIllumination, g_Au.CloudVolumeScale());
				AuVolWx fx;
				VolWxFill(fx, re, model, volWorld, true);
				if(re.VolClouds()->DrawWeather(volWorld, fx, atmIllumination*.7f, g_Au.CloudVolumeScale()) && fx.plumeCount)
					WxFxPlumesDrawn(Id().GetID());
				re.VolClouds()->SetOverhead(false);
			}
			else if(clouds && !s_VolOverhead && g_Au.DrawClouds())
			{
				// Select a color for the clouds.
				QColor cloudColor;
				cloudColor.setRedF(WxProfile().cloudColor[0]);
				cloudColor.setGreenF(WxProfile().cloudColor[1]);
				cloudColor.setBlueF(WxProfile().cloudColor[2]);
				cloudColor.setAlphaF(1);

				// Clouds use combining blend method.
				re.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

				// Configure cloud shader.
				re.GLSL().CloudShader().Select();
				re.GLSL().CloudShader().SetProjectionModelView(projection * model);
				re.GLSL().CloudShader().SetCloudColor(cloudColor);
				re.GLSL().CloudShader().SetWxOffset(m_WxSPOffset, m_WxVPOffset);

				// Ambient light
				re.GLSL().CloudShader().SetAmbientLight(atmIllumination);

				// Suns
				atmColor.setAlphaF(1);
				for(int sunIndex=0; sunIndex<MAX_SUNS; sunIndex++)
				{
					// Sun location was stored in eye space. Shaders want it in the space of this object for lighting calculations.
					const AuGLSun& sun = re.Sun(sunIndex);
					AuPoint sunLoc = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);	// Sun location relative to me.

					QColor sunsetColor = sun.SunsetColor(atmColor, a);

					// Configure shader for object space lighting.
					re.GLSL().CloudShader().SetSun(sunIndex, sun.m_Enabled, sun.m_Attenuation, sun.m_ColorR, sun.m_ColorG,
							sun.m_ColorB, sunLoc.x, sunLoc.y, sunLoc.z, sun.m_DiskRadius,
							sunsetColor.redF(), sunsetColor.greenF(), sunsetColor.blueF());
				}

				float liftMax = (m_Wx.LayerAltitude(*this, AuWeather::MiddleClouds) -
					m_Wx.LayerAltitude(*this, AuWeather::LowClouds)) * .5f;
				re.glDepthFunc(GL_LEQUAL);
				re.glDisable(GL_CULL_FACE);
				{
					float layerAlt = SeaLevelAltitude() + m_Wx.LayerAltitude(*this, AuWeather::LowClouds);
					re.GLSL().CloudShader().SetCloudLayerRadius(layerAlt);
					re.GLSL().CloudShader().SetWxMinimums(m_WxMinSP, m_WxMinVP);
					re.GLSL().CloudShader().SetWxMaximums(m_WxMaxSP, m_WxMaxVP);
					re.GLSL().CloudShader().SetWxTexture(m_glTexWx);
					switch(g_Au.DrawClouds())
					{
					case 1:
						{
							// Display a single cloud layer.
							re.GLSL().CloudShader().SetCloudSunset(.7f);
							re.GLSL().CloudShader().SetCloudLiftMax(0);
							m_Atmosphere.DrawGL();
						}
						break;
					case 2:
						{
							// Display thick clouds using two layers.
							if(layerAlt < viewerAlt)
							{
								// Display cloud layers in low to high order that are below the viewer.
								re.GLSL().CloudShader().SetCloudSunset(1);	// Full sunset lighting on bottom layer
								for(int tops=0; tops<=1; tops++)
								{
									float lift = liftMax * tops;
									re.GLSL().CloudShader().SetCloudLiftMax(lift);
									m_Atmosphere.DrawGL();
									if(tops == 0)
										re.GLSL().CloudShader().SetCloudSunset(0);	// Off for remaining layers above.
								}
							}
							else
							{
								// Display cloud layers in high to low order that are above the viewer.
								re.GLSL().CloudShader().SetCloudSunset(0);	// Off for layers above bottom layer.
								for(int tops=1; tops>=0; tops--)
								{
									float lift = liftMax * tops;
									re.GLSL().CloudShader().SetCloudLiftMax(lift);
									if(tops == 0)
										re.GLSL().CloudShader().SetCloudSunset(1);	// On for bottom layer.
									m_Atmosphere.DrawGL();
								}
							}
						}
						break;
					case 3:
						{
							// Display thick clouds using multiple layers.
							if(layerAlt < viewerAlt)
							{
								// Display cloud layers in low to high order that are below the viewer.
								re.GLSL().CloudShader().SetCloudSunset(1);	// Full sunset lighting on bottom layer
								for(int tops=-1; tops<=4; tops++)
								{
									float lift = liftMax * tops / 4;
									re.GLSL().CloudShader().SetCloudLiftMax(lift);
									m_Atmosphere.DrawGL();
									if(tops == -1)
										re.GLSL().CloudShader().SetCloudSunset(.7f);	// Dim for next layer above.
									else if(tops == 0)
										re.GLSL().CloudShader().SetCloudSunset(0);	// Off for remaining layers above.
								}
							}
							else
							{
								// Display cloud layers in high to low order that are above the viewer.
								re.GLSL().CloudShader().SetCloudSunset(0);	// Off for layers above bottom layer.
								for(int tops=4; tops>=-1; tops--)
								{
									float lift = liftMax * tops / 4;
									re.GLSL().CloudShader().SetCloudLiftMax(lift);
									if(tops == 0)
										re.GLSL().CloudShader().SetCloudSunset(.7f);	// Dim for layer above the bottom layer.
									else if(tops == -1)
										re.GLSL().CloudShader().SetCloudSunset(1);	// On for bottom layer.
									m_Atmosphere.DrawGL();
								}
							}
						}
						break;
					}
				}
				re.glEnable(GL_CULL_FACE);
				re.glDepthFunc(GL_LESS);

				re.GLSL().CloudShader().Deselect();
			}

			m_Atmosphere.DeselectGL();

			// Restore blending state to off.
			re.glDisable(GL_BLEND);
		}
		break;

	case 1:		// viewer is outside the atmosphere nearby
		{
			// Insure weather render data has been created. This way we only create it when we need it.
			if(g_Au.DrawClouds())
				CreateWeatherRenderData(re, mm);

			// Viewer is not inside the atmosphere but can see the contents of the atmosphere.
			// Atmosphere and clouds require blending.
			re.glEnable(GL_BLEND);
			re.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

			m_Atmosphere.SelectGL();

			QColor atmColor = AtmosphereColor();
			GLfloat a = (float)m_byAtmDensity/100.f;			// Range is 0.0 for 0% density to 1.0 for 100% density.

			bool vol = clouds && VolCloudsActive(re);
			AuVolCloudWorld volWorld;
			bool volCaptured = false;
			float volHand = 0.f;
			if(vol)
			{
				double viewDistance = AuPoint(model.UnProject(re.EyeLocation())).Length();
				VolCloudStormWork(viewDistance);
				VolCloudFill(volWorld, re, model, false);
				volCaptured = re.VolClouds()->Capture(projection, model);
				re.VolClouds()->DepthReuseWindow(false);
				if(volCaptured)
				{
					double sw = FeetPerOrbit()/2;
					volHand = AuGLSLShader::ExpGraphics() ? (float)((viewDistance - sw*.08)/(sw*.17))
							: (float)((viewDistance - sw*.2)/(sw*.4));
					volHand = volHand < 0.f ? 0.f : volHand > 1.f ? 1.f : volHand;
					volHand = volHand*volHand*(3.f - 2.f*volHand);
					if(AuGLSLShader::ExpGraphics())
					{
						AuExpSurf surf;
						AuVolClouds::SetExpSurface(ExpSurfFill(surf) ? &surf : 0);
						re.VolClouds()->WarmExpShell(volWorld, Id().GetID(), ExpCloudShellSize(), viewDistance,
								m_glTexFarSurface);
						AuVolClouds::SetExpSurface(0);
					}
					re.VolClouds()->DrawShadow(volWorld, .62f);
					if(volHand < 1.f)
					{
						re.VolClouds()->DrawHaze(volWorld, m_Atmosphere, projection * model, atmIllumination*.7f);
						re.VolClouds()->DrawVolume(volWorld, .4f, g_Au.CloudVolumeScale());
						AuVolWx fx;
						VolWxFill(fx, re, model, volWorld, false);
						if(re.VolClouds()->DrawWeather(volWorld, fx, atmIllumination*.7f,
								g_Au.CloudVolumeScale()) && fx.plumeCount)
							WxFxPlumesDrawn(Id().GetID());
					}
				}
			}

			// We must draw from lowest level to the highest level so blending looks right.
			if(vol && volCaptured)
			{
			}
			else if(clouds && g_Au.DrawClouds())
			{
				// Select a color for the clouds.
				QColor cloudColor;
				cloudColor.setRedF(WxProfile().cloudColor[0]);
				cloudColor.setGreenF(WxProfile().cloudColor[1]);
				cloudColor.setBlueF(WxProfile().cloudColor[2]);
				cloudColor.setAlphaF(1);

				// Configure cloud shader.
				re.GLSL().CloudShader().Select();
				re.GLSL().CloudShader().SetProjectionModelView(projection * model);
				re.GLSL().CloudShader().SetCloudColor(cloudColor);
				re.GLSL().CloudShader().SetWxOffset(m_WxSPOffset, m_WxVPOffset);

				// Ambient light
				re.GLSL().CloudShader().SetAmbientLight(atmIllumination);

				// Suns
				for(int sunIndex=0; sunIndex<MAX_SUNS; sunIndex++)
				{
					// Sun location was stored in eye space. Shaders want it in the space of this object for lighting calculations.
					const AuGLSun& sun = re.Sun(sunIndex);
					AuPoint sunLoc = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);	// Sun location relative to me.

					QColor sunsetColor = sun.SunsetColor(atmColor, a);

					// Configure shader for object space lighting.
					re.GLSL().CloudShader().SetSun(sunIndex, sun.m_Enabled, sun.m_Attenuation, sun.m_ColorR, sun.m_ColorG,
							sun.m_ColorB, sunLoc.x, sunLoc.y, sunLoc.z, sun.m_DiskRadius,
							sunsetColor.redF(), sunsetColor.greenF(), sunsetColor.blueF());
				}

				float liftMax = (m_Wx.LayerAltitude(*this, AuWeather::MiddleClouds) -
					m_Wx.LayerAltitude(*this, AuWeather::LowClouds)) * .5f;
				re.glDepthFunc(GL_LEQUAL);
				re.glDisable(GL_CULL_FACE);
				{
					float layerAlt = SeaLevelAltitude() + m_Wx.LayerAltitude(*this, AuWeather::LowClouds);
					re.GLSL().CloudShader().SetCloudLayerRadius(layerAlt);
					re.GLSL().CloudShader().SetWxMinimums(m_WxMinSP, m_WxMinVP);
					re.GLSL().CloudShader().SetWxMaximums(m_WxMaxSP, m_WxMaxVP);
					re.GLSL().CloudShader().SetWxTexture(m_glTexWx);
					switch(g_Au.DrawClouds())
					{
					case 1:
						{
							// Display a single cloud layer.
							re.GLSL().CloudShader().SetCloudSunset(.7f);
							re.GLSL().CloudShader().SetCloudLiftMax(0);
							DrawAtmosphereCapped(re, projection * model, layerAlt, false);
						}
						break;
					case 2:
						{
							// Display thick clouds using two layers.
							// Display cloud layers in low to high order.
							re.GLSL().CloudShader().SetCloudSunset(1);	// Full sunset lighting on bottom layer
							for(int tops=0; tops<=1; tops++)
							{
								float lift = liftMax * tops;
								re.GLSL().CloudShader().SetCloudLiftMax(lift);
								DrawAtmosphereCapped(re, projection * model, layerAlt + MAX(lift, 0.f), false);
								if(tops == 0)
									re.GLSL().CloudShader().SetCloudSunset(0);	// Off for remaining layers above.
							}
						}
						break;
					case 3:
						{
							// Display thick clouds using multiple layers.
							// Display cloud layers in low to high order.
							re.GLSL().CloudShader().SetCloudSunset(1);	// Full sunset lighting on bottom layer
							for(int tops=-1; tops<=4; tops++)
							{
								float lift = liftMax * tops / 4;
								re.GLSL().CloudShader().SetCloudLiftMax(lift);
								DrawAtmosphereCapped(re, projection * model, layerAlt + MAX(lift, 0.f), false);
								if(tops == -1)
									re.GLSL().CloudShader().SetCloudSunset(.7f);	// Dim for next layer above.
								else if(tops == 0)
									re.GLSL().CloudShader().SetCloudSunset(0);	// Off for remaining layers above.
							}
						}
						break;
					}
				}
				re.glEnable(GL_CULL_FACE);
				re.glDepthFunc(GL_LESS);

				re.GLSL().CloudShader().Deselect();
			}

			// Configure atmosphere shader.
			re.GLSL().AtmosphereShader().Select();
			re.GLSL().AtmosphereShader().SetProjectionModelView(projection * model);
			atmColor.setAlphaF(0);								// Atmosphere alpha will totally decide the final alpha.
			re.GLSL().AtmosphereShader().SetAtmosphereColor(atmColor);

			// Suns
			for(int sunIndex=0; sunIndex<MAX_SUNS; sunIndex++)
			{
				// Sun location was stored in eye space. Shaders want it in the space of this object for lighting calculations.
				const AuGLSun& sun = re.Sun(sunIndex);
				AuPoint sunLoc = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);	// Sun location relative to me.

				// Configure shader for object space lighting.
				re.GLSL().AtmosphereShader().SetSun(sunIndex, sun.m_Enabled, sun.m_Attenuation, sun.m_ColorR, sun.m_ColorG,
						sun.m_ColorB, sunLoc.x, sunLoc.y, sunLoc.z, sun.m_DiskRadius);
			}

			// Render outer atmosphere shell.
			int shells = 20;
			re.GLSL().AtmosphereShader().SetAtmosphereAlpha(a/shells*(1.f - volHand));
			double baseRad = SeaLevelRadius();
			double topRad = AtmosphereRadius();
			double spanRad = topRad - baseRad;
			for(int shell=1; shell<=shells && AuVolClouds::AtmMode() != 1; shell++)
			{
				double rad = baseRad + spanRad * shell / shells;
				re.GLSL().AtmosphereShader().SetAtmosphereRadius(rad);
				DrawAtmosphereCapped(re, projection * model, rad, true);
			}

			if(volCaptured && volHand > 0.f)
			{
				re.GLSL().AtmosphereShader().Deselect();
				bool expDrawn = false;
				if(AuGLSLShader::ExpGraphics())
				{
					AuExpAtmWorld air;
					ExpAirFill(air, SeaLevelRadius(), AtmosphereRadius(), m_byAtmDensity, (int)AtmosphereType(), IsGasGiant(),
							OrbitZone(), AtmosphereColor());
					AuExpSurf surf;
					AuVolClouds::SetExpSurface(ExpSurfFill(surf) ? &surf : 0);
					expDrawn = re.VolClouds()->DrawExpGlobe(volWorld, m_Atmosphere, projection, model, Id().GetID(),
							ExpCloudShellSize(), SeaLevelEquatorDivisions(), m_glTexFarSurface, atmColor.redF(),
							atmColor.greenF(), atmColor.blueF(), (float)m_byAtmDensity/200.f, atmIllumination,
							OrbitZone() == OZONE_Inferno, volHand, true, m_byAtmDensity && ExpAirOn(re) ? &air : 0);
					AuVolClouds::SetExpSurface(0);
				}
				if(!expDrawn)
					re.VolClouds()->DrawGlobe(volWorld, m_Atmosphere, projection * model, m_glTexFarSurface, atmColor.redF(),
							atmColor.greenF(), atmColor.blueF(), (float)m_byAtmDensity/200.f, atmIllumination,
							OrbitZone() == OZONE_Inferno, volHand, true);
			}

			m_Atmosphere.DeselectGL();

			// Restore blending state to off.
			re.glDisable(GL_BLEND);

			re.GLSL().AtmosphereShader().Deselect();
		}
		break;

	case 2:		// Viewer is not inside the atmosphere and is far enough away that we can just render it as a blended sphere.
	case 3:		// Viewer is at world but at globe isn't ready yet.
		{
			// Insure weather render data has been created. This way we only create it when we need it.
			if(viewerContext == 2 && g_Au.DrawClouds())
				CreateWeatherRenderData(re, mm);

			// Calculate a radius for this model that accounts for the radius of the visible atmosphere.
			float atmAlpha = (float)m_byAtmDensity / 200.f;		// Range is 0 to .5
			double radius = SeaLevelRadius();
			double atmRadius = radius;

			QColor atmColor = AtmosphereColor();
			atmColor.setAlphaF(atmAlpha);						// Atmosphere density is the alpha value of the atmosphere color.

			// Viewer is not inside the atmosphere but can see the contents of the atmosphere from a distance.
			m_Atmosphere.SelectGL();

			bool airlessDrawn = false;
			if(viewerContext == 2 && !m_byAtmDensity && ExpAirlessOn(re)
					&& ExpAirlessPixels(projection, model, SeaLevelRadius(), re) >= 8.)
			{
				DaAtomList subs;
				ListSubatoms(subs);
				AuVolCloudWorld volWorld;
				ExpAirlessFill(volWorld, re, model, SeaLevelRadius(), subs);
				re.VolClouds()->SetView(projection, model);
				AuExpSurf surf;
				AuVolClouds::SetExpSurface(ExpSurfFill(surf) ? &surf : 0);
				airlessDrawn = re.VolClouds()->DrawExpGlobe(volWorld, m_Atmosphere, projection, model, Id().GetID(), 0,
						SeaLevelEquatorDivisions(), m_glTexFarSurface, atmColor.redF(), atmColor.greenF(), atmColor.blueF(),
						0.f, atmIllumination, OrbitZone() == OZONE_Inferno, 1.f, false, 0);
				AuVolClouds::SetExpSurface(0);
			}
			if(airlessDrawn)
			{
			}
			else if(viewerContext == 2 && VolCloudsActive(re))
			{
				double viewDistance = AuPoint(model.UnProject(re.EyeLocation())).Length();
				VolCloudStormWork(viewDistance);
				AuVolCloudWorld volWorld;
				VolCloudFill(volWorld, re, model, false);
				re.VolClouds()->SetView(projection, model);
				bool expDrawn = false;
				if(AuGLSLShader::ExpGraphics())
				{
					AuExpAtmWorld air;
					ExpAirFill(air, SeaLevelRadius(), AtmosphereRadius(), m_byAtmDensity, (int)AtmosphereType(), IsGasGiant(),
							OrbitZone(), AtmosphereColor());
					AuExpSurf surf;
					AuVolClouds::SetExpSurface(ExpSurfFill(surf) ? &surf : 0);
					expDrawn = re.VolClouds()->DrawExpGlobe(volWorld, m_Atmosphere, projection, model, Id().GetID(),
							ExpCloudShellSize(), SeaLevelEquatorDivisions(), m_glTexFarSurface, atmColor.redF(),
							atmColor.greenF(), atmColor.blueF(), atmAlpha, atmIllumination, OrbitZone() == OZONE_Inferno, 1.f,
							false, m_byAtmDensity && ExpAirOn(re) ? &air : 0);
					AuVolClouds::SetExpSurface(0);
				}
				if(!expDrawn)
					re.VolClouds()->DrawGlobe(volWorld, m_Atmosphere, projection * model, m_glTexFarSurface, atmColor.redF(),
							atmColor.greenF(), atmColor.blueF(), atmAlpha, atmIllumination, OrbitZone() == OZONE_Inferno, 1.f,
							false);
			}
			else if(viewerContext == 2 && g_Au.DrawClouds())
			{
				// Draw world with clouds
				if(OrbitZone() == OZONE_Inferno)
				{
					// Configure far globe shader. All planet details are blended into a single surface texture.
					re.GLSL().FarGlobeLitLavaCloudsShader().Select();
					re.GLSL().FarGlobeLitLavaCloudsShader().SetProjectionModelView(projection * model);
					re.GLSL().FarGlobeLitLavaCloudsShader().SetAtmosphereColor(atmColor);
					re.GLSL().FarGlobeLitLavaCloudsShader().SetAtmosphereRadius(atmRadius);
					re.GLSL().FarGlobeLitLavaCloudsShader().SetPlanetTexture(m_glTexFarSurface);
					re.GLSL().FarGlobeLitLavaCloudsShader().SetWxOffset(m_WxSPOffset, m_WxVPOffset);
					re.GLSL().FarGlobeLitLavaCloudsShader().SetLowWxMinimums(m_WxMinSP, m_WxMinVP);
					re.GLSL().FarGlobeLitLavaCloudsShader().SetLowWxMaximums(m_WxMaxSP, m_WxMaxVP);
					re.GLSL().FarGlobeLitLavaCloudsShader().SetLowWxTexture(m_glTexWx);

					// Ambient light
					re.GLSL().FarGlobeLitLavaCloudsShader().SetAmbientLight(atmIllumination);

					re.GLSL().FarGlobeLitLavaCloudsShader().SetShadowBodiesLocal(model);
					if(AuGLSLShader::ExpGraphics())
					{
						AuPoint eyeExp = model.UnProject(re.EyeLocation());
						AuGLSLExpEye(re, (float)eyeExp.x, (float)eyeExp.y, (float)eyeExp.z, m_byAtmDensity ? 0.f : 1.f);
					}

					// Suns
					for(int sunIndex=0; sunIndex<MAX_SUNS; sunIndex++)
					{
						// Sun location was stored in eye space. Shaders want it in object space for lighting calculations.
						const AuGLSun& sun = re.Sun(sunIndex);
						AuPoint sunLoc = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);	// Sun location relative to me.

						// Configure shader for object space lighting.
						re.GLSL().FarGlobeLitLavaCloudsShader().SetSun(sunIndex, sun.m_Enabled, sun.m_Attenuation, sun.m_ColorR,
								sun.m_ColorG, sun.m_ColorB, sunLoc.x, sunLoc.y, sunLoc.z, sun.m_DiskRadius);
					}

					// Render the planet.
					m_Atmosphere.DrawGL();

					re.GLSL().FarGlobeLitLavaCloudsShader().Deselect();
				}
				else
				{
					// Configure far globe shader. All planet details are blended into a single surface texture.
					re.GLSL().FarGlobeLitCloudsShader().Select();
					re.GLSL().FarGlobeLitCloudsShader().SetProjectionModelView(projection * model);
					re.GLSL().FarGlobeLitCloudsShader().SetAtmosphereColor(atmColor);
					re.GLSL().FarGlobeLitCloudsShader().SetAtmosphereRadius(atmRadius);
					re.GLSL().FarGlobeLitCloudsShader().SetPlanetTexture(m_glTexFarSurface);
					re.GLSL().FarGlobeLitCloudsShader().SetWxOffset(m_WxSPOffset, m_WxVPOffset);
					re.GLSL().FarGlobeLitCloudsShader().SetLowWxMinimums(m_WxMinSP, m_WxMinVP);
					re.GLSL().FarGlobeLitCloudsShader().SetLowWxMaximums(m_WxMaxSP, m_WxMaxVP);
					re.GLSL().FarGlobeLitCloudsShader().SetLowWxTexture(m_glTexWx);

					// Ambient light
					re.GLSL().FarGlobeLitCloudsShader().SetAmbientLight(atmIllumination);

					re.GLSL().FarGlobeLitCloudsShader().SetShadowBodiesLocal(model);
					if(AuGLSLShader::ExpGraphics())
					{
						AuPoint eyeExp = model.UnProject(re.EyeLocation());
						AuGLSLExpEye(re, (float)eyeExp.x, (float)eyeExp.y, (float)eyeExp.z, m_byAtmDensity ? 0.f : 1.f);
					}

					// Suns
					for(int sunIndex=0; sunIndex<MAX_SUNS; sunIndex++)
					{
						// Sun location was stored in eye space. Shaders want it in object space for lighting calculations.
						const AuGLSun& sun = re.Sun(sunIndex);
						AuPoint sunLoc = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);	// Sun location relative to me.

						// Configure shader for object space lighting.
						re.GLSL().FarGlobeLitCloudsShader().SetSun(sunIndex, sun.m_Enabled, sun.m_Attenuation, sun.m_ColorR,
								sun.m_ColorG, sun.m_ColorB, sunLoc.x, sunLoc.y, sunLoc.z, sun.m_DiskRadius);
					}

					// Render the planet.
					m_Atmosphere.DrawGL();

					re.GLSL().FarGlobeLitCloudsShader().Deselect();
				}
			}
			else
			{
				// Draw world without clouds.
				if(OrbitZone() == OZONE_Inferno)
				{
					// Configure far globe shader. All planet details are blended into a single surface texture.
					re.GLSL().FarGlobeLitLavaShader().Select();
					re.GLSL().FarGlobeLitLavaShader().SetProjectionModelView(projection * model);
					re.GLSL().FarGlobeLitLavaShader().SetAtmosphereColor(atmColor);
					re.GLSL().FarGlobeLitLavaShader().SetAtmosphereRadius(atmRadius);
					re.GLSL().FarGlobeLitLavaShader().SetPlanetTexture(m_glTexFarSurface);

					// Ambient light
					re.GLSL().FarGlobeLitLavaShader().SetAmbientLight(atmIllumination);

					re.GLSL().FarGlobeLitLavaShader().SetShadowBodiesLocal(model);
					if(AuGLSLShader::ExpGraphics())
					{
						AuPoint eyeExp = model.UnProject(re.EyeLocation());
						AuGLSLExpEye(re, (float)eyeExp.x, (float)eyeExp.y, (float)eyeExp.z, m_byAtmDensity ? 0.f : 1.f);
					}

					// Suns
					for(int sunIndex=0; sunIndex<MAX_SUNS; sunIndex++)
					{
						// Sun location was stored in eye space. Shaders want it in object space for lighting calculations.
						const AuGLSun& sun = re.Sun(sunIndex);
						AuPoint sunLoc = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);	// Sun location relative to me.

						// Configure shader for object space lighting.
						re.GLSL().FarGlobeLitLavaShader().SetSun(sunIndex, sun.m_Enabled, sun.m_Attenuation, sun.m_ColorR,
								sun.m_ColorG, sun.m_ColorB, sunLoc.x, sunLoc.y, sunLoc.z, sun.m_DiskRadius);
					}

					// Render the planet.
					m_Atmosphere.DrawGL();

					re.GLSL().FarGlobeLitLavaShader().Deselect();
				}
				else
				{
					// Configure far globe shader. All planet details are blended into a single surface texture.
					re.GLSL().FarGlobeLitShader().Select();
					re.GLSL().FarGlobeLitShader().SetProjectionModelView(projection * model);
					re.GLSL().FarGlobeLitShader().SetAtmosphereColor(atmColor);
					re.GLSL().FarGlobeLitShader().SetAtmosphereRadius(atmRadius);
					re.GLSL().FarGlobeLitShader().SetPlanetTexture(m_glTexFarSurface);

					// Ambient light
					re.GLSL().FarGlobeLitShader().SetAmbientLight(atmIllumination);

					re.GLSL().FarGlobeLitShader().SetShadowBodiesLocal(model);
					if(AuGLSLShader::ExpGraphics())
					{
						AuPoint eyeExp = model.UnProject(re.EyeLocation());
						AuGLSLExpEye(re, (float)eyeExp.x, (float)eyeExp.y, (float)eyeExp.z, m_byAtmDensity ? 0.f : 1.f);
					}

					// Suns
					for(int sunIndex=0; sunIndex<MAX_SUNS; sunIndex++)
					{
						// Sun location was stored in eye space. Shaders want it in object space for lighting calculations.
						const AuGLSun& sun = re.Sun(sunIndex);
						AuPoint sunLoc = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);	// Sun location relative to me.

						// Configure shader for object space lighting.
						re.GLSL().FarGlobeLitShader().SetSun(sunIndex, sun.m_Enabled, sun.m_Attenuation, sun.m_ColorR,
								sun.m_ColorG, sun.m_ColorB, sunLoc.x, sunLoc.y, sunLoc.z, sun.m_DiskRadius);
					}

					// Render the planet.
					m_Atmosphere.DrawGL();

					re.GLSL().FarGlobeLitShader().Deselect();
				}
			}

			m_Atmosphere.DeselectGL();
		}
		break;
	}
}

// Lookup table for all worlds with vegetation.
// The resulting image is only 1 pixel tall in Y.
// The single row of pixels indicates the WORLDTEX_TYPE at each altitude interpolated across the range of MinRadius to PeakRadius.
// The WORLDTEX_TYPE is stored in the R (red) value of each pixel. An altitude factor is placed on each vertex of the model that is
// also interpolated in the range of MinRadius to PeakRadius. The fragment shader uses the value it receives, which gets
// interpolated between the relevant vertexes, to decide which texture tile in the terrain texture palette to use at that fragment's
// altitude. A little noise is mixed in to avoid perfectly straight lines along altitude boundaries on flat terrain polygons.
QImage DaWorldGlobe::CreateFarVegetationLookupTable(float maxAltMSL, float minAltMSL, GLuint terElevTex[5]) const
{
	// Select textures to use for the various terrain elevations.
	terElevTex[0] = s_TexTerPalette[WORLDTEX_RockGrayHeavy];	// TER_Peak, TER_Alpine, and TER_Highlands are ALWAYS the same.
	terElevTex[1] = s_TexTerPalette[WORLDTEX_DirtModerate];		// TER_Midlands
	terElevTex[2] = s_TexTerPalette[WORLDTEX_DirtCoarse];		// TER_Lowlands
	terElevTex[3] = s_TexTerPalette[WORLDTEX_DirtHeavy];		// TER_Coastal
	terElevTex[4] = s_TexTerPalette[WORLDTEX_SeaWater];			// TER_ContinentalShelf, TER_SeaFloor, TER_SeaTrench
	Q_ASSERT(terElevTex[0]);

	float altRange = maxAltMSL - minAltMSL;						// Range of altitudes on this planet

	const int iSize = 1024;
	QImage image = QImage(iSize, 1, QImage::Format_RGB32);
	for(int x=0; x<iSize; x++)
	{
		float texCoord = (float)x/iSize;	// Calculate texture coordinate of the 'x' pixel in the range 0..1.

		// Calculate WORLDTEX_TYPE index for 'r' value of lookup table pixel.
		float altitudeMSL = (minAltMSL + texCoord * altRange);
		int terIndex = TerrainElevationType(altitudeMSL) - 2;	// Make TER_Peak, TER_Alpine and TER_Highlands the same.
		if(terIndex < 0)
			terIndex = 0;
		else if(terIndex > 4)
			terIndex = 4;

		image.setPixel(x, 0, qRgba(terIndex*255/5, 0, 0, 255));
	}

	return image;
}

QImage DaWorldGlobe::CreateAtVegetationLookupTable(float maxAltMSL, float minAltMSL, GLuint terElevTex[5]) const
{
	// Select textures to use for the various terrain elevations.
	terElevTex[0] = s_TexTerPalette[WORLDTEX_RockGrayHeavy];	// TER_Peak, TER_Alpine, and TER_Highlands are ALWAYS the same.
	terElevTex[1] = s_TexTerPalette[WORLDTEX_DirtModerate];		// TER_Midlands
	terElevTex[2] = s_TexTerPalette[WORLDTEX_DirtCoarse];		// TER_Lowlands
	terElevTex[3] = s_TexTerPalette[WORLDTEX_DirtHeavy];		// TER_Coastal
	terElevTex[4] = s_TexTerPalette[WORLDTEX_SandSmooth];		// TER_ContinentalShelf, TER_SeaFloor, TER_SeaTrench
	Q_ASSERT(terElevTex[0]);

	float altRange = maxAltMSL - minAltMSL;						// Range of altitudes on this planet

	const int iSize = 1024;
	QImage image = QImage(iSize, 1, QImage::Format_RGB32);
	for(int x=0; x<iSize; x++)
	{
		float texCoord = (float)x/iSize;	// Calculate texture coordinate of the 'x' pixel in the range 0..1.

		// Calculate WORLDTEX_TYPE index for 'r' value of lookup table pixel.
		float altitudeMSL = (minAltMSL + texCoord * altRange);
		int terIndex = TerrainElevationType(altitudeMSL) - 2;	// Make TER_Peak, TER_Alpine and TER_Highlands the same.
		if(terIndex < 0)
			terIndex = 0;
		else if(terIndex > 4)
			terIndex = 4;

		image.setPixel(x, 0, qRgba(terIndex*255/5, 0, 0, 255));
	}

	return image;
}

QImage DaWorldGlobe::CreateAtMoonLookupTable(float maxAltMSL, float minAltMSL, GLuint terElevTex[5]) const
{
	// Select textures to use for the various terrain elevations.
	// Choose textures based on orbit zone
	GLubyte texIndexSea, texIndexLand, texIndexMt;
	if(OrbitZone() == OZONE_Inferno)
	{
		texIndexSea = WORLDTEX_RockBrown;
		texIndexLand = WORLDTEX_RockBrownModerate;
		texIndexMt = WORLDTEX_RockGrayCoarse;
	}
	else if((OrbitZone() == OZONE_Frigid || OrbitZone() == OZONE_Penumbral))
	{
		texIndexSea = WORLDTEX_RockGrayHeavy;
		texIndexLand = WORLDTEX_DirtGray;
		texIndexMt = WORLDTEX_IceModerate;
	}
	else
	{
		texIndexSea = WORLDTEX_RockGrayHeavy;
		texIndexLand = WORLDTEX_DirtGray;
		texIndexMt = WORLDTEX_RockGraySmooth;
	}
	terElevTex[0] = s_TexTerPalette[texIndexMt];		// TER_Peak, TER_Alpine, and TER_Highlands are ALWAYS the same.
	terElevTex[1] = s_TexTerPalette[texIndexLand];		// TER_Midlands
	terElevTex[2] = s_TexTerPalette[texIndexSea];		// TER_Lowlands
	terElevTex[3] = s_TexTerPalette[texIndexSea];		// TER_Coastal
	terElevTex[4] = s_TexTerPalette[texIndexSea];		// TER_ContinentalShelf, TER_SeaFloor, TER_SeaTrencth
	Q_ASSERT(terElevTex[0]);

	float altRange = maxAltMSL - minAltMSL;						// Range of altitudes on this planet

	const int iSize = 1024;
	QImage image = QImage(iSize, 1, QImage::Format_RGB32);
	for(int x=0; x<iSize; x++)
	{
		float texCoord = (float)x/iSize;	// Calculate texture coordinate of the 'x' pixel in the range 0..1.

		// Calculate WORLDTEX_TYPE index for 'r' value of lookup table pixel.
		float altitudeMSL = (minAltMSL + texCoord * altRange);
		int terIndex = TerrainElevationType(altitudeMSL) - 2;	// Make TER_Peak, TER_Alpine and TER_Highlands the same.
		if(terIndex < 0)
			terIndex = 0;
		else if(terIndex > 4)
			terIndex = 4;

		image.setPixel(x, 0, qRgba(terIndex*255/5, 0, 0, 255));
	}

	return image;
}

QImage DaWorldGlobe::CreateFarMoonLookupTable(float maxAltMSL, float minAltMSL, GLuint terElevTex[5]) const
{
	// Select textures to use for the various terrain elevations.
	// Choose textures based on orbit zone
	GLubyte texIndexSea, texIndexLand, texIndexMt;
	if(OrbitZone() == OZONE_Inferno)
	{
		texIndexSea = WORLDTEX_RockBrown;
		texIndexLand = WORLDTEX_RockBrownModerate;
		texIndexMt = WORLDTEX_RockGrayCoarse;
	}
	else if((OrbitZone() == OZONE_Frigid || OrbitZone() == OZONE_Penumbral))
	{
		texIndexSea = WORLDTEX_RockGrayHeavy;
		texIndexLand = WORLDTEX_DirtGray;
		texIndexMt = WORLDTEX_IceModerate;
	}
	else
	{
		texIndexSea = WORLDTEX_RockGrayHeavy;
		texIndexLand = WORLDTEX_DirtGray;
		texIndexMt = WORLDTEX_RockGraySmooth;
	}
	terElevTex[0] = s_TexTerPalette[texIndexMt];	// TER_Peak, TER_Alpine, and TER_Highlands are ALWAYS the same.
	terElevTex[1] = s_TexTerPalette[texIndexLand];		// TER_Midlands
	terElevTex[2] = s_TexTerPalette[texIndexSea];		// TER_Lowlands
	terElevTex[3] = s_TexTerPalette[texIndexSea];		// TER_Coastal
	terElevTex[4] = s_TexTerPalette[texIndexSea];		// TER_ContinentalShelf, TER_SeaFloor, TER_SeaTrench
	Q_ASSERT(terElevTex[0]);

	float altRange = maxAltMSL - minAltMSL;						// Range of altitudes on this planet

	const int iSize = 1024;
	QImage image = QImage(iSize, 1, QImage::Format_RGB32);
	for(int x=0; x<iSize; x++)
	{
		float texCoord = (float)x/iSize;	// Calculate texture coordinate of the 'x' pixel in the range 0..1.

		// Calculate WORLDTEX_TYPE index for 'r' value of lookup table pixel.
		float altitudeMSL = (minAltMSL + texCoord * altRange);
		int terIndex = TerrainElevationType(altitudeMSL) - 2;	// Make TER_Peak, TER_Alpine and TER_Highlands the same.
		if(terIndex < 0)
			terIndex = 0;
		else if(terIndex > 4)
			terIndex = 4;

		image.setPixel(x, 0, qRgba(terIndex*255/5, 0, 0, 255));
	}

	return image;
}

QImage DaWorldGlobe::CreateAtInfernoLookupTable(float maxAltMSL, float minAltMSL, GLuint terElevTex[5]) const
{
	// Select textures to use for the various terrain elevations.
	terElevTex[0] = s_TexTerPalette[WORLDTEX_RockGrayHeavy];	// TER_Peak, TER_Alpine, and TER_Highlands are ALWAYS the same.
	terElevTex[1] = s_TexTerPalette[WORLDTEX_RockGrayCoarse];	// TER_Midlands
	terElevTex[2] = s_TexTerPalette[WORLDTEX_RockRedModerate];	// TER_Lowlands
	terElevTex[3] = s_TexTerPalette[WORLDTEX_RockRedHeavy];		// TER_Coastal
	terElevTex[4] = s_TexTerPalette[WORLDTEX_RockGrayCoarse];	// TER_ContinentalShelf, TER_SeaFloor, TER_SeaTrenct
	Q_ASSERT(terElevTex[0]);

	float altRange = maxAltMSL - minAltMSL;						// Range of altitudes on this planet

	const int iSize = 1024;
	QImage image = QImage(iSize, 1, QImage::Format_RGB32);
	for(int x=0; x<iSize; x++)
	{
		float texCoord = (float)x/iSize;	// Calculate texture coordinate of the 'x' pixel in the range 0..1.

		// Calculate WORLDTEX_TYPE index for 'r' value of lookup table pixel.
		float altitudeMSL = (minAltMSL + texCoord * altRange);
		int terIndex = TerrainElevationType(altitudeMSL) - 2;	// Make TER_Peak, TER_Alpine and TER_Highlands the same.
		if(terIndex < 0)
			terIndex = 0;
		else if(terIndex > 4)
			terIndex = 4;

		image.setPixel(x, 0, qRgba(terIndex*255/5, 0, 0, 255));
	}

	return image;
}

QImage DaWorldGlobe::CreateFarInfernoLookupTable(float maxAltMSL, float minAltMSL, GLuint terElevTex[5]) const
{
	// Select textures to use for the various terrain elevations.
	terElevTex[0] = s_TexTerPalette[WORLDTEX_RockGrayHeavy];	// TER_Peak, TER_Alpine, and TER_Highlands are ALWAYS the same.
	terElevTex[1] = s_TexTerPalette[WORLDTEX_RockGrayCoarse];	// TER_Midlands
	terElevTex[2] = s_TexTerPalette[WORLDTEX_RockRedModerate];	// TER_Lowlands
	terElevTex[3] = s_TexTerPalette[WORLDTEX_RockRedHeavy];		// TER_Coastal
	terElevTex[4] = s_TexTerPalette[WORLDTEX_Magma];			// TER_ContinentalShelf, TER_SeaFloor, TER_SeaTrenct
	Q_ASSERT(terElevTex[0]);

	float altRange = maxAltMSL - minAltMSL;						// Range of altitudes on this planet

	const int iSize = 1024;
	QImage image = QImage(iSize, 1, QImage::Format_RGB32);
	for(int x=0; x<iSize; x++)
	{
		float texCoord = (float)x/iSize;	// Calculate texture coordinate of the 'x' pixel in the range 0..1.

		// Calculate WORLDTEX_TYPE index for 'r' value of lookup table pixel.
		float altitudeMSL = (minAltMSL + texCoord * altRange);
		int terIndex = TerrainElevationType(altitudeMSL) - 2;	// Make TER_Peak, TER_Alpine and TER_Highlands the same.
		if(terIndex < 0)
			terIndex = 0;
		else if(terIndex > 4)
			terIndex = 4;

		image.setPixel(x, 0, qRgba(terIndex*255/5, 0, 0, 255));
	}

	return image;
}

QImage DaWorldGlobe::CreateAtFrigidLookupTable(float maxAltMSL, float minAltMSL, GLuint terElevTex[5]) const
{
	// Select textures to use for the various terrain elevations.
	terElevTex[0] = s_TexTerPalette[WORLDTEX_IceModerate];		// TER_Peak, TER_Alpine, and TER_Highlands are ALWAYS the same.
	terElevTex[1] = s_TexTerPalette[WORLDTEX_RockGrayModerate];	// TER_Midlands
	terElevTex[2] = s_TexTerPalette[WORLDTEX_DirtModerate];		// TER_Lowlands
	terElevTex[3] = s_TexTerPalette[WORLDTEX_Pebbles];			// TER_Coastal
	terElevTex[4] = s_TexTerPalette[WORLDTEX_RockGrayHeavy];	// TER_ContinentalShelf, TER_SeaFloor, TER_SeaTrenct
	Q_ASSERT(terElevTex[0]);

	float altRange = maxAltMSL - minAltMSL;						// Range of altitudes on this planet

	const int iSize = 1024;
	QImage image = QImage(iSize, 1, QImage::Format_RGB32);
	for(int x=0; x<iSize; x++)
	{
		float texCoord = (float)x/iSize;	// Calculate texture coordinate of the 'x' pixel in the range 0..1.

		// Calculate WORLDTEX_TYPE index for 'r' value of lookup table pixel.
		float altitudeMSL = (minAltMSL + texCoord * altRange);
		int terIndex = TerrainElevationType(altitudeMSL) - 2;	// Make TER_Peak, TER_Alpine and TER_Highlands the same.
		if(terIndex < 0)
			terIndex = 0;
		else if(terIndex > 4)
			terIndex = 4;

		image.setPixel(x, 0, qRgba(terIndex*255/5, 0, 0, 255));
	}

	return image;
}

QImage DaWorldGlobe::CreateFarFrigidLookupTable(float maxAltMSL, float minAltMSL, GLuint terElevTex[5]) const
{
	// Select textures to use for the various terrain elevations.
	terElevTex[0] = s_TexTerPalette[WORLDTEX_IceModerate];		// TER_Peak, TER_Alpine, and TER_Highlands are ALWAYS the same.
	terElevTex[1] = s_TexTerPalette[WORLDTEX_RockGrayModerate];	// TER_Midlands
	terElevTex[2] = s_TexTerPalette[WORLDTEX_DirtModerate];		// TER_Lowlands
	terElevTex[3] = s_TexTerPalette[WORLDTEX_Pebbles];			// TER_Coastal
	terElevTex[4] = s_TexTerPalette[WORLDTEX_SupercooledLiquid];	// TER_ContinentalShelf
	Q_ASSERT(terElevTex[0]);

	float altRange = maxAltMSL - minAltMSL;						// Range of altitudes on this planet

	const int iSize = 1024;
	QImage image = QImage(iSize, 1, QImage::Format_RGB32);
	for(int x=0; x<iSize; x++)
	{
		float texCoord = (float)x/iSize;	// Calculate texture coordinate of the 'x' pixel in the range 0..1.

		// Calculate WORLDTEX_TYPE index for 'r' value of lookup table pixel.
		float altitudeMSL = (minAltMSL + texCoord * altRange);
		int terIndex = TerrainElevationType(altitudeMSL) - 2;	// Make TER_Peak, TER_Alpine and TER_Highlands the same.
		if(terIndex < 0)
			terIndex = 0;
		else if(terIndex > 4)
			terIndex = 4;

		image.setPixel(x, 0, qRgba(terIndex*255/5, 0, 0, 255));
	}

	return image;
}

// Create the lookup table used to index the tiles in the texture atlas
// Some planet types have different rules to follow
GLuint DaWorldGlobe::CreateFarLookupTable(AuGLEffects &re, float maxAltMSL, float minAltMSL, GLuint terElevTex[5]) const
{
	//qDebug() << "DaWorldGlobe::CreateFarLookupTable" << Id() << Name() << maxAltMSL << minAltMSL;
	QImage image;
	if(CanHaveFlora())
		image = CreateFarVegetationLookupTable(maxAltMSL, minAltMSL, terElevTex);
	else if(!CanHaveAtmosphere())
		image = CreateFarMoonLookupTable(maxAltMSL, minAltMSL, terElevTex);
	else if(OrbitZone() == OZONE_Inferno)
		image = CreateFarInfernoLookupTable(maxAltMSL, minAltMSL, terElevTex);
	else if((OrbitZone() == OZONE_Frigid || OrbitZone() == OZONE_Penumbral))
		image = CreateFarFrigidLookupTable(maxAltMSL, minAltMSL, terElevTex);
	else
		image = CreateFarVegetationLookupTable(maxAltMSL, minAltMSL, terElevTex);
	const GroundLook look = GetGroundLook(*this);
	for(int i=0; i<5; i++)
		if(i < 4 || FarSeaTile(look.kind) < 0)
			terElevTex[i] = GroundTileTexture(look.tiles[i]);

	// Use nearest filter for the lookup table texture because the values stored in the texture must not be linear interpolated.
	QString farLUT = QString("%1FLUT").arg(Id().StringId());
	GLuint lu = re.CreateTextureFromBitmap(Id().GetID(), farLUT, image, GL_NEAREST, GL_NEAREST);
	return lu;
}

// Create the lookup table used to index the tiles in the texture atlas
// Some planet types have different rules to follow
GLuint DaWorldGlobe::CreateAtLookupTable(AuGLEffects &re, float maxAltMSL, float minAltMSL, GLuint terElevTex[5]) const
{
	//qDebug() << "DaWorldGlobe::CreateAtLookupTable" << Id() << Name() << maxAltMSL << minAltMSL;
	QImage image;
	if(CanHaveFlora())
		image = CreateAtVegetationLookupTable(maxAltMSL, minAltMSL, terElevTex);
	else if(!CanHaveAtmosphere())
		image = CreateAtMoonLookupTable(maxAltMSL, minAltMSL, terElevTex);
	else if(OrbitZone() == OZONE_Inferno)
		image = CreateAtInfernoLookupTable(maxAltMSL, minAltMSL, terElevTex);
	else if((OrbitZone() == OZONE_Frigid || OrbitZone() == OZONE_Penumbral))
		image = CreateAtFrigidLookupTable(maxAltMSL, minAltMSL, terElevTex);
	else
		image = CreateAtVegetationLookupTable(maxAltMSL, minAltMSL, terElevTex);
	const GroundLook look = GetGroundLook(*this);
	for(int i=0; i<5; i++)
		terElevTex[i] = GroundTileTexture(look.tiles[i]);

	// Use nearest filter for the lookup table texture because the values stored in the texture must not be linear interpolated.
	QString lutName = QString("%1.LUT").arg(Id().StringId());
	GLuint lu = re.CreateTextureFromBitmap(Id().GetID(), lutName, image, GL_NEAREST, GL_NEAREST);
	return lu;
}

void DaWorldGlobe::CreateGrassTexture(AuGLEffects& re, AuGLModelMaker& mm)
{
	if(!m_pFlora)
		return;
	//qDebug() << "DaWorldGlobe::CreateGrassTexture" << Id() << Name();

	QString texName = QString("%1GHigh").arg(Id().StringId());

	AuPlantJobs& pj = GetPlantJobs(m_PlantJobs);
	AuPlantStats& st = AuPlantStats::Get();
	pj.m_GrassWanted = true;
	QElapsedTimer here;
	here.start();
	if(!pj.m_GrassJob)
	{
		if(!pj.MayStart(-1))
			return;
		pj.m_GrassJob = new AuGrassTexJob(false);
		AuGrassInputs& in = pj.m_GrassJob->m_In;
		in.genSeed = GenSeed();
		in.tileSize = g_Au.GroundTextureSize();
		in.recolor = g_Au.NewFlora() || (!g_Au.ClassicGroundTextures() && !FloraGen::Theme::Of(in.genSeed).m_Earth);
		for(int resourceZone=0; resourceZone<ResourceZones(); resourceZone++)
		{
			QImage grass[3];
			// QPixmap: It is not safe to use pixmaps outside the GUI thread
			//if(!mm.GrassImages(grass[0], grass[1], grass[2], m_pFlora[resourceZone], Id(), genSeed, resourceZone))
				//return;
			m_pFlora[resourceZone].PaintGroundCover(grass[0], grass[1], grass[2], in.genSeed, resourceZone, m_tmFloraChange);
			if(in.recolor)
			{
				const FloraGen::World fw = FloraGen::World::Derive(in.genSeed, -1.f, g_Au.ClassicGroundTextures());
				for(int glat=0; glat<3; glat++)
					in.traits.append(FloraGen::Traits::Derive(
							m_pFlora[resourceZone].GroundCover((AuFloraDNA::ZONE)glat).DNA(), fw, glat, false, 99));
			}
			for(int glat=0; glat<3; glat++)
				in.tiles.append(grass[glat]);
		}

		mm.DeleteGrassImages(Id());
		pj.Start(pj.m_GrassJob, AuPlantJobs::GrassPriority);
		st.grassStarted++;
		st.grassNs += here.nsecsElapsed();
		return;
	}

	if(!pj.m_GrassJob->m_Done.loadAcquire())
		return;
	if(pj.m_GrassJob->m_Image.isNull())
	{
		delete pj.m_GrassJob;
		pj.m_GrassJob = 0;
		pj.Failed(-1);
		return;
	}
	m_glTexGrass = re.CreateTextureFromBitmap(Id().GetID(), texName, pj.m_GrassJob->m_Image, GL_LINEAR, GL_LINEAR, true);
	delete pj.m_GrassJob;
	pj.m_GrassJob = 0;
	st.grassDone++;
	st.grassNs += here.nsecsElapsed();
}

QString DaWorldGlobe::CustomSurfaceCacheSuffix() const
{
	m_GlobeLock.lockForRead();
	int tag = AuCustomWorlds::TagOf(m_TerrainWaterFactor);
	m_GlobeLock.unlock();
	const AuCustomWorld* cw = tag ? AuCustomWorlds::ByTag(tag) : 0;
	if(!cw)
		return QString();
	QString sig = QString("%1|%2|%3|%4|%5|%6").arg(cw->m_HeightmapFile).arg(cw->m_LowM).arg(cw->m_HighM)
			.arg(cw->m_Detail).arg(cw->m_Style).arg(cw->m_HmW);
	return QString("K%1").arg(qHash(sig), 8, 16, QChar('0'));
}

void DaWorldGlobe::LoadCachedSurfaceImage(const AuId& id, QImage& surface, int iViewSizeX, const AuTime& floraChange) const
{
	if(g_Au.IsSceneSolo())
		return;
	// Try loading the far world texture image from a cache file.
	QDir cacheDir(g_Au.CacheGame());
	QString cacheFileName = cacheDir.absoluteFilePath(QString(g_Au.ClassicGroundTextures()
			? "WTF%1X%2L2C" : "WTF%1X%2L2").arg(id.GetID()).arg(iViewSizeX) + CustomSurfaceCacheSuffix());
	QFile cacheFile(cacheFileName);
	if(cacheFile.open(QIODevice::ReadOnly))
	{
		// Load from cache file.
		QDataStream dsfile(&cacheFile);
		dsfile.setVersion(QDataStream::Qt_4_1);

		// Read the header from the file.
		quint8 fileType;
		quint8 fileVersion;
		QDateTime storeTime;								// Date/time the cache file was created.
		dsfile >> fileType;
		dsfile >> fileVersion;
		dsfile >> storeTime;
		storeTime.setTimeSpec(Qt::UTC);
		if(fileType == WORLD_TEXTURE_FAR_CACHE && fileVersion == WORLD_TEXTURE_FAR_VER &&
				(floraChange.IsNull() || storeTime == floraChange.UTC()))
		{
			// Cache file looks good.
			// Read the compressed byte array from the file.
			QByteArray bcomp;
			dsfile >> bcomp;

			if(!bcomp.isEmpty())
			{
				// Uncompress the byte array.
				QByteArray ba = AuUncompress(bcomp, __FILE__, __LINE__,cacheFileName);

				// Read the model cache from the uncompressed byte array.
				QDataStream ds(&ba, QIODevice::ReadOnly);
				ds.setVersion(QDataStream::Qt_4_1);
				ds >> surface;
			}
		}

		// Close the file.
		cacheFile.close();

		//qDebug() << "DaWorldGlobe::LoadCachedSurfaceImage" << id << Name() << "image loaded from cache"
			//<< surface.width() << surface.height() << surface.depth() << surface.bitPlaneCount();
	}
}

// iViewSizeX is the pixel width of the resulting texture. The height of the texture will be iViewSizeX/2.
GLuint DaWorldGlobe::CreatePlanetTexture(AuAtomRenderInfo& ari, int iViewSizeX, bool drawCities)
{
	if(!drawCities)
	{
		// Try loading the surface texture image from a cache file.
		QImage imtex;
		LoadCachedSurfaceImage(imtex, iViewSizeX);
		if(!imtex.isNull())
		{
			// Create a texture from the image.
			//qDebug() << "DaWorldGlobe::CreatePlanetTexture" << Id() << Name() << "image loaded from cache"
				//<< imtex.width() << imtex.height() << imtex.depth() << imtex.bitPlaneCount();
			GLuint glTexSurface;
			ari.re->glGenTextures(1, &glTexSurface);
			ari.re->glBindTexture(GL_TEXTURE_2D, glTexSurface);
			ari.re->glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			ari.re->glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
			ari.re->glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
			ari.re->glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
			ari.re->CreateTextureFromBitmap(imtex, true);			// Creates the texture without adding it to re's texture cache.
			ari.re->glBindTexture(GL_TEXTURE_2D, 0);
			return glTexSurface;
		}
	}

	if(!m_glTexGrass && CanHaveFlora())
		return 0;
	GroundTileFilter(*ari.re);

	// Render globe with vertices flattened into the range -1,-1,0 to 1,1,0. This creates the appropriate texture to wrap around
	// a simple globe.
	// Create the vertex array object of the peeled-open flat globe.
	float globeMaxAltMSL, globeMinAltMSL;
	AuGLVAO flatGlobeVAO = ari.mm.FlatGlobeModel(*ari.re, this, globeMinAltMSL, globeMaxAltMSL);
	if(!flatGlobeVAO.VAO())
		return 0;						// Model maker is not ready with our surface model yet.
	//float altRange = globeMaxAltMSL - globeMinAltMSL;			// Altitude range of all land, for altitude factor calculation.
	//float flatGlobeAltNoiseFactor = (AltitudeIncrement()/3)/altRange;			// Altitude deviation due to noise.

	// Create the lookup tables used for the planet texturing based on altitude of terrain.
	GLuint terElevTex[5];
	GLuint texFlatLookup = CreateFarLookupTable(*ari.re, globeMaxAltMSL, globeMinAltMSL, terElevTex);

	// Spherical world texture is twice as wide as it is high.
	int iViewSizeY = iViewSizeX/2;
	//qDebug() << "DaWorldGlobe::CreatePlanetTexture" << Id() << Name() << "size" << iViewSizeX << iViewSizeY;

	// Get current fbo binding. If it is not restored properly, things in the scene blink.
	GLint oldfbo;
	ari.re->glGetIntegerv(GL_FRAMEBUFFER_BINDING, &oldfbo);

	// Setup FBO so that we render the terrain at full screen resolution
	GLuint fbo;					// FBO used to create planet texture
	ari.re->glGenFramebuffers(1, &fbo);
	ari.re->glBindFramebuffer(GL_FRAMEBUFFER_EXT, fbo);

	// Now setup the environment map texture
	GLuint glTexSurface;
	ari.re->glGenTextures(1, &glTexSurface);
	ari.re->glActiveTexture(GL_TEXTURE0);
	ari.re->glBindTexture(GL_TEXTURE_2D, glTexSurface);
	ari.re->glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	ari.re->glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	ari.re->glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	ari.re->glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	ari.re->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, iViewSizeX, iViewSizeY, 0, GL_RGBA, GL_FLOAT, NULL);
	// Attach it to the FBO so we can render to it
	ari.re->glFramebufferTexture2D(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_TEXTURE_2D, glTexSurface, 0);

	GLenum status = ari.re->glCheckFramebufferStatus(GL_FRAMEBUFFER_EXT);
	if(status != GL_FRAMEBUFFER_COMPLETE_EXT)
	{
		qDebug("DaWorldGlobe::CreatePlanetTexture glCheckFramebufferStatusEXT returned %d", status);
		ari.re->glBindTexture(GL_TEXTURE_2D, 0);
		ari.re->glBindFramebuffer(GL_FRAMEBUFFER_EXT, oldfbo);	// Unbind the FBO for now
		return 0;
	}

	ari.re->glViewport(0, 0, iViewSizeX, iViewSizeY);
	ari.re->glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);	// Clear Screen And Depth Buffer

	// Render the vertex array object.
	AuMatrix4x4 projection;
	AuMatrix4x4 model;
	if(true || CanHaveFlora())
	{
		ari.re->GLSL().GlobeFloraShader().Select();
		ari.re->GLSL().GlobeFloraShader().SetProjectionModelView(projection * model);
		ari.re->GLSL().GlobeFloraShader().SetGrassTexture(m_glTexGrass);
		ari.re->GLSL().GlobeFloraShader().SetSnowTexture(s_TexTerPalette[WORLDTEX_SnowModerate]);
		ari.re->GLSL().GlobeFloraShader().SetTerrainLookup(texFlatLookup);
		ari.re->GLSL().GlobeFloraShader().SetTerrainLook(GetTerrainLook(*this, globeMaxAltMSL, globeMinAltMSL, true, true));
		ari.re->GLSL().GlobeFloraShader().SetTerrainPalette(terElevTex);

		flatGlobeVAO.SelectGL();
		flatGlobeVAO.DrawGL();
		flatGlobeVAO.DeselectGL();

		ari.re->GLSL().GlobeFloraShader().Deselect();
	}
	else
	{
		ari.re->GLSL().GlobeShader().Select();
		ari.re->GLSL().GlobeShader().SetProjectionModelView(projection * model);
		ari.re->GLSL().GlobeShader().SetSnowTexture(s_TexTerPalette[WORLDTEX_SnowModerate]);
		ari.re->GLSL().GlobeShader().SetTerrainLookup(texFlatLookup);
		ari.re->GLSL().GlobeShader().SetTerrainLook(GetTerrainLook(*this, globeMaxAltMSL, globeMinAltMSL, true, true));
		ari.re->GLSL().GlobeShader().SetTerrainPalette(terElevTex);

		flatGlobeVAO.SelectGL();
		flatGlobeVAO.DrawGL();
		flatGlobeVAO.DeselectGL();

		ari.re->GLSL().GlobeShader().Deselect();
	}

	// Free the lookup texture.
	QString farLUT = QString("%1FLUT").arg(Id().StringId());
	ari.re->DeleteTexture(Id().GetID(), farLUT);

	// Free the vertex array object.
	//mm.DeleteFlatGlobeModel(Id());

	if(drawCities)
	{
		// Render geo roads, if any.
		float radiansPerFootX = 1.f / SeaLevelRadius();
		float radiansPerFootY = radiansPerFootX;
		ari.re->GLSL().LineShader().Select();
		ari.re->GLSL().LineShader().SetProjectionModelView(projection * model);
		const AuGeologicalFeatures& geof = LockGeologicalFeatures();
		geof.RenderOnSurfaceTexture(*this, *ari.re, radiansPerFootX, radiansPerFootY);
		UnlockGeologicalFeatures();

		// Render buildings and cities, if any.
		DaAtomList subs;
		ListNormalSubatoms(subs);
		for(DaAtomList::const_iterator it = subs.cbegin(); it != subs.cend(); it++)
			(*it)->RenderOnSurfaceTexture(*ari.re, radiansPerFootX, radiansPerFootY);
		ari.re->GLSL().LineShader().Deselect();
	}

	ari.ResetViewport();

	status = ari.re->glCheckFramebufferStatus(GL_FRAMEBUFFER_EXT);
	if(status != GL_FRAMEBUFFER_COMPLETE_EXT)
		qDebug("DaWorldGlobe::CreatePlanetTexture glCheckFramebufferStatusEXT returned %d", status);

	ari.re->glBindTexture(GL_TEXTURE_2D, 0);
	ari.re->glBindFramebuffer(GL_FRAMEBUFFER_EXT, oldfbo);	// Unbind
	ari.re->glDeleteFramebuffers(1, &fbo);

	if(!drawCities && !g_Au.IsSceneSolo())
	{
		// Store the result in a cache file.
		QImage imtex(iViewSizeX, iViewSizeY, QImage::Format_RGB32);
		GrabSurfaceTextureImage(*ari.re, imtex, glTexSurface);

		// Insure the cache folder exists.
		QDir cacheDir(g_Au.CacheGame());
		QString cacheFileName = cacheDir.absoluteFilePath(QString(g_Au.ClassicGroundTextures()
				? "WTF%1X%2L2C" : "WTF%1X%2L2").arg(Id().GetID()).arg(iViewSizeX) + CustomSurfaceCacheSuffix());
		QFile cacheFile(cacheFileName);
		if(g_Au.CreateCacheGame())
		{
			// The cache folder exists.
			if(cacheFile.open(QFile::WriteOnly))
			{
				// Prepare to write to the file.
				QDataStream dsfile(&cacheFile);
				dsfile.setVersion(QDataStream::Qt_4_1);

				// Write a header to the file that includes the date/time the cache file was created.
				const quint8 fileType = WORLD_TEXTURE_FAR_CACHE;
				const quint8 fileVersion = WORLD_TEXTURE_FAR_VER;
				dsfile << fileType;
				dsfile << fileVersion;
				dsfile << g_Au.CurrentUTC();

				// Store path cache into a byte array so it can be compressed.
				QByteArray ba;
				QDataStream ds(&ba, QIODevice::WriteOnly);
				ds.setVersion(QDataStream::Qt_4_1);
				ds << imtex;

				// Compress the byte array.
				QByteArray bcomp = qCompress(ba);

				// Write the compressed byte array to the file.
				dsfile << bcomp;

				// Close the file.
				cacheFile.close();

				//qDebug() << "DaWorldGlobe::CreatePlanetTexture" << Id() << Name() << "cached world texture"
					//<< cacheFileName;
			}
			else
				qWarning() << QString("DaWorldGlobe::CreatePlanetTexture FAILED TO CREATE FILE %1").arg(cacheFileName);
		}
		else
			qWarning() << QString("DaWorldGlobe::CreatePlanetTexture FAILED TO CREATE DIR FOR FILE %1").arg(cacheFileName);
	}
	return glTexSurface;
}

void DaWorldGlobe::CreateFlatGlobeVAOTriangle(QList<AuGlobeTriAltVeg>& tris, const AuGlobeLL& ll0, const AuGlobeLL& ll1,
		const AuGlobeLL& ll2) const
{
	// Calculate triangle vertex altitudes above the center of the globe.
	double terAltMSL0 = TerrainAltitudeMSL(ll0);
	double terAltMSL1 = TerrainAltitudeMSL(ll1);
	double terAltMSL2 = TerrainAltitudeMSL(ll2);

	// Calculate triangle vertex coordinates in the range -1 to 1.
	AuPoint terCoord0 = GetFlatGlobeSurfaceLocation(ll0);
	AuPoint terCoord1 = GetFlatGlobeSurfaceLocation(ll1);
	AuPoint terCoord2 = GetFlatGlobeSurfaceLocation(ll2);

	// Wrap texture properly at the seam.
	float ll0long = ll0.Longitude();
	if(FuzzyEquals((float)ll0.Longitude(), -PIf) && (ll1.Longitude() > 0 || ll2.Longitude() > 0))
	{
		ll0long = PIf;
		terCoord0.x += 2;
	}
	float ll1long = ll1.Longitude();
	if(FuzzyEquals((float)ll1.Longitude(), -PIf) && (ll0.Longitude() > 0 || ll2.Longitude() > 0))
	{
		ll1long = PIf;
		terCoord1.x += 2;
	}
	float ll2long = ll2.Longitude();
	if(FuzzyEquals((float)ll2.Longitude(), -PIf) && (ll0.Longitude() > 0 || ll1.Longitude() > 0))
	{
		ll2long = PIf;
		terCoord2.x += 2;
	}

	// Calculate texture coordinates.
	int texreps = SeaLevelEquatorDivisions() * TERRAIN_TEXTURE_REPS;
	QPointF terTex0;
	terTex0.setX((ll0long)/(PIf*2) * texreps * cosf(ll0.Latitude()));
	terTex0.setY((ll0.Latitude() + PIf/2)/PIf * texreps);
	QPointF terTex1;
	terTex1.setX((ll1long)/(PIf*2) * texreps * cosf(ll1.Latitude()));
	terTex1.setY((ll1.Latitude() + PIf/2)/PIf * texreps);
	QPointF terTex2;
	terTex2.setX((ll2long)/(PIf*2) * texreps * cosf(ll2.Latitude()));
	terTex2.setY((ll2.Latitude() + PIf/2)/PIf * texreps);

	// Calculate vegetation density.
	quint8 veg0;
	if(m_byWater && terAltMSL0 < 0)
		veg0 = 0;	// Don't show aquatic plants on the map.
	else
		veg0 = VegetationAt(ll0, terAltMSL0, 0, false);
	quint8 veg1;
	if(m_byWater && terAltMSL1 < 0)
		veg1 = 0;	// Don't show aquatic plants on the map.
	else
		veg1 = VegetationAt(ll1, terAltMSL1, 0, false);
	quint8 veg2;
	if(m_byWater && terAltMSL2 < 0)
		veg2 = 0;	// Don't show aquatic plants on the map.
	else
		veg2 = VegetationAt(ll2, terAltMSL2, 0, false);

	// Calculate snow due to polar caps and mountain peaks.
	float snow0 = SnowCoverage(terAltMSL0, ll0.Latitude(), 0);
	float snow1 = SnowCoverage(terAltMSL1, ll1.Latitude(), 0);
	float snow2 = SnowCoverage(terAltMSL2, ll2.Latitude(), 0);

	// Construct a globe triangle.
	AuGlobeTriAltVeg tri;
	tri.m_Vert0 = AuGlobeVertAltVeg(terCoord0, terTex0, terAltMSL0, snow0, veg0);
	tri.m_Vert1 = AuGlobeVertAltVeg(terCoord1, terTex1, terAltMSL1, snow1, veg1);
	tri.m_Vert2 = AuGlobeVertAltVeg(terCoord2, terTex2, terAltMSL2, snow2, veg2);

	// Append the globe triangle to the list.
	tris.append(tri);
}

void DaWorldGlobe::GrabSurfaceTextureImage(AuGLEffects& re, QImage& imtex, GLuint glTexture) const
{
	int iViewSizeX = imtex.width();
	int iViewSizeY = imtex.height();
	//qDebug() << "DaWorldGlobe::GrabSurfaceTextureImage" << Id() << Name() << "size" << iViewSizeX << iViewSizeY;

	GLfloat* buffer = (GLfloat*)malloc(iViewSizeX*iViewSizeY*4*sizeof(GLfloat));

	re.glBindTexture(GL_TEXTURE_2D, glTexture);
	re.glGetTexImage(GL_TEXTURE_2D, 0, GL_RGB, GL_FLOAT, buffer);
	for(int w=0; w<iViewSizeX; w++)
	{
		for(int h=0; h<iViewSizeY; h++)
		{
			int i = ((h*iViewSizeX) + w)*3;
			//QRgb value = qRgba((int)(buffer[i]*255), (int)(buffer[i+1]*255), (int)(buffer[i+2]*255), (int)(buffer[i+3]*255));
			QRgb value = qRgba((int)(buffer[i]*255), (int)(buffer[i+1]*255), (int)(buffer[i+2]*255), 255);
			imtex.setPixel(w, iViewSizeY-h-1, value);	// Mirror vertically.
		}
	}
	re.glBindTexture(GL_TEXTURE_2D, 0);	// Unbind

	free(buffer);
}

void DaWorldGlobe::CreateSurfaceMap(AuGLEffects& re)
{
	// Free the previous surface image, if we already made one.
	if(m_Surface && m_Surface != (QImage*)-1)
	{
		delete m_Surface;
		m_Surface = 0;
	}

	QImage fboImage;
	const int londivs = SeaLevelEquatorDivisions();
	int iViewSizeX = londivs*g_Au.DivTexels();	// NOTE: This MUST match the iViewSizeX value passed to CreatePlanetTexture.
	LoadCachedSurfaceImage(fboImage, iViewSizeX);
	if(fboImage.isNull())
	{
		// Create surface texture from created planet texture, if it's ready.
		if(!m_glTexFarSurface)
			return;
		fboImage = QImage(iViewSizeX, iViewSizeX/2, QImage::Format_RGB32);
		GrabSurfaceTextureImage(re, fboImage, m_glTexFarSurface);
	}

	/*
	// Scale image to 1/2 its size to smooth out the crisp pixels.
	fboImage = fboImage.scaled(fboImage.width()/2, fboImage.height()/2, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
	// Scale image back up to have enough resolution for the map.
	fboImage = fboImage.scaled(fboImage.width()*4, fboImage.height()*4, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
	*/
	fboImage = fboImage.scaled(fboImage.width()*2, fboImage.height()*2, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);

	// Paint the terrain using the texture.
	m_Surface = new QImage(fboImage);
	QPainter p(m_Surface);

	{
		// Paint longitude lines at zone divisions.
		p.setPen(QPen(QColor(0,0,0,64), 0.f));
		for(int zone = 0; zone < ResourceZones(); zone++)
		{
			int xpos = (zone * fboImage.width() + ResourceZones() - 1) / ResourceZones();
			p.drawLine(xpos,0, xpos,fboImage.height());
		}

		// Paint important latitude lines.
		// Equator
		int equator = fboImage.height()/2;
		p.drawLine(0,equator, fboImage.width(),equator);
		if(CanHaveAtmosphere())
		{
			// Tropic
			float tropic = TropicalLatitude();
			if(tropic < PIf/2)
			{
				int tropicPixels = tropic/(PIf/2) * fboImage.height()/2;
				int ypos = equator - tropicPixels;
				p.drawLine(0,ypos, fboImage.width(),ypos);
				ypos = equator + tropicPixels;
				p.drawLine(0,ypos, fboImage.width(),ypos);
			}

			// Polar
			float polar = PolarLatitude();
			if(polar < PIf/2)
			{
				int polarPixels = polar/(PIf/2) * fboImage.height()/2;
				int ypos = equator - polarPixels;
				p.drawLine(0,ypos, fboImage.width(),ypos);
				ypos = equator + polarPixels;
				p.drawLine(0,ypos, fboImage.width(),ypos);
			}
		}
	}

	// Paint geo roads, if any.
	const AuGeologicalFeatures& geof = LockGeologicalFeatures();
	geof.PaintOnSurfaceMap(*this, p, fboImage.width(), fboImage.height());
	UnlockGeologicalFeatures();

	// Paint cities and buildings, if any.
	DaAtomList subs;
	ListNormalSubatoms(subs);
	for(DaAtomList::const_iterator it = subs.cbegin(); it != subs.cend(); it++)
		(*it)->PaintOnSurfaceMap(*this, p, fboImage.width(), fboImage.height());

	// Paint claim flag.
	if(ClaimedByEmpire())
	{
		AuGlobeLLF claimLL = ClaimedAtLL();
		p.setPen(QPen(DbIndustry::MapColor(IID_TownSquare), 0.f));
		int x = (int)((claimLL.Longitude() + PIf) * fboImage.width() / (PIf*2.f));
		int y = (int)(((PIf/2.f) - claimLL.Latitude()) * fboImage.height() / PIf);
		p.drawPoint(x,y);
	}
	p.end();
	//m_Surface->save(Id().StringId() + "-surface.png");
}

// Generates terrain parameters for this world.
void DaWorldGlobe::CreateTerrainData(const AuDice& Cdice)
{
	AuDice dice(Cdice);
	m_GlobeLock.lockForWrite();

	// Configure parameters for generating terrain using 2D Perlin noise.
	m_TerrainXOff = (float)dice.Roll(1,100000,-1) + (float)dice.Roll(1,100)/100.f;	// Offset into 2D perlin noise
	m_TerrainYOff = (float)dice.Roll(1,100000,-1) + (float)dice.Roll(1,100)/100.f;	// Offset into 2D perlin noise
	m_TerrainFrequency = (float)dice.Roll(1, m_Radius100km*1000, 10000) / 10000.f;
	if(m_Radius100km < 10)
		m_TerrainFrequency *= (float)m_Radius100km / (float)::Radius100km(4);	// Planetoids are really bumpy.
	else if(m_Radius100km < 30)
		m_TerrainFrequency *= (float)m_Radius100km / (float)::Radius100km(9);	// Moons are somewhat bumpy.
	else
		m_TerrainFrequency *= (float)SeaLevelRadius() / (float)RadiusStandard();
	if(m_TerrainFrequency < ResourceZones())
		m_TerrainFrequency = ResourceZones();

	// Persistence causes jaggier terrain boundaries as it goes up. Persistence also causes the potential magnitude of the Perlin
	// noise function to increase so we must calculate an associated factor to scale the result into a manageable range.
	m_TerrainPersistence = (float)dice.Roll(1, 40, 45)/100.f;

	// Max Perlin noise due to persistence value at 7 octaves. This factor is needed to scale the return result of the Perlin noise
	// function into a range of -1..1.
	m_TerrainPersFactor = 1.f + m_TerrainPersistence + m_TerrainPersistence*m_TerrainPersistence + powf(m_TerrainPersistence,3) +
		powf(m_TerrainPersistence,4) + powf(m_TerrainPersistence,5) + powf(m_TerrainPersistence,6);

	// The terrain generator scales the Perlin noise return value so that 1 is at the tree line (TreeLineMSL). It does this by
	// dividing by the desired range, which is m_TerrainPersFactor. By playing with the persistence factor, we can cause varying
	// amounts of the noise to go above 1, resulting in snow capped peaks that round off nicely. A smaller m_TerrainPersFactor
	// results in more peaks; a larger m_TerrainPersFactor results in smooth rolling terrain.
	//float persAdj = .45f + (float)dice.Roll(1,50)/100.f;	// Adjustment is .46 to .95. About 1 in 20 worlds reported too steep to
															// build on. Some have mountains that stick out of the atmosphere.
	float persAdj = .699f + (float)dice.Roll(1,261)/1000.f;	// Adjustment is .700 to .960, by thousandths.
	m_TerrainPersFactor *= persAdj;

	// Square the water factor to preserve more land surface. It's not a linear dropoff anyway and this is a closer approximation.
	// No land is useless. The divisor >100 here insures that there is still a tiny bit of land on worlds with 100% coverage.
	m_TerrainWaterFactor = (m_byWater/111.111f - .5f) * 2;		// Range -1..1: 0 = 50% coverage, positive = >50%, negative = <50%
	if(m_TerrainWaterFactor < 0)
		m_TerrainWaterFactor = -(m_TerrainWaterFactor*m_TerrainWaterFactor);	// Square the water factor and preserve the sign.
	else
		m_TerrainWaterFactor *= m_TerrainWaterFactor;

	//qDebug() << "DaWorldGlobe::CreateTerrainData" << Id() << Name() << "water" << m_byWater << "wf" << m_TerrainWaterFactor
		//<< "freq" << m_TerrainFrequency << "pers" << m_TerrainPersistence << "persFactor" << m_TerrainPersFactor
		//<< "persAdj" << persAdj << "treeLine" << TreeLineMSL();

	m_GlobeLock.unlock();
}

void DaWorldGlobe::CreateSurfaceTriangles(AuGlobeLLTriList& tris, int eqdivs, float& maxAltMSL, float& minAltMSL) const
{
	//qDebug() << "DaWorldGlobe::CreateSurfaceTriangles" << Id() << Name() << "eqdivs" << eqdivs;
	// Create terrain cells for the globe based on longitude and latitude.
	// Each pole will have a single terrain cell.
	// Equator has 'eqdivs' terrain cells.
	tris.clear();

	// Poles
	AuGlobeLL poleN(0,PI/2);									// North pole
	AuGlobeLL poleS(0,-PI/2);									// South pole

	// Remember highest and lowest terrain altitudes.
	maxAltMSL = TerrainAltitudeMSL(poleN);
	minAltMSL = maxAltMSL;
	float alt = TerrainAltitudeMSL(poleS);
	if(alt > maxAltMSL)
		maxAltMSL = alt;
	else if(alt < minAltMSL)
		minAltMSL = alt;

	// North and south hemisphere except poles and equator.
	int latdivshemi = eqdivs/4;									// Latitude divisions per hemisphere.
	double latDivAng = (PI/2) / latdivshemi;					// Radian angle per latitude division
	QList<AuGlobeLL> lastRowN, lastRowS;						// Previous rows of north and south globe locations.
	for(int latinc=1; latinc<latdivshemi; latinc++)
	{
		// We can do both hemispheres at once.
		double latitude = PI/2 - latDivAng * latinc;			// Range is PI/2 to 0.
		Q_ASSERT(latitude < PI/2);
		Q_ASSERT(latitude > 0);
		int londivs = (int)ceilf(cos(latitude) * eqdivs);
		if(londivs < 3)
			londivs = 3;										// Need at least 3 to draw triangles.
		double lonDivAng = (PI*2) / londivs;					// Radian angle per longitude division
		QList<AuGlobeLL> rowN, rowS;							// Current rows of north and south globe locations.
		AuGlobeLL lastN, lastS;
		int lastRowIdx=0;
		//qDebug() << "latinc" << latinc << "latdivshemi" << latdivshemi << "londivs" << londivs;
		for(int loninc=0; loninc<=londivs; loninc++)
		{
			double longitude;
			if(loninc == londivs)
				longitude = -PI;								// For tight closure we don't calculate that last longitude.
			else
				longitude = lonDivAng * loninc - PI;			// Range is -PI to PI.
			Q_ASSERT(longitude >= -PI);
			Q_ASSERT(longitude <= PI);
			//qDebug() << "loninc" << loninc;
			AuGlobeLL llN(longitude, latitude);					// North hemisphere
			AuGlobeLL llS(longitude, -latitude);				// South hemisphere

			// Remember highest and lowest terrain altitudes.
			alt = TerrainAltitudeMSL(llN);
			if(alt > maxAltMSL)
				maxAltMSL = alt;
			else if(alt < minAltMSL)
				minAltMSL = alt;
			alt = TerrainAltitudeMSL(llS);
			if(alt > maxAltMSL)
				maxAltMSL = alt;
			else if(alt < minAltMSL)
				minAltMSL = alt;

			if(loninc)
			{
				// Not the first location at this latitude so we can draw a triangle.
				if(latinc == 1)
				{
					// Tessellate the first row to the poles.
					tris.append(AuGlobeLLTri(poleN, llN, lastN));
					tris.append(AuGlobeLLTri(poleS, lastS, llS));
				}
				else
				{
					// Tessellate subsequent row to the previous row.
					tris.append(AuGlobeLLTri(lastRowN[lastRowIdx], llN, lastN));
					tris.append(AuGlobeLLTri(lastRowS[lastRowIdx], lastS, llS));

					if(longitude >= lastRowN[lastRowIdx].Longitude() || loninc == londivs)
					{
						// We caught up to the vertex on the last row. Draw a triangle to that vertex to close the triangles up to
						// there and bump the previous row index.
						int nextLastRowIdx = lastRowIdx+1;
						if(nextLastRowIdx >= lastRowN.count())
							nextLastRowIdx = 0;					// Wrap to beginning of last row.
						tris.append(AuGlobeLLTri(lastRowN[lastRowIdx], lastRowN[nextLastRowIdx], llN));
						tris.append(AuGlobeLLTri(lastRowS[nextLastRowIdx], lastRowS[lastRowIdx], llS));
						lastRowIdx = nextLastRowIdx;
					}
				}
			}
			lastN = llN;
			lastS = llS;
			rowN.append(llN);
			rowS.append(llS);
		}
		lastRowN = rowN;
		lastRowS = rowS;
	}

	// Equator
	int londivs = eqdivs;
	double lonDivAng = (PI*2) / londivs;						// Radian angle per longitude division
	AuGlobeLL lastE;
	int lastRowIdx=0;
	for(int loninc=0; loninc<=londivs; loninc++)
	{
		double longitude;
		if(loninc == londivs)
			longitude = -PI;									// For tight closure we don't calculate that last longitude.
		else
			longitude = lonDivAng * loninc - PI;				// Range is -PI to PI.
		Q_ASSERT(longitude >= -PI);
		Q_ASSERT(longitude <= PI);
		AuGlobeLL llE(longitude, 0);							// Equator

		// Remember highest and lowest terrain altitudes.
		alt = TerrainAltitudeMSL(llE);
		if(alt > maxAltMSL)
			maxAltMSL = alt;
		else if(alt < minAltMSL)
			minAltMSL = alt;

		if(loninc)
		{
			// Not the first location at the equator so we can draw a triangle.
			// Tessellate equator row to the previous row.
			tris.append(AuGlobeLLTri(lastRowN[lastRowIdx], llE, lastE));
			tris.append(AuGlobeLLTri(lastRowS[lastRowIdx], lastE, llE));

			if(longitude >= lastRowN[lastRowIdx].Longitude() || loninc == londivs)
			{
				// We caught up to the vertex on the last row. Draw a triangle to that vertex to close the triangles up to
				// there and bump the previous row index.
				int nextLastRowIdx = lastRowIdx+1;
				if(nextLastRowIdx >= lastRowN.count())
					nextLastRowIdx = 0;					// Wrap to beginning of last row.
				tris.append(AuGlobeLLTri(lastRowN[lastRowIdx], lastRowN[nextLastRowIdx], llE));
				tris.append(AuGlobeLLTri(lastRowS[nextLastRowIdx], lastRowS[lastRowIdx], llE));
				lastRowIdx = nextLastRowIdx;
			}
		}
		lastE = llE;
	}

	//qDebug() << "DaWorldGlobe::CreateSurfaceTriangles" << Id() << Name() << "maxAlt" << maxAltMSL << "minAltMSL" << minAltMSL
		//<< "tris" << tris.count();
}

void DaWorldGlobe::CreateAtSurfaceTriangles(QList<AuGlobeTerrainTriCen>& tricens) const
{
	// Each triangle in this tessellation becomes a region for higher tessellation on a per triangle basis.
	AuGlobeLLTriList tris;
	float maxAltMSL, minAltMSL;
	CreateSurfaceTrianglesFlat(tris, SeaLevelEquatorDivisions(), maxAltMSL, minAltMSL);

	// Build result with precalculated center points at globe sea-level radius.
	double radius = SeaLevelRadius();
	for(AuGlobeLLTriList::const_iterator gti = tris.cbegin(); gti != tris.cend(); gti++)
	{
		AuGlobeTerrainTriCen tricen(*gti, radius);
		tricens.append(tricen);
	}
}

void DaWorldGlobe::CreateSurfaceTrianglesFlat(AuGlobeLLTriList& tris, int eqdivs, float& maxAltMSL, float& minAltMSL) const
{
	//qDebug() << "DaWorldGlobe::CreateSurfaceTrianglesFlat" << Id() << Name() << "eqdivs" << eqdivs;
	// Create terrain cells for the globe based on longitude and latitude.
	// Each pole will have a single terrain cell.
	// Equator has 'eqdivs' terrain cells.
	tris.clear();

	// Poles
	AuGlobeLL poleN(0,PI/2);									// North pole
	AuGlobeLL poleS(0,-PI/2);									// South pole

	// Remember highest and lowest terrain altitudes.
	maxAltMSL = TerrainAltitudeMSL(poleN);
	minAltMSL = maxAltMSL;
	float alt = TerrainAltitudeMSL(poleS);
	if(alt > maxAltMSL)
		maxAltMSL = alt;
	else if(alt < minAltMSL)
		minAltMSL = alt;

	// North and south hemisphere with poles, except equator.
	int latdivshemi = eqdivs/4;									// Latitude divisions per hemisphere.
	double latDivAng = (PI/2) / latdivshemi;					// Radian angle per latitude division
	QList<AuGlobeLL> lastRowN, lastRowS;						// Previous rows of north and south globe locations.
	for(int latinc=0; latinc<latdivshemi; latinc++)
	{
		// We can do both hemispheres at once.
		double latitude = PI/2 - latDivAng * latinc;			// Range is PI/2 to 0.
		Q_ASSERT(latitude <= PI/2);
		Q_ASSERT(latitude > 0);
		int londivs = (int)ceilf(cos(latitude) * eqdivs);
		if(londivs == 0)
			londivs = 3;
		else if(londivs < 4)
			londivs = 4;										// Need at least 3 to draw triangles.
		double lonDivAng = (PI*2) / londivs;					// Radian angle per longitude division
		QList<AuGlobeLL> rowN, rowS;							// Current rows of north and south globe locations.
		AuGlobeLL lastN, lastS;
		int lastRowIdx=0;
		//qDebug() << "latinc" << latinc << "latdivshemi" << latdivshemi << "londivs" << londivs;
		for(int loninc=0; loninc<=londivs; loninc++)
		{
			double longitude;
			if(loninc == londivs)
				longitude = -PI;								// For tight closure we don't calculate that last longitude.
			else
				longitude = lonDivAng * loninc - PI;			// Range is -PI to PI.
			Q_ASSERT(longitude >= -PI);
			Q_ASSERT(longitude <= PI);
			//qDebug() << "loninc" << loninc;
			AuGlobeLL llN(longitude, latitude);					// North hemisphere
			AuGlobeLL llS(longitude, -latitude);				// South hemisphere

			// Remember highest and lowest terrain altitudes.
			alt = TerrainAltitudeMSL(llN);
			if(alt > maxAltMSL)
				maxAltMSL = alt;
			else if(alt < minAltMSL)
				minAltMSL = alt;
			alt = TerrainAltitudeMSL(llS);
			if(alt > maxAltMSL)
				maxAltMSL = alt;
			else if(alt < minAltMSL)
				minAltMSL = alt;

			if(loninc)
			{
				// Not the first location at this latitude so we can draw a triangle.
				if(latinc)
				{
					// First row (0) is not tessellated; we just gather information.
					// Tessellate subsequent row to the previous row.
					tris.append(AuGlobeLLTri(lastRowN[lastRowIdx], llN, lastN));
					tris.append(AuGlobeLLTri(lastRowS[lastRowIdx], lastS, llS));

					if(longitude >= lastRowN[lastRowIdx].Longitude() || loninc == londivs)
					{
						// We caught up to the vertex on the last row. Draw a triangle to that vertex to close the triangles up to
						// there and bump the previous row index.
						int nextLastRowIdx = lastRowIdx+1;
						if(nextLastRowIdx >= lastRowN.count())
							nextLastRowIdx = 0;					// Wrap to beginning of last row.
						tris.append(AuGlobeLLTri(lastRowN[lastRowIdx], lastRowN[nextLastRowIdx], llN));
						tris.append(AuGlobeLLTri(lastRowS[nextLastRowIdx], lastRowS[lastRowIdx], llS));
						lastRowIdx = nextLastRowIdx;
					}
				}
			}
			lastN = llN;
			lastS = llS;
			rowN.append(llN);
			rowS.append(llS);
		}
		lastRowN = rowN;
		lastRowS = rowS;
	}

	// Equator
	int londivs = eqdivs;
	double lonDivAng = (PI*2) / londivs;						// Radian angle per longitude division
	AuGlobeLL lastE;
	int lastRowIdx=0;
	for(int loninc=0; loninc<=londivs; loninc++)
	{
		double longitude;
		if(loninc == londivs)
			longitude = -PI;									// For tight closure we don't calculate that last longitude.
		else
			longitude = lonDivAng * loninc - PI;				// Range is -PI to PI.
		Q_ASSERT(longitude >= -PI);
		Q_ASSERT(longitude <= PI);
		AuGlobeLL llE(longitude, 0);							// Equator

		// Remember highest and lowest terrain altitudes.
		alt = TerrainAltitudeMSL(llE);
		if(alt > maxAltMSL)
			maxAltMSL = alt;
		else if(alt < minAltMSL)
			minAltMSL = alt;

		if(loninc)
		{
			// Not the first location at the equator so we can draw a triangle.
			// Tessellate equator row to the previous row.
			tris.append(AuGlobeLLTri(lastRowN[lastRowIdx], llE, lastE));
			tris.append(AuGlobeLLTri(lastRowS[lastRowIdx], lastE, llE));

			if(longitude >= lastRowN[lastRowIdx].Longitude() || loninc == londivs)
			{
				// We caught up to the vertex on the last row. Draw a triangle to that vertex to close the triangles up to
				// there and bump the previous row index.
				int nextLastRowIdx = lastRowIdx+1;
				if(nextLastRowIdx >= lastRowN.count())
					nextLastRowIdx = 0;					// Wrap to beginning of last row.
				tris.append(AuGlobeLLTri(lastRowN[lastRowIdx], lastRowN[nextLastRowIdx], llE));
				tris.append(AuGlobeLLTri(lastRowS[nextLastRowIdx], lastRowS[lastRowIdx], llE));
				lastRowIdx = nextLastRowIdx;
			}
		}
		lastE = llE;
	}

	//qDebug() << "DaWorldGlobe::CreateSurfaceTrianglesFlat" << Id() << Name() << "maxAlt" << maxAltMSL << "minAltMSL" << minAltMSL
		//<< "tris" << tris.count();
}

// This is an approximation of the period based roughly on Keppler's formula:
//	t^2 = r^3 where t is time and r is radius.
// The return result is in earth years.
double DaWorldGlobe::Period() const
{
	if(IsInAsteroidBelt())
	{
		return DaWorldSphere::Period() / 500;
	}
	else if(IsSatellite())
	{
		double r = OrbitRadiusAu() / StandardMoonOrbitRadiusAu();	// ratio of orbit radius to lunar standard
		double r3 = r * r * r;										// r^3
		double lunarMonth = sqrt(r3);								// standard lunar orbit results in period of 1 month
		return lunarMonth / 12.0;									// Return the result in years.
	}
	else
		return DaWorldSphere::Period();
}

QColor DaWorldGlobe::ChartColor() const
{
	return ChartColor(OrbitZone(), m_byWater);
}

// Static version of ChartColor
QColor DaWorldGlobe::ChartColor(ORBITZONE eZone, unsigned char byWater)
{
	int r,g,b;
	switch (eZone)
	{
	case OZONE_Inferno:
		r = 128 + byWater * 127/100;	// Lava level determines the amount of red.
		g = 0;
		b = 0;
		break;
	case OZONE_Inner:
		r = 192;
		g = 64;
		b = byWater * 255/100;	// Water level determines the amount of blue.
		break;
	case OZONE_Habitable:
		r = 64;
		g = 192;
		b = byWater * 255/100;	// Water level determines the amount of blue.
		break;
	default:
	case OZONE_Outer:
		r = 128;
		g = 64;
		b = byWater * 255/100;	// Water level determines the amount of blue.
		break;
	case OZONE_Frigid:
		r = 192;
		g = 128 + byWater * 128/100;
		b = byWater * 255/100;	// Water level determines the amount of blue.
		break;
	case OZONE_Penumbral:
		r = 96;
		g = 72 + byWater * 64/100;
		b = 160;
		break;
	}
	if(r < 0)
		r = 0;
	if(r > 255)
		r = 255;
	if(g < 0)
		g = 0;
	if(g > 255)
		g = 255;
	if(b < 0)
		b = 0;
	if(b > 255)
		b = 255;
	return QColor(r,g,b);
}

QColor DaWorldGlobe::AtmosphereColor() const
{
	// NOTE: This color value should be seeded using GenSeed. However, doing so requires some changes to AuSensorBlip. This works
	// for now since the only consequence is that the atmo color might change if the system is regenerated. D.H.H. Tue Dec 18, 2012.
	m_GlobeLock.lockForRead();
	if(!m_AtmColor.isValid())
	{
		m_GlobeLock.unlock();

		m_GlobeLock.lockForWrite();
		m_AtmColor = AtmosphereColorStatic(m_AtmType, m_byAtmDensity, Id().GetID());
	}
	QColor v(m_AtmColor);
	m_GlobeLock.unlock();
	return v;
}

void DaWorldGlobe::CreateDeviceObjects(AuAtomRenderInfo& ari)
{
	AuCpuDetailScope cpuGlobeCreate(AuPerfTimers::CD_GlobeCreate);
	if(!(g_Au.m_DebugSwitches & 0x00000800))
	{
		if(!s_TexNoise)
			s_TexNoise = ari.re->CreateTextureFromBitmap(STATIC_TEXTURE_ID, "TerNoise", ":data/TerNoise.png");

		// NOTE: 1 minus the alpha in this texture is treated as glow, for lava. e.g. Alpha .5 glows at .5. Alpha 1 does not glow.
		if(!s_TexTerPalette[0])
		{
			const char* tileFile[WORLDTEX_Count] = { "ConstructionZone.png", "ConcreteHeavy.png", "Tarmac.png", "DirtSmooth.png",
				"CobblestoneLight.png", "DirtCrackedSmooth.png", "RockTan.png", "SnowModerate.png", "IceModerate.png",
						"ConcreteDarkModerate.png",
				"DirtCoarse.png", "DirtGray.png", "DirtHeavy.png", "DirtModerate.png", "Pebbles.png", "RockBrown.png",
						"RockBrownModerate.png",
				"RockGrayCoarse.png", "RockGrayHeavy.png", "RockGrayModerate.png", "RockGraySmooth.png", "RockRedHeavy.png",
						"RockRedModerate.png",
				"RockRedSmooth.png", "SandSmooth.png", "Magma.png", "SeaWater.png", "SupercooledLiquidMedium.png" };
			for(int wt=0; wt<WORLDTEX_Count; wt++)
			{
				s_TexTerPalette[wt] = CreateTerrainTexture(*ari.re, (WORLDTEX_TYPE)wt, g_Au.GroundTextureSize());
				GroundTileAnisotropy(*ari.re, s_TexTerPalette[wt]);
				GroundTileMean(wt, QString(":data/") + tileFile[wt]);
			}
			for(int gt=WORLDTEX_Count; gt<GT_End; gt++)
			{
				QString file = QString(":data/") + s_GroundTileFile[gt - WORLDTEX_Count];
				QImage tile(file);
				if(!tile.isNull())
				{
					QImage sized = tile.scaled(g_Au.GroundTextureSize(), g_Au.GroundTextureSize(), Qt::IgnoreAspectRatio,
							Qt::SmoothTransformation);
					s_TexGround[gt - WORLDTEX_Count] = ari.re->CreateTextureFromBitmap(STATIC_TEXTURE_ID,
							QString("WTG%1.%2").arg(gt).arg(g_Au.GroundTextureSize()), sized, GL_LINEAR, GL_LINEAR, true);
					GroundTileAnisotropy(*ari.re, s_TexGround[gt - WORLDTEX_Count]);
					GroundTileMean(gt, file);
				}
			}
		}

		// Create textures used for developments and rocks.
		if(!s_TexRock)
			s_TexRock = ari.re->CreateTextureFromBitmap(STATIC_TEXTURE_ID, "Rock", ":data/txRock.png");

		// Create sea surface textures.
		if(!s_texSea[OZONE_Inferno])
			s_texSea[OZONE_Inferno] = ari.re->CreateTextureFromBitmap(STATIC_TEXTURE_ID, "SeaInferno", ":data/SeaMagma.png", GL_LINEAR,
					GL_LINEAR, true);
		if(!s_texSea[OZONE_Inner])
			s_texSea[OZONE_Inner] = ari.re->CreateTextureFromBitmap(STATIC_TEXTURE_ID, "SeaWater", ":data/SeaWater.png", GL_LINEAR,
					GL_LINEAR, true);
		if(!s_texSea[OZONE_Habitable])
			s_texSea[OZONE_Habitable] = ari.re->CreateTextureFromBitmap(STATIC_TEXTURE_ID, "SeaWater", ":data/SeaWater.png", GL_LINEAR,
					GL_LINEAR, true);
		if(!s_texSea[OZONE_Outer])
			s_texSea[OZONE_Outer] = ari.re->CreateTextureFromBitmap(STATIC_TEXTURE_ID, "SeaWater", ":data/SeaWater.png", GL_LINEAR,
					GL_LINEAR, true);
		if(!s_texSea[OZONE_Frigid])
			s_texSea[OZONE_Frigid] = ari.re->CreateTextureFromBitmap(STATIC_TEXTURE_ID, "SeaFrigid", ":data/SeaFrigid.png", GL_LINEAR,
					GL_LINEAR, true);
		s_texSea[OZONE_Penumbral] = s_texSea[OZONE_Frigid];

		// Create sea surface bump maps.
		if(g_Au.BumpMapSeas())
		{
			if(!s_texSeaN[OZONE_Inferno])
				s_texSeaN[OZONE_Inferno] = ari.re->CreateTextureFromBitmap(STATIC_TEXTURE_ID, "NLava", ":data/N_Lava.png",
						GL_LINEAR, GL_LINEAR, true);
			if(!s_texSeaN[OZONE_Inner])
				s_texSeaN[OZONE_Inner] = ari.re->CreateTextureFromBitmap(STATIC_TEXTURE_ID, "NWater", ":data/N_Water.png",
						GL_LINEAR, GL_LINEAR, true);
			if(!s_texSeaN[OZONE_Habitable])
				s_texSeaN[OZONE_Habitable] = ari.re->CreateTextureFromBitmap(STATIC_TEXTURE_ID, "NWater", ":data/N_Water.png",
						GL_LINEAR, GL_LINEAR, true);
			if(!s_texSeaN[OZONE_Outer])
				s_texSeaN[OZONE_Outer] = ari.re->CreateTextureFromBitmap(STATIC_TEXTURE_ID, "NIce", ":data/N_Ice.png",
						GL_LINEAR, GL_LINEAR, true);
			if(!s_texSeaN[OZONE_Frigid])
				s_texSeaN[OZONE_Frigid] = ari.re->CreateTextureFromBitmap(STATIC_TEXTURE_ID, "NIce", ":data/N_Ice.png",
						GL_LINEAR, GL_LINEAR, true);
			s_texSeaN[OZONE_Penumbral] = s_texSeaN[OZONE_Frigid];
		}

		// Grass texture is only needed if this world has grass growing wild in the environment.
		// It is also used for the lawns of homes.
		if(!m_glTexGrass && (CanHaveFlora() || BdHere()))
			CreateGrassTexture(*ari.re, ari.mm);

		if(IsAsteroidBeltPrimary() && m_PlanetoidModels.empty())
		{
			// Only the primary Planetoid in a belt makes rocks.
			// Get the models we will be using.
			quint16 rockRad = 9;	// This could create rocks larger than me but the belt looks better when they are bigger.
			double rockRad4 = ::Radius100km(rockRad);	// Largest
			rockRad--;
			double rockRad3 = ::Radius100km(rockRad);
			rockRad--;
			double rockRad2 = ::Radius100km(rockRad);
			rockRad--;
			double rockRad1 = ::Radius100km(rockRad);	// Smallest
			rockRad--;
			Au3dsGLSLModelInstance* am[4][4];					// [model][size]
			am[0][0] = dynamic_cast<Au3dsGLSLModelInstance*>(ari.Models().LoadModelNow(":data/Asteroid1.3ds", false, rockRad1));
			am[0][0]->GLModel(*ari.re);				// Create the GL display list.
			am[0][1] = dynamic_cast<Au3dsGLSLModelInstance*>(ari.Models().LoadModelNow(":data/Asteroid1.3ds", false, rockRad2));
			am[0][1]->GLModel(*ari.re);				// Create the GL display list.
			am[0][2] = dynamic_cast<Au3dsGLSLModelInstance*>(ari.Models().LoadModelNow(":data/Asteroid1.3ds", false, rockRad3));
			am[0][2]->GLModel(*ari.re);				// Create the GL display list.
			am[0][3] = dynamic_cast<Au3dsGLSLModelInstance*>(ari.Models().LoadModelNow(":data/Asteroid1.3ds", false, rockRad4));
			am[0][3]->GLModel(*ari.re);				// Create the GL display list.
			am[1][0] = dynamic_cast<Au3dsGLSLModelInstance*>(ari.Models().LoadModelNow(":data/Asteroid2.3ds", false, rockRad1));
			am[1][0]->GLModel(*ari.re);				// Create the GL display list.
			am[1][1] = dynamic_cast<Au3dsGLSLModelInstance*>(ari.Models().LoadModelNow(":data/Asteroid2.3ds", false, rockRad2));
			am[1][1]->GLModel(*ari.re);				// Create the GL display list.
			am[1][2] = dynamic_cast<Au3dsGLSLModelInstance*>(ari.Models().LoadModelNow(":data/Asteroid2.3ds", false, rockRad3));
			am[1][2]->GLModel(*ari.re);				// Create the GL display list.
			am[1][3] = dynamic_cast<Au3dsGLSLModelInstance*>(ari.Models().LoadModelNow(":data/Asteroid2.3ds", false, rockRad4));
			am[1][3]->GLModel(*ari.re);				// Create the GL display list.
			am[2][0] = dynamic_cast<Au3dsGLSLModelInstance*>(ari.Models().LoadModelNow(":data/Asteroid3.3ds", false, rockRad1));
			am[2][0]->GLModel(*ari.re);				// Create the GL display list.
			am[2][1] = dynamic_cast<Au3dsGLSLModelInstance*>(ari.Models().LoadModelNow(":data/Asteroid3.3ds", false, rockRad2));
			am[2][1]->GLModel(*ari.re);				// Create the GL display list.
			am[2][2] = dynamic_cast<Au3dsGLSLModelInstance*>(ari.Models().LoadModelNow(":data/Asteroid3.3ds", false, rockRad3));
			am[2][2]->GLModel(*ari.re);				// Create the GL display list.
			am[2][3] = dynamic_cast<Au3dsGLSLModelInstance*>(ari.Models().LoadModelNow(":data/Asteroid3.3ds", false, rockRad4));
			am[2][3]->GLModel(*ari.re);				// Create the GL display list.
			am[3][0] = dynamic_cast<Au3dsGLSLModelInstance*>(ari.Models().LoadModelNow(":data/Asteroid4.3ds", false, rockRad1));
			am[3][0]->GLModel(*ari.re);				// Create the GL display list.
			am[3][1] = dynamic_cast<Au3dsGLSLModelInstance*>(ari.Models().LoadModelNow(":data/Asteroid4.3ds", false, rockRad2));
			am[3][1]->GLModel(*ari.re);				// Create the GL display list.
			am[3][2] = dynamic_cast<Au3dsGLSLModelInstance*>(ari.Models().LoadModelNow(":data/Asteroid4.3ds", false, rockRad3));
			am[3][2]->GLModel(*ari.re);				// Create the GL display list.
			am[3][3] = dynamic_cast<Au3dsGLSLModelInstance*>(ari.Models().LoadModelNow(":data/Asteroid4.3ds", false, rockRad4));
			am[3][3]->GLModel(*ari.re);				// Create the GL display list.

			// Generate some Planetoid locations around my parent sun.
			AuPoint vme(Location());	// Vector to me from my parent sun.
			AuDice dice(GenSeed());
			double c = vme.Length() * 2 * PI;			// Circumference.
			int incs = (int)(c / (FeetPerMoonOrbit()/2));	// Number of increment locations for Planetoids around the sun.
			int planetoids = 2500;
			if(planetoids > incs*3/4)
				planetoids = incs*3/4;

			double angToMe = AngleToPlanet();
			QSet<int> used;
			for(int a=0; a<planetoids; a++)
			{
				int inc;
				do
				{
					inc = dice.Roll(1,incs);
				}
				while(used.contains(inc));
				used.insert(inc);
				double ang = PI*2 / incs * inc - angToMe;	// I will add my AngleToPlanet when rendering so they move with me.
				AuPoint vrock = vme.RotateZ(ang);

				double inout = dice.RandomGaussianDistribution(0, FeetPerOrbit()/4);
				vrock.Unit(vrock.Length() + inout);
				double updownrange = (FeetPerOrbit()/2 - fabs(inout)) / 2;
				double updown;
				if(updownrange > 0)
				{
					updown = dice.RandomGaussianDistribution(0, updownrange/4);
					vrock += AuPoint(0,0,updown);
				}
				else
					updown = 0;

				int rock = dice.Roll(1,4,-1);	// Which rock model (0-3)
				int size = dice.Roll(1,10);
				if(size <= 4)			// 4:10 are the smallest
					size = 3;
				else if(size <= 7)		// 3:10 are small size
					size = 2;
				else if(size <= 9)		// 2:10 are my size
					size = 1;
				else
					size = 0;			// 1:10 are larger than me

				//qDebug() << "planetoid" << a << (ang * RAD2DEG) << "deg" << vme.Length() << "orbitRad" << vrock.Length()
					//<< "rockOrbitRad" << inout << "inout" << updown << "updown" << rock << "rock";
				m_PlanetoidModels.insert(vrock, am[rock][size]);
				m_PlanetoidsSorted.insert(am[rock][size]->Texture(), m_PlanetoidModels.find(vrock));
			}
		}

		if(!m_glTexFarSurface)
		{
			// Create the planet surface texture. This texture is rendered on the far globe model and it is used as the surface
			// image by CreateSurfaceMap.
			int iViewSizeX = SeaLevelEquatorDivisions()*g_Au.DivTexels();	// NOTE: This MUST match the calc in CreateSurfaceMap.
			m_glTexFarSurface = CreatePlanetTexture(ari, iViewSizeX, false);
		}

		if(m_ViewerNear)
			UpdateNearSurfaceTexture(ari);
	}

	DaWorldSphere::CreateDeviceObjects(ari);
}

void DaWorldGlobe::DeleteDeviceObjects(AuAtomRenderInfo& ari)
{
	//qDebug("DaWorldGlobe::DeleteDeviceObjects - %d glModel %d", Id().GetID());
	DaWorldSphere::DeleteDeviceObjects(ari);

	if(m_Atmosphere.VAO())
		m_Atmosphere.DeleteGL();
	OrbitCapRelease(*ari.re, m_AtmCap);

	if(m_ClaimPoleVAO.VAO())
		m_ClaimPoleVAO.DeleteGL();

	if(m_NearGlobe.VAO())
	{
		ari.mm.DeleteNearGlobeModel(Id());
		m_NearGlobe = AuGLVAO();
	}
	OrbitCapRelease(*ari.re, m_NearCap);
	m_NearCapDrew = false;

	ari.mm.DeleteFlatGlobeModel(Id());

	if(m_RockVAOs)
	{
		// We must delete the individually allocated vao objects in this array.
		int maxRocks = DpRock::RockTypes();
		AuGLVAO** pvao = m_RockVAOs;
		for(int rock=0; rock<maxRocks; rock++, pvao++)
			if(*pvao)
				(*pvao)->DeleteGL();
	}

	if(m_AtGlobe.m_Low.VAO())
	{
		ari.mm.DeleteGlobeModel(Id());

		m_AtGlobe.m_Low = AuGLVAO();
		AuTerrainShadowSerial()++;
		{ m_AtGlobe.m_TriVAOs.clear(); AuTerrainShadowSerial()++; }
	}

	if(m_SeaGlobe.VAO())
		m_SeaGlobe.DeleteGL();

	if(m_UnderseaGlobe.VAO())
		m_UnderseaGlobe.DeleteGL();

	// Deletes all flora textures and textures that depend upon them.
	DeleteFloraDeviceObjects(*ari.re, ari.mm);
	if(m_PlantJobs)
		m_PlantJobs->m_GrassWanted = false;

	// Textures associated with my id were freed by the base class. I just need to forget about them.
	VolCloudsRelease(*ari.re);
	m_glTexWx = 0;
}

void DaWorldGlobe::DeleteFloraDeviceObjects(AuGLEffects& re, AuGLModelMaker& mm)
{
	if(m_PlantJobs)
	{
		AuCpuDetailScope plantSync(AuPerfTimers::CD_PlantSync);
		m_PlantJobs->WaitAll();
		m_PlantJobs->DropTextures(re, true);
	}
	if(m_FloraVAOsHigh)
	{
		// We must delete the individually allocated vao objects in this array.
		int maxFlora = PLANT_VAOS * AuFloraDNA::Zones * (1 + ZONE_TREES + ZONE_SHRUBS) * ResourceZones();
		AuGLVAO** pvao = m_FloraVAOsHigh;
		for(int flora=0; flora<maxFlora; flora++, pvao++)
			if(*pvao)
				(*pvao)->DeleteGL();
	}
	if(m_FloraVAOsFar)
	{
		int maxFlora = PLANT_VAOS * AuFloraDNA::Zones * (1 + ZONE_TREES + ZONE_SHRUBS) * ResourceZones();
		AuGLVAO** pvao = m_FloraVAOsFar;
		for(int flora=0; flora<maxFlora; flora++, pvao++)
			if(*pvao)
				(*pvao)->DeleteGL();
	}

	// Kill any processes making plants, if any.
	mm.DeleteFloraModel(Id());

	mm.DeleteFloraImages(Id());

	for(int rz=0; rz<ResourceZones(); rz++)
	{
		if(m_pFlora)
			m_pFlora[rz].DeleteDeviceObjects(re);
		QString stid = QString("F%1Z%2C%3").arg(GenSeed()).arg(rz).arg(m_tmFloraChange.MSecsSinceEpoch());
		re.DeleteTexture(Id().GetID(), stid);
	}

	if(m_glTexNearSurface)
	{
		re.glDeleteTextures(1, &m_glTexNearSurface);
		m_glTexNearSurface = 0;
		m_glTexNearValid = false;
	}

	if(m_glTexFarSurface)
	{
		re.glDeleteTextures(1, &m_glTexFarSurface);
		m_glTexFarSurface = 0;
	}

	QString texName = QString("%1GHigh").arg(Id().StringId());
	re.DeleteTexture(Id().GetID(), texName);
	m_glTexGrass = 0;
}

void DaWorldGlobe::ReleaseIdleDetail(AuAtomRenderInfo& ari, const DaPerson* sceneAtom)
{
	if(sceneAtom && this == sceneAtom->FindParentPlanetInEnv())
	{
		m_DetailUsed.restart();
		m_DetailReleased = false;
	}
	if(AuWorldMemory::TallyFrame())
	{
		int plantMeshes = 0;
		int maxFlora = PLANT_VAOS * AuFloraDNA::Zones * (1 + ZONE_TREES + ZONE_SHRUBS) * ResourceZones();
		for(int f=0; f<maxFlora; f++)
		{
			if(m_FloraVAOsHigh && m_FloraVAOsHigh[f] && m_FloraVAOsHigh[f]->VAO())
				plantMeshes++;
			if(m_FloraVAOsFar && m_FloraVAOsFar[f] && m_FloraVAOsFar[f]->VAO())
				plantMeshes++;
		}
		AuWorldMemory::TallyGlobe((int)m_AtGlobe.m_TriVAOs.size(), m_AtGlobe.m_TriWait.size(), m_AtGlobe.m_Low.VAO() != 0,
				m_NearGlobe.VAO() != 0, m_glTexNearSurface != 0, plantMeshes);
	}

	int secs = AuWorldMemory::ReleaseSeconds();
	if(secs <= 0 || m_DetailReleased || !m_DetailUsed.isValid())
		return;
	qint64 waitMs = AuWorldMemory::OverBudget() ? MIN(secs, 5)*1000LL : secs*1000LL;
	if((qint64)m_DetailUsed.elapsed() < waitMs || !AuWorldMemory::TakeReleaseSlot())
		return;
	m_DetailReleased = true;

	GLuint keepFar = m_glTexFarSurface;
	m_glTexFarSurface = 0;
	DeleteFloraDeviceObjects(*ari.re, ari.mm);
	m_glTexFarSurface = keepFar;
	if(m_PlantJobs)
		m_PlantJobs->m_GrassWanted = false;

	if(m_AtGlobe.m_Low.VAO() || !m_AtGlobe.m_TriVAOs.empty() || !m_AtGlobe.m_TriWait.isEmpty())
	{
		ari.mm.DeleteGlobeModel(Id());
		m_AtGlobe.m_Low = AuGLVAO();
		m_AtGlobe.m_TriVAOs.clear();
		m_AtGlobe.m_TriWait.clear();
		AuTerrainShadowSerial()++;
	}

	if(m_NearGlobe.VAO())
	{
		ari.mm.DeleteNearGlobeModel(Id());
		m_NearGlobe = AuGLVAO();
	}
	OrbitCapRelease(*ari.re, m_NearCap);
	m_NearCapDrew = false;
	AuWorldMemory::NoteReleased();
}

void DaWorldGlobe::AnimateDeviceObjects(AuAtomRenderInfo& ari, const DaPerson* sceneAtom, const AuElapsedTimer& lastAnim)
{
	InitSystemPosition();
	ReleaseIdleDetail(ari, sceneAtom);

	// This will take care of the subatoms, particularly the terrain patches.
	DaWorldSphere::AnimateDeviceObjects(ari, sceneAtom, lastAnim);

	if(!m_glTexGrass && m_pFlora && m_PlantJobs && m_PlantJobs->m_GrassWanted)
	{
		AuCpuDetailScope plantSync(AuPerfTimers::CD_PlantSync);
		CreateGrassTexture(*ari.re, ari.mm);
	}

	// Respond to request for a surface map. It must be created while the GL context is current because it uses a GL texture.
	//if(this == sceneAtom->FindParentPlanetInEnv())
		//qDebug() << m_Surface;
	if(m_Surface == (QImage*)-1)
		CreateSurfaceMap(*ari.re);
	else if(m_Surface && this != sceneAtom->FindParentPlanetInEnv())
	{
		// My surface map is no longer needed. Delete it now or it might be out of sync when they come back.
		delete m_Surface;
		m_Surface = 0;
	}

	// Weather movement.
	{
		double rRealDays = (double)(g_Au.CloudMode() == 1 ? AuWxStorms::SteadyMSecs(g_Au.CoordinatedTime().MSecsSinceEpoch()) : g_Au.CoordinatedTime().MSecsSinceEpoch()) / (double)MillisecondsPerDay();
		double rUYears = rRealDays / RealDaysPerUYear();		// This is how many years have passed in the game universe.
		double rUDays = rUYears * DaysPerYear();				// How many days have passed.
		if(IsHengeActive())// || true)
			rUDays *= 100;

		// Modify the number of days by the rotation speed factor.
		rUDays *= RotationSpeedFactor();

		double pfpd = SeaLevelRadius() * (PIf*2);	// Circumference of planet in feet is equator speed in feet per universe day.
		double spfpd = pfpd;	// Feet saturation pressure travels in a day.
		spfpd += m_Wx.PrevailingWindSpeed(OrbitZone()) * 5 * 24;	// convert to miles per hour	//DHH wtf calc?
		double vpfpd = spfpd/2;	// Vapor pressure travels half as fast as SP
		double spday = spfpd/pfpd;		// SP periods per day.
		double vpday = vpfpd/pfpd;		// VP periods per day.
		double spper = spday * rUDays;	// Current SP period
		double vpper = vpday * rUDays;	// Current VP period
		m_WxUDays = rUDays;
		m_WxSPDay = spday;
		m_WxVPDay = vpday;

		// Calculate movement amount from the fractional period that we're in.
		// Use the id to determine if this body rotates clockwise or counter-clockwise.
		// Ringworld rotation is about the sun. All bodies orbit the sun in the same direction.
		if(Id().GetID()&0x01)
		{
			m_WxSPOffset = (spper - (int)spper);
			m_WxVPOffset = (vpper - (int)vpper);
		}
		else
		{
			m_WxSPOffset = -(spper - (int)spper);
			m_WxVPOffset = -(vpper - (int)vpper);
		}
	}

	// Water movement
	{
		// Calculate offset for sea surface texture.
		float wsec = 1;		// Water seconds per cycle
		float ca = 0, sa = 0;	// cos and sin of texture movement direction angle
		switch(OrbitZone())
		{
		case OZONE_Inferno:
			// Lava texture moves at a 45 degree angle.
			ca = .7071f;
			sa = .7071f;
			wsec = 34;
			break;
		case OZONE_Inner:
			// Water texture moves at a 58.5 degree angle.
			ca = .5225f;
			sa = .8526f;
			wsec = 32;
			break;
		case OZONE_Habitable:
			// Water texture moves at a 58.5 degree angle.
			ca = .5225f;
			sa = .8526f;
			wsec = 30;
			break;
		case OZONE_Outer:
			// Water texture moves at a 58.5 degree angle.
			ca = .5225f;
			sa = .8526f;
			wsec = 28;
			break;
		case OZONE_Frigid:
		case OZONE_Penumbral:
			// Supercooled liquid texture moves at a 45 degree angle.
			ca = .7071f;
			sa = .7071f;
			if(!m_byAtmDensity)
				wsec = 36;	// Slow movement when no atmosphere.
			else
				wsec = 26;	// Fast movement with a little wind. ;)
			break;
		case OZONE_DeepSpace:
			ca = 1;
			sa = 0;
			wsec = 60;
			break;
		}
		const float wper = ((float)lastAnim.elapsed()/1000.f) / wsec;
		m_WaterOffX += wper * ca;
		m_WaterOffY += wper * sa;
	}
}

void DaWorldGlobe::WeatherAt(const AuGlobeLLF& ll, float altitudeMSL, float& relHumidity, float& oat, float& bar) const
{
	if(m_WxStorms)
	{
		float lon = ll.Longitude(), lat = ll.Latitude(), arm = 1.f;
		if(m_WxStorms->Warp(lon, lat, arm))
		{
			m_Wx.ConditionsAt(*this, AuGlobeLLF(lon, lat), altitudeMSL, m_WxSPOffset, m_WxVPOffset, relHumidity, oat, bar);
			if(relHumidity > 1.f)
				relHumidity = 1.f + (relHumidity - 1.f)*arm;
			return;
		}
	}
	m_Wx.ConditionsAt(*this, ll, altitudeMSL, m_WxSPOffset, m_WxVPOffset, relHumidity, oat, bar);
}

// 'longLat' is longitude latitude angles, in radians
QPointF DaWorldGlobe::WindAt(const AuGlobeLLF& longLat) const
{
	// Check for completed enclosure.
	if(InEnclosure(longLat, 0) > 0)
		return QPointF(10.f, 0.f);			// Light wind inside enclosure so plants move and wind does not howl.
	else if(m_byAtmDensity)
		return m_Wx.WindAt(this, longLat, m_WxSPOffset);
	else
		return QPointF(0,0);
}

AuWxProfile DaWorldGlobe::WxProfile() const
{
	return AuWxProfile::Of(*this);
}

void DaWorldGlobe::WeatherFog(const AuGlobeLLF& viewerLL, float altitudeMSL, float& fogDensity, float& fogR, float& fogG,
		float& fogB, float& ambientR, float& ambientG, float& ambientB, float fillum) const
{
	qint64 now = QDateTime::currentMSecsSinceEpoch();
	if(now - m_WxFogTime > 250 || m_WxFogLat != viewerLL.Latitude() || m_WxFogLon != viewerLL.Longitude())
	{
		m_WxFogTime = now;
		m_WxFogLat = viewerLL.Latitude();
		m_WxFogLon = viewerLL.Longitude();
		const AuWxProfile wx = WxProfile();
		float rh = 0.f, oat = 0.f, bar = 0.f;
		WeatherAt(viewerLL, altitudeMSL, rh, oat, bar);
		QPointF w = WindAt(viewerLL);
		m_WxFogKind = wx.Condition(rh, oat, (float)sqrt(w.x()*w.x() + w.y()*w.y()), m_WxFogAmount);
		float k = 0.f;
		float c[3] = { .78f, .8f, .82f };
		switch(m_WxFogKind)
		{
		case AuWxProfile::WXC_Fog:
			k = 6.f;
			WxFxSetColor(c, .82f, .84f, .86f);
			break;
		case AuWxProfile::WXC_Rain:
			k = 1.5f;
			WxFxSetColor(c, .62f, .64f, .68f);
			break;
		case AuWxProfile::WXC_Storm:
			k = 3.f;
			WxFxSetColor(c, .45f, .47f, .52f);
			break;
		case AuWxProfile::WXC_Snow:
			k = 2.f;
			WxFxSetColor(c, .9f, .92f, .95f);
			break;
		case AuWxProfile::WXC_Blizzard:
			k = 6.f;
			WxFxSetColor(c, .92f, .94f, .97f);
			break;
		case AuWxProfile::WXC_Hail:
			k = 2.f;
			WxFxSetColor(c, .7f, .72f, .75f);
			break;
		case AuWxProfile::WXC_Dust:
			k = 8.f;
			WxFxSetColor(c, wx.dustColor[0], wx.dustColor[1], wx.dustColor[2]);
			break;
		case AuWxProfile::WXC_Ash:
			k = 5.f;
			WxFxSetColor(c, .38f, .36f, .35f);
			break;
		case AuWxProfile::WXC_IceHaze:
			k = 2.f;
			WxFxSetColor(c, .86f, .92f, 1.f);
			break;
		default:
			break;
		}
		m_WxFogBoost = k*m_WxFogAmount;
		for(int i=0; i<3; i++)
			m_WxFogColor[i] = c[i];
	}
	bool wxFxTrim = s_WxFxFogTrimWorld == Id().GetID() && now - s_WxFxFogTrimMs < 500;
	bool wxFxKind = m_WxFogKind == AuWxProfile::WXC_Fog || m_WxFogKind == AuWxProfile::WXC_Dust ||
			m_WxFogKind == AuWxProfile::WXC_Ash || m_WxFogKind == AuWxProfile::WXC_IceHaze
					|| m_WxFogKind == AuWxProfile::WXC_Blizzard;
	float fogBoost = m_WxFogBoost*(wxFxTrim && wxFxKind ? .4f : 1.f);
	if(fogBoost > 0.f)
	{
		float mix = MIN(1.f, fogBoost*.2f);
		fogDensity = fogDensity*(1.f + fogBoost) + .0003f*fogBoost;
		fogR += (m_WxFogColor[0]*fillum - fogR)*mix;
		fogG += (m_WxFogColor[1]*fillum - fogG)*mix;
		fogB += (m_WxFogColor[2]*fillum - fogB)*mix;
	}
	{
		float hzStrength = 0.f;
		bool hzActive = false;
		int hz = AuWxHazard::At(*this, g_Au.CoordinatedTime().MSecsSinceEpoch(), hzStrength, hzActive);
		if(hz && hzStrength > 0.f)
		{
			float hc[3], dim[3], boost;
			AuWxHazard::FogLook(hz, hc, boost, dim);
			float k = boost*hzStrength*(wxFxTrim ? .4f : 1.f);
			fogDensity = fogDensity*(1.f + k) + .0003f*k;
			fogR += (hc[0]*fillum - fogR)*hzStrength;
			fogG += (hc[1]*fillum - fogG)*hzStrength;
			fogB += (hc[2]*fillum - fogB)*hzStrength;
			ambientR *= 1.f + (dim[0] - 1.f)*hzStrength;
			ambientG *= 1.f + (dim[1] - 1.f)*hzStrength;
			ambientB *= 1.f + (dim[2] - 1.f)*hzStrength;
		}
	}
	if(m_WxFogKind == AuWxProfile::WXC_Storm)
	{
		quint32 h = 0;
		if(AuWxProfile::Lightning(now/700, Id().GetID(), m_WxFogAmount, h))
		{
			float flash = expf(-(float)(now % 700)/90.f);
			ambientR = MIN(1.f, ambientR + flash*.8f);
			ambientG = MIN(1.f, ambientG + flash*.82f);
			ambientB = MIN(1.f, ambientB + flash*.9f);
			fogR = MIN(1.f, fogR + flash*.45f);
			fogG = MIN(1.f, fogG + flash*.47f);
			fogB = MIN(1.f, fogB + flash*.52f);
		}
	}
}

bool DaWorldGlobe::IsTicker() const
{
	if(DaWorldSphere::IsTicker())
		return true;
	return IsInAnyScene() || Transform().IsIdentity();
}

void DaWorldGlobe::Tick(const AuElapsedTimer& last, const AuElapsedTimer& now)
{
	// Must perform axial rotation in tick so things rotate smoothly with the planet's rotation.
	if(!last.isValid())
		InitSystemPosition();
	else if(IsInAnyScene())
	{
		m_GlobeLock.lockForWrite();
		m_RotationAngle = m_ThinkRotation;
		AuMatrix4x4 t(m_ThinkTransform);
		m_GlobeLock.unlock();
		ChangePosNotParent(AuAtomPos(ParentId(), t));
	}
	DaWorldSphere::Tick(last, now);
}

void DaWorldGlobe::TickOnClient(const AuElapsedTimer& last)
{
	DaWorldSphere::TickOnClient(last);
	InitSystemPosition();
}

unsigned int DaWorldGlobe::IsTocker() const
{
	if(IsInAnyScene())
		return 100;
	return DaWorldSphere::IsTocker();
}

void DaWorldGlobe::Tock(const AuTime& last, const AuTime& now, const AuScripts& scripts, DtTockTransactions& tockTrans)
{
	// Perform axial rotation in tock because tick does not get called when no people or officers are in this system.
	// Axial rotation is needed to calculate sunlight properly.
	if(!IsInAnyScene())
	{
		InitSystemPosition();			// Do the rotation.
		tockTrans.Add(DtTockTransaction(__FILE__, __LINE__, now));
	}
	else
	{
		ThinkPerformAxialRotation();	// Calculate the rotation.
		tockTrans.Add(DtTockTransaction(__FILE__, __LINE__, now));
	}
	DaWorldSphere::Tock(last, now, scripts, tockTrans);
}

double DaWorldGlobe::RotationSpeedFactor() const
{
	// Habitable planets and ringworlds always rotate at a consistent speed.
	if(IsHabitablePlanetOrMoon())
		return 1;
	else if(IsInAsteroidBelt())
	{
		// Largest moon can become a planetoid of an asteroid belt due to asteroid collision.
		double asteroidFactor = (30 - m_Radius100km)*5;					// Range is 1..125 for sizes 29..5
		return DaWorldSphere::RotationSpeedFactor() * asteroidFactor;	// Final range is .1 to 375
	}
	else
		return DaWorldSphere::RotationSpeedFactor();					// Range is .1 to 3
}

void DaWorldGlobe::ThinkPerformAxialRotation()
{
	AuMatrix4x4 tBody;
	double spinAngle;
	m_GlobeLock.lockForRead();
	AuPoint spinAxis(m_SpinAxis);
	m_GlobeLock.unlock();
	double rotationAngle = CalcTransform(tBody, spinAxis, spinAngle, g_Au.CoordinatedTime().MSecsSinceEpoch());

	// Change the world transformation matrix for this planetary body.
	m_GlobeLock.lockForWrite();
	m_SpinAngle = spinAngle;
	m_SpinAxis = spinAxis;
	m_ThinkRotation = rotationAngle;
	m_ThinkTransform = tBody;
	m_GlobeLock.unlock();
}

void DaWorldGlobe::InitSystemPosition()
{
	AuMatrix4x4 tBody;
	double spinAngle;
	m_GlobeLock.lockForRead();
	AuPoint spinAxis(m_SpinAxis);
	m_GlobeLock.unlock();
	double rotationAngle = CalcTransform(tBody, spinAxis, spinAngle, g_Au.CoordinatedTime().MSecsSinceEpoch());

	// Change the world transformation matrix for this planetary body.
	m_GlobeLock.lockForWrite();
	m_RotationAngle = rotationAngle;
	m_SpinAngle = spinAngle;
	m_SpinAxis = spinAxis;
	m_ThinkRotation = rotationAngle;
	m_ThinkTransform = tBody;
	m_GlobeLock.unlock();
	ChangePosNotParent(AuAtomPos(ParentId(), tBody));
}

// Provides information about the planet's terrain at a given surface location.
void DaWorldGlobe::QueryTerrainAtLoc(AuTerrainInfo& ter, const AuPoint& loc) const
{
	Q_ASSERT(!loc.IsNaN());
	AuGlobeLL ll;
	LLOfLoc(ll, loc);											// Get longitude/latitude coordinate of surface location.
	QueryTerrain(ter, ll);
}

// Provides information about the planet's terrain at a given surface location.
void DaWorldGlobe::QueryTerrain(AuTerrainInfo& ter, const AuGlobeLL& ll) const
{
	//AuPoint loc = GetTerrainLocation(ll);	// Get 3D surface location at the longitude/latitude coordinate.
	float altMSL = SurfaceAltitudeMSL(ll);
	int inEnclosure = InEnclosure(ll, altMSL);
	if(inEnclosure < 0)
		inEnclosure = 0;
	int isIrrigated = IsIrrigated(ll);

	// Fill the AuTerrainInfo object with data about this world.
	ter.m_ElevType = TerrainElevationType(altMSL);
	if(SnowCoverage(altMSL, ll.Latitude(), inEnclosure) > .3f)
		ter.m_ElevType = TER_Alpine;							// This results in the sound of walking in snow.
	ter.m_byFoliage = VegetationAt(ll, altMSL, inEnclosure, isIrrigated);		// World foliage density at long/lat.
	ter.m_Radius100km = m_Radius100km;
	ter.m_byWater = m_byWater;
	ter.m_InEnclosure = inEnclosure;
	ter.m_Irrigation = isIrrigated;
	ter.m_rSeaLevelRadius = SeaLevelRadius();
	ter.m_rSurfaceRadius = ter.m_rSeaLevelRadius + altMSL;
}

// Determine the quantity of sunlight striking the surface location from each sun.
// Light level is adjusted for water depth.
// This does not consider sloping terrain or shadows.
// In habitable zone, noon sun intensity is 1.0.
float DaWorldGlobe::QuerySunlight(const AuPoint &fSurfLoc) const
{
	// Search up the atom hierarchy for my environment, which could be a solar system or a design studio.
	const DaAtom* env = FindEnvironmentAtom();
	if(!env)
		return 0;	// wut?
	DaStar* star = env->FindStar();
	if(!star)
		return 0;	// Possible in design studio.

	double seaDepth = 0;
	if(Hydrographics())
	{
		if(InDesignerPreview())
			seaDepth = .1 * SeaDysphoticDepth();		// Block most sunlight at the surface.
		else
		{
			// World with water applies illumination dropoff when below sea level.
			double altitude = AltitudeMSL(fSurfLoc);
			if(altitude < 0)
				seaDepth = -altitude;
		}
	}

	// Make a list of the suns, up to three.
	DaAtomList suns;
	suns.append(star);											// Get the primary star.
	star->ListStars(suns);										// Get companion star(s), if any.

	// Determine the direction and intensity of the light from each star.
	float totalSunlight = 0;
	const AuMatrix4x4& mySysT = EnvTransform();
	for(DaAtomList::const_iterator si = suns.begin(); si != suns.end(); si++)
	{
		const DaStar* ps = (const DaStar*)*si;
		if(ps->IsAnyBlackHole())
			continue;
		AuPoint sunLoc = mySysT.UnProject(ps->EnvLocation());				// Sun location relative to this planet.
		float atten = ps->LightAttenuationFor(seaDepth, this, (sunLoc - fSurfLoc).Length());
		if(!atten)
			continue;
		totalSunlight += ComputeSunLight(fSurfLoc, sunLoc, atten, ps->Radius());
	}
	if(OrbitZone() == OZONE_Penumbral && totalSunlight > PenumbralMaxSunlight())
		totalSunlight = PenumbralMaxSunlight();
	if(totalSunlight > DaStar::SunMaxLight())
		totalSunlight = (float)DaStar::SunMaxLight();
	return totalSunlight;
}

// Moving a subatom uses the following logic.
// - New location is calculated.
// - Delta to remain on terrain is calculated.
//   - Too much rise and movement is stopped.
//   - Too much loss and movement falls downward a fixed distance.
// - New location is checked for potential handoff to a subatom or to parent atom.
bool DaWorldGlobe::MoveSubatom(DaAtom *pMove, const AuPoint &vMove, int elapsedMs)
{
	// Determine the destination point of the move.
	AuPoint foldloc(pMove->Location());
	AuPoint fnuloc = foldloc + vMove;
	bool moveInAtmo = FilterDestinationLoc(pMove, foldloc, fnuloc, elapsedMs);

#if !defined(QT_NO_DEBUG)
	if(fnuloc.IsNaN())
	{
		qDebug() << "DaWorldGlobe::MoveSubatom" << Id() << Name() << "atom" << pMove->Id() << pMove->Name()
			<< "fnuloc" << fnuloc << fnuloc.IsNaN() << "vMove" << vMove << vMove.IsNaN() << "IsNaN ERROR!";
	}
#endif

	// Determine the result of attempting to move to the nu location.
	DaAtom *pHit = NULL;
	AuPoint hitLoc, hitNormal;
	COLLISION_TYPE eCollide = pMove->CheckCollision(foldloc, fnuloc, pHit, hitLoc, hitNormal);
	pMove->SetMoveResult(eCollide);
	//qDebug() << "DaWorldGlobe::MoveSubatom" << Id() << Name() << "move" << pMove->Id() << pMove->Name()
		//<< "CheckCollision" << eCollide << "oldloc" << foldloc << "nuloc" << fnuloc
		//<< "fallDist" << pMove->FallDistance() << "vector" << pMove->Vector();

	switch(eCollide)
	{
	case CT_HitParent:
		//qDebug("Hit parent %s", pHit->Name());
		// The moving sub atom hit this atom.
		// Calculate surface normal relative to the moving atom.
		hitNormal = pMove->Transform().UnProjectVector(hitNormal);
		pMove->MovementBlocked(this, hitLoc, hitNormal, false);
		return false;
	case CT_HitPeer:
	case CT_HitPeerShield:
		//qDebug("Hit Peer %s", pHit->Name());
		{
			// Reflect its movement vector.
			// Calculate surface normal relative to the hit atom's parent, which is this atom.
			hitNormal = pHit->Transform().ProjectVector(hitNormal);

			// Calculate surface normal relative to the moving atom.
			hitNormal = pMove->Transform().UnProjectVector(hitNormal);
			pMove->MovementBlocked(pHit, hitLoc, hitNormal, eCollide == CT_HitPeerShield);
		}
		return false;
	case CT_JoinedPeer:
		// Move the atom subordinate to its nu parent.
		if(pHit)
		{
			bool wasInAtmosphere = pMove->IsInAtmosphere();
			// Change the world transformation to be subordinate to the nu parent atom.
			AuMatrix4x4 tBody;
			tBody.Translate(fnuloc);
			tBody.Rotate(pMove->Rotation());
			AuMatrix4x4 t = pHit->Transform().Inverse() * tBody;

			// Combine the movement vectors.
			AuPoint nuMove(pMove->Vector());
			if(!pHit->Vector().IsZero())
				nuMove -= pMove->Transform().UnProjectVector(pHit->Transform().ProjectVector(pHit->Vector()));
			pMove->ForcePosMove(AuAtomPos(pHit->Id(), t), nuMove);
			pMove->SetModified();
			pMove->InvalidateEnvironment();	// Refresh environment on atom when it moves, in this thread.

			// Player Statistics
			if(!wasInAtmosphere && pMove->IsInAtmosphere())
			{
				// Moving atom entered the atmosphere range of this planet.
				DaPerson* person = dynamic_cast<DaPerson*>(pMove);
				if(person)
					person->Stats().PlanetEntry(this, 0);
				DaAtomList people;
				pMove->FindPeopleAwakeRecursive(people);
				for(DaAtomList::const_iterator pi = people.begin(); pi != people.end(); pi++)
					((DaPerson*)*pi)->Stats().PlanetEntry(this, pMove);
			}
		}
		return true;
	case CT_Miss:
		//qDebug("DaWorldGlobe::MoveSubatom - %s Missed",
				//(const char*)pMove->Name());
		{
			// The moving atom did not hit anything.
			// Watch for spacecraft entering wormholes when they are not subordinate to the primary star.
			DaVessel* ship = dynamic_cast<DaVessel*>(pMove);
			if(ship && ship->IsReadyToWormhole())
			{
				// The ship is ready to wormhole.
				// Check the movement vector against the primary star's wormholes.
				DaSolarSystem* pss = FindParentSolarSystem();
				DaStar* star;
				if(ship->FTLDriveSetting(ship->FTLWormholeDrive()) == 2)
					star = pss->FindPrimaryStar();
				else
					star = pss->FindPrimaryStarNotBlackHole();
				if(star)
				{
					AuMatrix4x4 tstar;
					if(GetTransformRelativeToParent(tstar, star))
					{
						// This atom is subordinate to the "primary" star.
						AuPoint ostarloc = tstar.Project(foldloc);		// Ship's old location relative to the primary star.
						AuPoint nstarloc = tstar.Project(fnuloc);		// Ship's nu location relative to the primary star.
						float entryAngle = -1;
						AuWormhole wh = star->CheckWormholeEntry(ostarloc, nstarloc, entryAngle);
						if(wh.IsValid() && entryAngle >= 0)
						{
							if(g_Au.m_LogMessages & LOG_Travel)
								qDebug("DaWorldGlobe::MoveSubatom %d %s spacecraft %d %s entered wormhole.",
										Id().GetID(), (const char*)Name().toLatin1(),
										ship->Id().GetID(), (const char*)ship->Name().toLatin1());
							return star->TraverseWormhole(ship, wh, entryAngle);
						}
					}
				}
			}

			bool bCombine = true;
			if(moveInAtmo)
			{
				// Atom is inside the atmosphere.
				// Give the atom an opportunity to orient to the terrain.
				AuGlobeLL nuLL;
				LLOfLoc(nuLL, fnuloc);
				AuPoint terN = TerrainNormal(nuLL);
				if(pMove->Orient(fnuloc, terN))
					bCombine = false;
			}
			if(bCombine && !fnuloc.FuzzyEquals(foldloc))
			{
				// Move the atom to the nu location relative to 'this' atom.
				AuMatrix4x4 tBody;
				tBody.Translate(fnuloc-foldloc);
				tBody *= pMove->Transform();
				if(!pMove->ChangePosNotParent(AuAtomPos(Id(), tBody)))
					return false;
				pMove->InvalidateEnvironmentRecursive();
			}

			// Check to see if the nu location is outside the scope of
			// influence of this atom.
			if(CheckChildExit(foldloc, fnuloc, pMove))
			{
				// Move the atom to be subordinate to my parent atom.
				// Separate the movement vectors.
				AuPoint nuMove = pMove->Vector() + pMove->Transform().UnProjectVector(Vector());

				// Change the world transformation to be subordinate to the nu parent atom.
				AuMatrix4x4 t = Transform() * pMove->Transform();
				pMove->ForcePosMove(AuAtomPos(ParentId(), t), nuMove);

				// Immediately try moving into the next atom domain.
				if(pMove->IsNormal() && Parent())
					Parent()->MoveSubatom(pMove, AuPoint(0,0,0), 0);
			}
			else
				pMove->InvalidateEnvironment();	// Refresh environment on atom when it moves, in this thread.
			pMove->SetModified();
			return true;
		}
		break;
	}
	return false;
}

// Returns false if nuLoc or oldLoc is outside the atmosphere.
bool DaWorldGlobe::FilterDestinationLoc(DaAtom* moveAtom, const AuPoint& oldLoc, AuPoint& nuLoc, int elapsedMs) const
{
	double oldCgAlt = InAtmosphereCGAltitude(oldLoc);
	if(oldCgAlt == -100000)
		return false;
	double nuCgAlt = InAtmosphereCGAltitude(nuLoc);
	if(nuCgAlt == -100000)
		return false;

	// Moving atom is inside the atmosphere.
	double stopMove = 0;				// How much movement was stopped for collision damage.
	int stopReason;
	if(moveAtom->IsAtBd())
	{
		// Moving atom is in a building, could be on the roof.
		if(nuCgAlt <= oldCgAlt)
		{
			// Moving atom is losing altitude or staying at the same altitude.
			// Keep feet from dropping through the floor|ground.
			// Calculate maximum distance the creature can move down before hitting the floor.
			double maxDrop = moveAtom->FallDistance();
			double drop = oldCgAlt - nuCgAlt;
			if(drop > maxDrop)
			{
				stopMove = drop - maxDrop;
				stopReason = 0;
				ElevateLoc(nuLoc, oldCgAlt - maxDrop);
			}
		}
		else
		{
			// Moving atom is gaining altitude.
			if(dynamic_cast<DaCreature*>(moveAtom))
			{
				// Prevent creature's head from going up through the ceiling.
				// Calculate maximum distance the creature can move up before hitting the ceiling.
				float maxClimb = moveAtom->CeilingDistance() - 1;
				float climb = nuCgAlt - oldCgAlt;								// Amount the creature is trying to move up.
				if(climb > maxClimb)
				{
					stopMove = climb - maxClimb;
					stopReason = 1;
					ElevateLoc(nuLoc, oldCgAlt + maxClimb);					// Limit nu cg altitude.
				}
			}
		}
	}
	else
	{
		// Moving atom is not in a building and it cannot go underground, like a subterranean creature.
		bool canBeUg = moveAtom->CanBeUnderGround();
		if(!canBeUg && nuCgAlt <= oldCgAlt)
		{
			// Moving atom is losing altitude or staying at the same altitude.
			// Keep feet from dropping through the floor|ground.
			// Calculate maximum distance the creature can move down before hitting the floor.
			double maxDrop = moveAtom->FallDistance();
			double drop = oldCgAlt - nuCgAlt;
			if(drop > maxDrop)
			{
				stopMove = drop - maxDrop;
				stopReason = 2;
				ElevateLoc(nuLoc, oldCgAlt - maxDrop);
			}
		}

 		// Atom is inside the atmosphere.
 		// Calculate terrain elevation info at nu cg location.
		AuGlobeLL nuLL;
		if(!LLOfLoc(nuLL, nuLoc))
			return false;
 		double terrainAlt = SurfaceAltitudeMSL(nuLL) + SeaLevelRadius();		// Altitude of terrain ground surface.
		double cght = moveAtom->GroundHeightAboveCG();
 		double nuGroundAlt = nuCgAlt - cght;									// Altitude of atom at the ground beneath its CG.
 
 		// Stop at terrain surface if atom cannot be under ground.
		// Calculate the terrain elevation delta from the destination ground location to the terrain surface.
		double adjustAlt = terrainAlt - nuGroundAlt;							// Positive is up; negative is down.
		if(!IsFuzzyZero(adjustAlt))
		{
			if(adjustAlt > 0)
			{
				// Atom is moving below the terrain.
				if(!canBeUg)
				{
					stopMove += adjustAlt;
					stopReason = 2;
					ElevateLoc(nuLoc, terrainAlt + cght);						// Adjust the altitude up to the terrain.
				}
			}
			else if(moveAtom->IsOnGround() && !moveAtom->IsInWater() && !moveAtom->MoveResultBlocked())
			{
				// Atom is moving above the terrain while near the ground.
				// Help them to adhere to the terrain as they go around my spherical surface.
				// Otherwise vehicles have problems going down hill at high speed, especially in low gravity.
				if(moveAtom->Vector().IsZero())
				{
					ElevateLoc(nuLoc, terrainAlt + cght);						// Adjust the altitude down to the terrain.
				}
				else if(nuCgAlt <= oldCgAlt)
				{
					// Moving atom is losing altitude or staying at the same altitude.
					double gdot = moveAtom->Transform().ProjectVector(moveAtom->Vector()).Dot(GravityDir(nuLoc));
					if(gdot > 0)
						ElevateLoc(nuLoc, terrainAlt + cght);					// Adjust the altitude down to the terrain.
				}
			}
		}
	}

	if(stopMove > 0 && elapsedMs > 0)
		moveAtom->FallStopped(oldCgAlt, nuCgAlt, stopMove, elapsedMs, stopReason);
	return true;
}

// Returns true if a child moving to 'fnuloc' from 'foldloc' departs the influence of this atom.
bool DaWorldGlobe::CheckChildExit(const AuPoint &/*foldloc*/, const AuPoint &fnuloc, const DaAtom* /*who*/) const
{
	if(fnuloc.Length() > ZoneRadius())
		return true;
	return false;
}

// Returns true if movement from foldloc to fnuloc would enter the area of
// influence of this atom.
// 'foldloc' and 'fnuloc' are relative to the parent.
bool DaWorldGlobe::CheckPeerJoin(const AuPoint &/*foldloc*/, const AuPoint &fnuloc, const DaAtom*)
{
	if(fnuloc.Distance(Location()) < ZoneRadius())
		return true;
	return false;
}

// List atoms that should be in the scene when this atom is in the scene, i.e. IsInScene.
void DaWorldGlobe::ListSceneSubatoms(const DaPerson *pSceneAtom, const AuPoint& cameraEnvLoc, DaAtomList& sceneAtoms)
{
	if(!HasSubatoms())
		return;

	DaAtomList subs;
	ListNormalSubatoms(subs);
	if(pSceneAtom->FindParentPlanetInEnv() == this)
	{
		// Scene atom is AT this planet.
		if(pSceneAtom->IsInAtmosphere())
		{
			// Scene atom is inside the atmosphere.
			for(DaAtomList::const_iterator it = subs.cbegin(); it != subs.cend(); it++)
			{
				// Only list moons and terrain patches subordinate to this planet.
				DaWorld* moon = dynamic_cast<DaWorld*>(*it);
				if(moon)
				{
					// Add moons to the list but do not add any of their subatoms.
					sceneAtoms.AddIfUnique(moon);
				}
				else
				{
					if((*it)->IsInScene(pSceneAtom, cameraEnvLoc))
					{
						sceneAtoms.AddIfUnique(*it);
						(*it)->ListSceneSubatoms(pSceneAtom, cameraEnvLoc, sceneAtoms);
					}
				}
			}
		}
		else
		{
			// Scene atom is not inside the atmosphere.
			for(DaAtomList::const_iterator it = subs.cbegin(); it != subs.cend(); it++)
			{
				DaWorld* moon = dynamic_cast<DaWorld*>(*it);
				if(moon)
				{
					// Add moons to the list but do not add any of their subatoms.
					sceneAtoms.AddIfUnique(moon);
				}
				else
				{
					// Add other atoms and their subatoms that want to be included. Terrain will exclude itself here.
					if(!(*it)->IsInScene(pSceneAtom, cameraEnvLoc))
						continue;
					sceneAtoms.AddIfUnique(*it);
					(*it)->ListSceneSubatoms(pSceneAtom, cameraEnvLoc, sceneAtoms);
				}
			}
		}
	}
	else
	{
		// The scene atom is not at this planet.
		// List asteroid, rings and moons around this planet.
		for(DaAtomList::const_iterator it = subs.cbegin(); it != subs.cend(); it++)
		{
			if(!dynamic_cast<DaWorld*>(*it) && !dynamic_cast<DaAsteroid*>(*it))
				continue;
			// Add the atom to the list.
			sceneAtoms.AddIfUnique(*it);
		}
	}
}

// Returns an information about the natural resources available in the environment of this world.
void DaWorldGlobe::QueryNaturalResources(AuZoneResource& res, int resourceZone) const
{
	QueryNaturalResources(res, resourceZone, GenSeed());
}

// Returns an information about the natural resources available in the environment of this world.
void DaWorldGlobe::QueryNaturalResources(AuZoneResource& res, int resourceZone, quint32 worldGenSeed) const
{
	Q_ASSERT(resourceZone >= 0 && resourceZone < ResourceZones());
	m_ResourcesLock.lockForRead();
	bool hasRes = m_Resources;
	if(hasRes)
		res = m_Resources[resourceZone];
	m_ResourcesLock.unlock();
	if(hasRes)
		return;

	bool linked = !g_Au.IsSceneWorker() || FindParentStarInEnv() != 0;
	GALAXY galaxy = Galaxy();
	m_ResourcesLock.lockForWrite();
	m_Resources = new AuZoneResource[ResourceZones()];

	// Seed the random number generator for consistent values for the planet.
	AuDice dice;
	dice.Seed(worldGenSeed);
	for(int rz=0; rz<ResourceZones(); rz++)
	{
		// Atmospheric Resources don't vary between zones.
		if(rz == 0)
		{
			// Orbit zone.
			m_Resources[rz].m_AtmType = AtmosphereType();
			m_Resources[rz].m_Zone = OrbitZone();

			m_Resources[rz].m_Radius100km = m_Radius100km;
			const DaStar* star = FindParentStarInEnv();
			if(star)
				m_Resources[rz].m_StarType = DaStar::BaseType(star->StarType());

			// General atmosphere.
			m_Resources[rz].m_Atmosphere = (unsigned char)(MSLAtmosphereDensity() * 100);	// 0-100
			m_Resources[rz].m_AtmosphereQ = dice.RandomQuality();

			// Atmospheric components.
			m_Resources[rz].m_AirQ = dice.RandomQuality();
			m_Resources[rz].m_AntifluxParticleQ = dice.RandomQuality();
			m_Resources[rz].m_BorexinoPrecipQ = dice.RandomQuality();
			m_Resources[rz].m_CryozineQ = dice.RandomQuality();
			m_Resources[rz].m_HydrogenQ = dice.RandomQuality();
			m_Resources[rz].m_IoplasmaQ = dice.RandomQuality();

			m_Resources[rz].m_Sunlight = OrbitZone() == OZONE_Penumbral ? 5 : 90 - (OrbitZone() * 20);
			int sunQ = dice.RandomQuality();
			m_Resources[rz].m_SunlightQ = MAX(sunQ, 10);
		}
		else
		{
			// Orbit zone.
			m_Resources[rz].m_AtmType = m_Resources[0].m_AtmType;
			m_Resources[rz].m_Zone = m_Resources[0].m_Zone;

			m_Resources[rz].m_Radius100km = m_Resources[0].m_Radius100km;
			m_Resources[rz].m_StarType = m_Resources[0].m_StarType;

			// General atmosphere.
			m_Resources[rz].m_Atmosphere = m_Resources[0].m_Atmosphere;
			m_Resources[rz].m_AtmosphereQ = m_Resources[0].m_AtmosphereQ;

			// Atmospheric components.
			m_Resources[rz].m_AirQ = m_Resources[0].m_AirQ;
			m_Resources[rz].m_AntifluxParticleQ = m_Resources[0].m_AntifluxParticleQ;
			m_Resources[rz].m_BorexinoPrecipQ = m_Resources[0].m_BorexinoPrecipQ;
			m_Resources[rz].m_CryozineQ = m_Resources[0].m_CryozineQ;
			m_Resources[rz].m_HydrogenQ = m_Resources[0].m_HydrogenQ;
			m_Resources[rz].m_IoplasmaQ = m_Resources[0].m_IoplasmaQ;

			// Sunlight in habitable zone = 50
			m_Resources[rz].m_Sunlight = m_Resources[0].m_Sunlight;
			m_Resources[rz].m_SunlightQ = m_Resources[0].m_SunlightQ;
		}

		// Plant Resources
		{
			// Use average foliage density of terrain that is above water in the zone.
			m_Resources[rz].m_Vegetation = AverageFoliage();		
			if(m_Resources[rz].m_Vegetation > 100)
				m_Resources[rz].m_Vegetation = 100;
			m_Resources[rz].m_VegetationQ = dice.RandomQuality();

			if(m_Resources[rz].m_Vegetation)
			{
				m_Resources[rz].m_Beans = dice.Roll(1, (m_Resources[rz].m_Vegetation+1)/2);
				m_Resources[rz].m_BeansQ = dice.RandomQuality();

				m_Resources[rz].m_Fiber = dice.Roll(1,m_Resources[rz].m_Vegetation);
				m_Resources[rz].m_Fiber = (unsigned char)MAX(MIN(255, m_Resources[rz].m_Vegetation*2),
						(int)m_Resources[rz].m_Fiber);
				m_Resources[rz].m_FiberQ = dice.RandomQuality();

				m_Resources[rz].m_Fruit = dice.Roll(1, (m_Resources[rz].m_Vegetation+1)/2);
				m_Resources[rz].m_FruitQ = dice.RandomQuality();

				m_Resources[rz].m_Grain = dice.Roll(1,m_Resources[rz].m_Vegetation);
				m_Resources[rz].m_GrainQ = dice.RandomQuality();

				m_Resources[rz].m_Grapes = dice.Roll(1, (m_Resources[rz].m_Vegetation+2)/3);
				m_Resources[rz].m_GrapesQ = dice.RandomQuality();

				m_Resources[rz].m_Herbs = dice.Roll(1, (m_Resources[rz].m_Vegetation+1)/2);
				m_Resources[rz].m_HerbsQ = dice.RandomQuality();

				m_Resources[rz].m_Hops = dice.Roll(1, (m_Resources[rz].m_Vegetation+2)/3,-2);
				m_Resources[rz].m_HopsQ = dice.RandomQuality();

				m_Resources[rz].m_Nuts = dice.Roll(1,(m_Resources[rz].m_Vegetation+1)/2);
				m_Resources[rz].m_NutsQ = dice.RandomQuality();

				m_Resources[rz].m_Spices = dice.Roll(1, (m_Resources[rz].m_Vegetation+1)/2);
				m_Resources[rz].m_SpicesQ = dice.RandomQuality();

				m_Resources[rz].m_Vegetables = dice.Roll(1, (m_Resources[rz].m_Vegetation+1)/2);
				m_Resources[rz].m_VegetablesQ = dice.RandomQuality();

				m_Resources[rz].m_Wood = dice.Roll(1,(m_Resources[rz].m_Vegetation+1)/2);
				m_Resources[rz].m_WoodQ = dice.RandomQuality();
			}
			else
			{
				// Quality factors are required even though the environment doesn't provide these things.
				m_Resources[rz].m_Beans = 0;
				m_Resources[rz].m_BeansQ = dice.RandomQuality();

				m_Resources[rz].m_Fiber = 0;
				m_Resources[rz].m_FiberQ = dice.RandomQuality();

				m_Resources[rz].m_Fruit = 0;
				m_Resources[rz].m_FruitQ = dice.RandomQuality();

				m_Resources[rz].m_Grain = 0;
				m_Resources[rz].m_GrainQ = dice.RandomQuality();

				m_Resources[rz].m_Grapes = 0;
				m_Resources[rz].m_GrapesQ = dice.RandomQuality();

				m_Resources[rz].m_Herbs = 0;
				m_Resources[rz].m_HerbsQ = dice.RandomQuality();

				m_Resources[rz].m_Hops = 0;
				m_Resources[rz].m_HopsQ = dice.RandomQuality();

				m_Resources[rz].m_Nuts = 0;
				m_Resources[rz].m_NutsQ = dice.RandomQuality();

				m_Resources[rz].m_Spices = 0;
				m_Resources[rz].m_SpicesQ = dice.RandomQuality();

				m_Resources[rz].m_Vegetables = 0;
				m_Resources[rz].m_VegetablesQ = dice.RandomQuality();

				m_Resources[rz].m_Wood = 0;
				m_Resources[rz].m_WoodQ = dice.RandomQuality();
			}

			// Vegetation quantities for places that don't have vegetation, for plants in Enclosures.
			if(!m_Resources[rz].m_Vegetation)
			{
				int domeVeg = 60;
				m_Resources[rz].m_Beans = dice.Roll(1, (domeVeg+1)/2);
				m_Resources[rz].m_Fiber = dice.Roll(1, domeVeg);
				m_Resources[rz].m_Fruit = dice.Roll(1, (domeVeg+1)/2);
				m_Resources[rz].m_Grain = dice.Roll(1, domeVeg);
				m_Resources[rz].m_Grapes = dice.Roll(1, (domeVeg+2)/3);
				m_Resources[rz].m_Herbs = dice.Roll(1, (domeVeg+1)/2);
				m_Resources[rz].m_Hops = dice.Roll(1, (domeVeg+2)/3,-2);
				m_Resources[rz].m_Nuts = dice.Roll(1, (domeVeg+1)/2);
				m_Resources[rz].m_Spices = dice.Roll(1, (domeVeg+1)/2);
				m_Resources[rz].m_Vegetables = dice.Roll(1, (domeVeg+1)/2);
				m_Resources[rz].m_Wood = dice.Roll(1, (domeVeg+1)/2);
			}
		}

		// Animal Resources
		{
			if(CanHaveFauna())
				m_Resources[rz].m_Animals = dice.Roll(1, m_Resources[rz].m_Vegetation);
			else
				m_Resources[rz].m_Animals = 0;
			m_Resources[rz].m_AnimalsQ = dice.RandomQuality();
			m_Resources[rz].m_CheeseQ = dice.RandomQuality();
			m_Resources[rz].m_EggsQ = dice.RandomQuality();
			m_Resources[rz].m_FertilizerQ = dice.RandomQuality();
			m_Resources[rz].m_MilkQ = dice.RandomQuality();

			if(HydrographicLiquid() == HYDRO_Water)
			{
				// Surprise, fish may be found in any liquid seas.
				m_Resources[rz].m_Fish = dice.Roll(1,Hydrographics());
				m_Resources[rz].m_FishQ = dice.RandomQuality();
			}
			else
			{
				// Fish don't live in seas of lava or liquid gases.
				m_Resources[rz].m_Fish = 0;
				m_Resources[rz].m_FishQ = 0;
			}
		}

		// Mineral Resources
		{
			// Stone prevalence reduced by vegetation
			m_Resources[rz].m_Stone = dice.Roll(1,100, -m_Resources[rz].m_Vegetation*2/3);
			m_Resources[rz].m_Stone = MAX(m_Resources[rz].m_Stone, 10);	// >= 10
			m_Resources[rz].m_StoneQ = dice.RandomQuality();

			m_Resources[rz].m_Crystals = dice.Roll(1,m_Resources[rz].m_Stone);
			m_Resources[rz].m_Crystals = MAX(m_Resources[rz].m_Crystals, 2); // >= 2
			m_Resources[rz].m_CrystalsQ = dice.RandomQuality();

			// Eludium is not found on planets with a significant atmosphere.
			if(galaxy == MilkyWay)
				m_Resources[rz].m_Eludium = 0;	// No eludium in Milky Way galaxy.
			else if(m_Resources[rz].m_Atmosphere < 15)
			{
				// This should be fairly abundant.
				m_Resources[rz].m_Eludium = dice.Roll(2,m_Resources[rz].m_Stone, -m_Resources[rz].m_Atmosphere);
				m_Resources[rz].m_Eludium = MAX(m_Resources[rz].m_Eludium, 1); // >= 1
			}
			else
				m_Resources[rz].m_Eludium = 0;	// No eludium here.
			m_Resources[rz].m_EludiumQ = dice.RandomQuality();

			m_Resources[rz].m_Gems = dice.Roll(1,m_Resources[rz].m_Stone);
			m_Resources[rz].m_Gems = MAX(m_Resources[rz].m_Gems, 2);	// >= 2
			m_Resources[rz].m_GemsQ = dice.RandomQuality();

			// Gold is more common on larger worlds.
			// Gold is more common closer to the sun.
			int prob = m_Resources[rz].m_Stone/2 + m_Radius100km/10 - (OrbitZone()+1);
			if(prob <= 0)
				prob = 0;
			else
				prob = dice.Roll(1, prob);	// Range is [1..prob].
			m_Resources[rz].m_GoldOre = prob;
			m_Resources[rz].m_GoldOreQ = dice.RandomQuality();

			m_Resources[rz].m_Ice = 100;
			if(OrbitZone() == OZONE_Inferno)
				m_Resources[rz].m_Ice = 0;
			m_Resources[rz].m_IceQ = dice.RandomQuality();

			if(galaxy == MilkyWay)
				m_Resources[rz].m_Lumenite = 0;	// No lumenite in Milky Way galaxy.
			else
			{
				// Lumenite is rare.
				// Prevalence increases as orbit zone increases.
				// Prevalence is reduced by planet size.
				int lumenite = OrbitZone()*2;	// Lumenite<2 = not present.
				lumenite -= (m_Radius100km - 10) / 10;
				if(lumenite > 1)
					m_Resources[rz].m_Lumenite = dice.Roll(2,lumenite,-2);	// Bell curve so zero is less common when possible.
				else
					m_Resources[rz].m_Lumenite = 0;	// Lumenite<2 = not present.
			}
			m_Resources[rz].m_LumeniteQ = dice.RandomQuality();

			m_Resources[rz].m_Minerals = dice.Roll(1,m_Resources[rz].m_Stone);
			m_Resources[rz].m_Minerals = MAX(m_Resources[rz].m_Minerals, 2);
			m_Resources[rz].m_MineralsQ = dice.RandomQuality();

			m_Resources[rz].m_Ore = dice.Roll(1,m_Resources[rz].m_Stone);
			m_Resources[rz].m_Ore = MAX(m_Resources[rz].m_Ore, 2);
			m_Resources[rz].m_OreQ = dice.RandomQuality();

			m_Resources[rz].m_Radioactives = dice.Roll(1,m_Resources[rz].m_Stone);
			m_Resources[rz].m_Radioactives = MAX(m_Resources[rz].m_Radioactives, 2);
			m_Resources[rz].m_RadioactivesQ = dice.RandomQuality();

			// Water is considered to be lava or supercooled liquid in inferno and frigid environments respectively.
			// The quality does not vary by resource zone.
			m_Resources[rz].m_WaterInEnvironment = Hydrographics();
			m_Resources[rz].m_WaterInEnvironmentQ = dice.RandomQuality();

			// Nonessential specialty mineral resources with quantity based on hydrographics.
			m_Resources[rz].m_MagmexQ = dice.RandomQuality();
			m_Resources[rz].m_MyrathaneQ = dice.RandomQuality();
			if(rz != 0)
			{
				// These are overridden in this way rather than no rolling them so as not to upset the current resource balance
				// in the existing terrain.
				m_Resources[rz].m_WaterInEnvironmentQ = m_Resources[0].m_WaterInEnvironmentQ;

				// Nonessential specialty mineral resources with quantity based on hydrographics.
				m_Resources[rz].m_MagmexQ = m_Resources[0].m_MagmexQ;
				m_Resources[rz].m_MyrathaneQ = m_Resources[0].m_MyrathaneQ;
			}

			// Nonessential specialty mineral resources that exist as visible resources in the environment.
			m_Resources[rz].m_BoliteQ = dice.RandomQuality();
			m_Resources[rz].m_PhlogistonQ = dice.RandomQuality();
			m_Resources[rz].m_PolytarideQ = dice.RandomQuality();
			m_Resources[rz].m_VulcaniteQ = dice.RandomQuality();
			if(OrbitZone() == OZONE_Inferno && !IsPlanetoidSize())
			{
				m_Resources[rz].m_Bolite = 0;
				m_Resources[rz].m_Polytaride = 0;
				int roll = dice.Roll(1,m_Radius100km/20,-1);
				if(roll > 0)
					m_Resources[rz].m_Phlogiston = roll;
				else
					m_Resources[rz].m_Phlogiston = 0;
				if(CanHaveAtmosphere())
					m_Resources[rz].m_Vulcanite = dice.Roll(1,(m_Radius100km-19)/10,-1);
				else
					m_Resources[rz].m_Vulcanite = 0;
			}
			else if(OrbitZone() == OZONE_Frigid && !IsPlanetoidSize())
			{
				if(CanHaveAtmosphere())
					m_Resources[rz].m_Bolite = dice.Roll(1,(m_Radius100km-19)/10,-1);
				else
					m_Resources[rz].m_Bolite = 0;
				m_Resources[rz].m_Phlogiston = 0;
				int roll = dice.Roll(1,m_Radius100km/20,-1);
				if(roll > 0)
					m_Resources[rz].m_Polytaride = roll;
				else
					m_Resources[rz].m_Polytaride = 0;
				m_Resources[rz].m_Vulcanite = 0;
			}
			else if(OrbitZone() == OZONE_Penumbral)
			{
				m_Resources[rz].m_Bolite = 0;
				m_Resources[rz].m_Phlogiston = 0;
				m_Resources[rz].m_Polytaride = 0;
				m_Resources[rz].m_Vulcanite = 0;

				int r = m_Radius100km;
				m_Resources[rz].m_Xenocarbide = MAX(dice.Roll(2, MAX(r/10, 1)), 2);
				m_Resources[rz].m_XenocarbideQ = dice.RandomQuality();
				m_Resources[rz].m_Zerotrium = r < 29 ? dice.Roll(2, (30 - r)/3 + 2) : 0;
				m_Resources[rz].m_ZerotriumQ = dice.RandomQuality();
				m_Resources[rz].m_Kryomethane = Hydrographics() >= 30 ? dice.Roll(1, Hydrographics()/5) : 0;
				m_Resources[rz].m_KryomethaneQ = dice.RandomQuality();
				m_Resources[rz].m_ThermoclineBrine = dynamic_cast<const DaWorldGasGiant*>(Parent()) ? MIN(r*3 + 10, 100) : 0;
				m_Resources[rz].m_ThermoclineBrineQ = dice.RandomQuality();
				m_Resources[rz].m_Nebulex = CanHaveAtmosphere() ? dice.Roll(1, MAX(r/10, 2)) : 0;
				m_Resources[rz].m_NebulexQ = dice.RandomQuality();
				const DaStar* deadStar = FindParentStarInEnv();
				bool dead = deadStar && (deadStar->Size() == DaStar::SIZE_D || deadStar->IsNeutronStar()
						|| deadStar->IsAnyBlackHole());
				m_Resources[rz].m_Neutronium = dead ? dice.Roll(1, 6) : 0;
				m_Resources[rz].m_NeutroniumQ = dice.RandomQuality();
				m_Resources[rz].m_TachyonPrecipitate = galaxy != MilkyWay ? dice.Roll(1, 8) : 0;
				m_Resources[rz].m_TachyonPrecipitateQ = dice.RandomQuality();
			}
			else
			{
				// These resources are never found on the cozy worlds.
				// These resources are never found on rings.
				m_Resources[rz].m_Bolite = 0;
				m_Resources[rz].m_Phlogiston = 0;
				m_Resources[rz].m_Polytaride = 0;
				m_Resources[rz].m_Vulcanite = 0;
			}
		}

		// Hydrocarbon Resources
		// No hydrocarbon resources on rings or small moons.
		if(m_Radius100km >= 20)
		{
			// Presence of natural resources is determined by orbit zone.
			int icoal=0, ioil=0, igas=0;
			switch(OrbitZone())
			{
			case OZONE_Inferno:	// Hydrocarbons burn off in the inferno zone.
				icoal = 0;
				ioil = 0;
				igas = 0;
				break;
			case OZONE_Inner:
				icoal = dice.Roll(2,m_Radius100km/10,-1);
				ioil = dice.Roll(2,m_Radius100km/10,-1);
				igas = dice.Roll(2,m_Radius100km/10,-1);
				break;
			case OZONE_Habitable:
				icoal = dice.Roll(2,m_Radius100km/10,-1);
				ioil = dice.Roll(2,m_Radius100km/10,-1);
				igas = dice.Roll(2,m_Radius100km/10,-1);
				break;
			case OZONE_Outer:
				icoal = dice.Roll(2,m_Radius100km/10,-1);
				ioil = dice.Roll(2,m_Radius100km/10,-1);
				igas = dice.Roll(2,m_Radius100km/10,-1);
				break;
			case OZONE_Frigid:
				icoal = dice.Roll(2,m_Radius100km/10,-1);
				ioil = dice.Roll(2,m_Radius100km/10,-1);
				igas = dice.Roll(2,m_Radius100km/10,-1);
				break;
			case OZONE_DeepSpace:
				icoal = 0;
				ioil = 0;
				igas = 0;
				break;
			}
			icoal = MIN(icoal, 100);
			icoal = MAX(icoal, 0);
			ioil = MIN(ioil, 100);
			ioil = MAX(ioil, 0);
			igas = MIN(igas, 100);
			igas = MAX(igas, 0);

			m_Resources[rz].m_Coal = icoal;
			m_Resources[rz].m_CoalQ = dice.RandomQuality();

			m_Resources[rz].m_CrudeOil = ioil;
			m_Resources[rz].m_CrudeOilQ = dice.RandomQuality();

			m_Resources[rz].m_NaturalGas = igas;
			m_Resources[rz].m_NaturalGasQ = dice.RandomQuality();
		}
	}

	// Guaranteed valid location of mineral resources. To prevent the situation where a resource is reported but can never be found.
	// Calculate eqDivs exactly the way SpotRockAt does so.
	const double radius = GlobeRadius();
	int eqDivs = (int)(radius*2*PI);							// Circumference of globe in whole feet.
	eqDivs /= 20;												// 20' spacing for rocks at highest density.
	for(int rz=0; rz<ResourceZones(); rz++)
	{
		m_Resources[rz].m_AdamantiteLL = GuaranteedRockLocationResLocked(dice, eqDivs, rz);
		dice.Random();
		m_Resources[rz].m_BoliteLL = GuaranteedRockLocationResLocked(dice, eqDivs, rz);
		dice.Random();
		m_Resources[rz].m_CoalLL = GuaranteedRockLocationResLocked(dice, eqDivs, rz);
		dice.Random();
		m_Resources[rz].m_CrudeOilLL = GuaranteedRockLocationResLocked(dice, eqDivs, rz);
		dice.Random();
		m_Resources[rz].m_CrystalsLL = GuaranteedRockLocationResLocked(dice, eqDivs, rz);
		dice.Random();
		m_Resources[rz].m_EludiumLL = GuaranteedRockLocationResLocked(dice, eqDivs, rz);
		dice.Random();
		m_Resources[rz].m_GemsLL = GuaranteedRockLocationResLocked(dice, eqDivs, rz);
		dice.Random();
		m_Resources[rz].m_IceLL = GuaranteedRockLocationResLocked(dice, eqDivs, rz);
		dice.Random();
		m_Resources[rz].m_LumeniteLL = GuaranteedRockLocationResLocked(dice, eqDivs, rz);
		dice.Random();
		m_Resources[rz].m_MineralsLL = GuaranteedRockLocationResLocked(dice, eqDivs, rz);
		dice.Random();
		m_Resources[rz].m_OreLL = GuaranteedRockLocationResLocked(dice, eqDivs, rz);
		dice.Random();
		m_Resources[rz].m_PhlogistonLL = GuaranteedRockLocationResLocked(dice, eqDivs, rz);
		dice.Random();
		m_Resources[rz].m_PolytarideLL = GuaranteedRockLocationResLocked(dice, eqDivs, rz);
		dice.Random();
		m_Resources[rz].m_RadioactivesLL = GuaranteedRockLocationResLocked(dice, eqDivs, rz);
		dice.Random();
		m_Resources[rz].m_ViatholLL = GuaranteedRockLocationResLocked(dice, eqDivs, rz);
		dice.Random();
		m_Resources[rz].m_VulcaniteLL = GuaranteedRockLocationResLocked(dice, eqDivs, rz);
		dice.Random();
		m_Resources[rz].m_GoldOreLL = GuaranteedRockLocationResLocked(dice, eqDivs, rz);
		dice.Random();
	}
	if(OrbitZone() == OZONE_Penumbral)
	{
		for(int rz=0; rz<ResourceZones(); rz++)
		{
			m_Resources[rz].m_XenocarbideLL = GuaranteedRockLocationResLocked(dice, eqDivs, rz);
			dice.Random();
			m_Resources[rz].m_ZerotriumLL = GuaranteedRockLocationResLocked(dice, eqDivs, rz);
			dice.Random();
			m_Resources[rz].m_KryomethaneLL = GuaranteedRockLocationResLocked(dice, eqDivs, rz);
			dice.Random();
			m_Resources[rz].m_NebulexLL = GuaranteedRockLocationResLocked(dice, eqDivs, rz);
			dice.Random();
			m_Resources[rz].m_NeutroniumLL = GuaranteedRockLocationResLocked(dice, eqDivs, rz);
			dice.Random();
			m_Resources[rz].m_TachyonPrecipitateLL = GuaranteedRockLocationResLocked(dice, eqDivs, rz);
			dice.Random();
		}
	}

	res = m_Resources[resourceZone];
	if(!linked)
	{
		delete[] m_Resources;
		m_Resources = 0;
	}
	m_ResourcesLock.unlock();
	if(!linked)
		AuNoteEarlyWorldQuery("DaWorldGlobe::QueryNaturalResources", this);
}

void DaWorldGlobe::SensorScan(AuSensorBlipList& blips, const AuPoint& scannerLoc, const AuId& scannerId, quint32 scannerEmpire,
		int scannerDomain, const AuId& scannerWorld,
		float scannerSensorRange, float scannerWeaponRange, int scanContent, const AuId& lockedBlip,
		unordered_map<quint32, POLITICAL_STANCE, AuEmpireIdHash>& stanceCache) const
{
	// Must scan me if looking for locked-on blip and I'm it.
	bool scanMe = true;
	if((!(scanContent & 0x0008) || !Is(lockedBlip)))
	{
		// Not looking for locked-on blip or I am not the locked-on blip.
		// I am only scanned for sensor consoles, fire control consoles, transporter consoles, and AI pilots.
		if(!(scanContent & 0x0017))
			scanMe = false;
	}

	double blipRange = EnvLocation().Distance(scannerLoc);
	if(scanMe)
	{
		bool inSensorRange = blipRange < scannerSensorRange;
		switch(BodyType())
		{
		case BODY_GasGiant:
		case BODY_Ring:
		case BODY_Ringworld:
		case BODY_TypeOStar:
		case BODY_TypeBStar:
		case BODY_TypeAStar:
		case BODY_TypeFStar:
		case BODY_TypeGStar:
		case BODY_TypeKStar:
		case BODY_TypeMStar:
		case BODY_SupermassiveBlackHole:
		case BODY_StellarBlackHole:
		case BODY_NeutronStar:
		case BODY_SolarSystemSpace:
		case BODY_SectorSpace:
		case BODY_TYPE_Count:
			break;	// wut?
		case BODY_Titan:
			blips.Add(AuBlipTitan(HydrographicLiquid(), Radius100km(), inSensorRange, Id(), EnvLocation()));
			break;
		case BODY_Moon:
			blips.Add(AuBlipMoon(Radius100km(), inSensorRange, Id(), EnvLocation()));
			break;
		case BODY_Planet:
			blips.Add(AuBlipPlanet(HydrographicLiquid(), Radius100km(), inSensorRange, Id(), EnvLocation()));
			break;
		case BODY_Planetoid:
			blips.Add(AuBlipMoon(Radius100km(), inSensorRange, Id(), EnvLocation()));
			break;
		}

		// Add anomalies at active henge portals.
		if((scanContent & 0x0001) && HasHenge())
		{
			const AuGeologicalFeatures& geof = LockGeologicalFeatures();
			for(AuGeologicalFeatures::const_iterator gi = geof.cbegin(); gi != geof.cend(); gi++)
			{
				const AuGeoHenge* henge = dynamic_cast<const AuGeoHenge*>(*gi);
				if(!henge || !henge->IsActive())
					continue;

				AuPoint hengeCenterLoc = LocOfLL(henge->LL(), henge->CentralSlabAltitudeMSL());
				hengeCenterLoc = EnvTransform().Project(hengeCenterLoc);
				if(hengeCenterLoc.Distance2(scannerLoc) > AuSensorBlip::AnomalyDetectionRange2())
					continue;	// Anomalies require close proximity to detect.
				blips.Add(AuBlipAnomaly(Id(), hengeCenterLoc));
			}
			UnlockGeologicalFeatures();
		}
	}

	if(HasSubatoms())
	{
		// Zone ranges are based on :ZoneRadius.
		// We know we can skip subatoms if the scanner is beyond our zone of influence.
		int scanSubs = 1;	// 0 to not scan any subatoms, 1 to scan all subatoms, 2 to scan only subordinate planets/moons
		if(blipRange > ZoneRadius() + scannerSensorRange)
		{
			if(CanSizeOrbitGlobe() || IsSatellite())
				scanSubs = 0;		// Too far to scan tiny subatoms in my zone of influence. I don't have moons.
			else
				scanSubs = 2;		// Too far to scan tiny subatoms in my zone of influence. Must get moons though.
		}

		// I am scanning my subatoms and I actually have some.
		if(scanSubs == 1)
			DaWorldSphere::SensorScan(blips, scannerLoc, scannerId, scannerEmpire, scannerDomain, scannerWorld, scannerSensorRange,
					scannerWeaponRange, scanContent, lockedBlip, stanceCache);
		else if(scanSubs == 2)
		{
			// Only scan sub planets.
			DaAtomList subs;
			ListNormalSubatoms(subs);
			for(DaAtomList::const_iterator it = subs.cbegin(); it != subs.cend(); it++)
			{
				DaWorld* pAtom = dynamic_cast<DaWorld*>(*it);
				if(!pAtom)
					continue;
				pAtom->SensorScan(blips, scannerLoc, scannerId, scannerEmpire, scannerDomain, scannerWorld, scannerSensorRange,
						scannerWeaponRange, scanContent, lockedBlip, stanceCache);
			}
		}
	}
}

// Insert first time database record.
void DaWorldGlobe::Insert(QSqlDatabase& db) const
{
	if(IsDead())
		return;

	AuAtomPos pos(Pos());
	AuPoint vLoc = pos.Translation();
	AuPoint vRot = pos.Rotation();

	// Storing the solar system id with planets makes the empire status report queries a lot faster.
	// The id of the parent solar system never changes so we don't update it ever again.
	AuId systemId;
	const DaSolarSystem* system = FindParentSolarSystem();
	if(system)
		systemId = system->Id();

	AuDbStmt qa(db);

	// Assemble an INSERT query based on the variable presense of vegetation, flora, and fauna data.
	// Start with the static pieces of the INSERT query.
	QString fields("id,idp, locX,locY,locZ, rotX,rotY,rotZ, timeCreate,timeModified,timeTock,timeDeath, "
			"ids,name,orbitRadius,orbitZone, "
			"captId,captName,claimedBy,claimLon,claimLat,claimId,claimName,claimTime,geoFeatures, "
			"atmDensity,atmType,dna,indSpec,radius,terrain,water,village,fogOfWar");
	QString qmarks("?,?, ?,?,?, ?,?,?, ?,?,?,?, "
			"?,?,?,?, "
			"?,?,?,?,?,?,?,?,?, "
			"?,?,?,?,?,?,?,?,?");

	// Add the variable pieces to the fields and question marks.
	if(m_pFlora)
	{
		fields += ",flora";
		qmarks += ",?";
	}
	if(m_pFauna)
	{
		fields += ",fauna";
		qmarks += ",?";
	}

	// Build the full query out of the pieces;
	QString sq = QString("INSERT INTO a_WorldGlobe (") + fields + ") VALUES (" + qmarks + ");";
	qa.prepare(sq);
	qa.addBindValue(Id().GetID());
	qa.addBindValue(pos.ParentId().GetID());
	qa.addBindValue(FuzzyClamp(vLoc.x));
	qa.addBindValue(FuzzyClamp(vLoc.y));
	qa.addBindValue(FuzzyClamp(vLoc.z));
	qa.addBindValue(FuzzyClamp(vRot.x));
	qa.addBindValue(FuzzyClamp(vRot.y));
	qa.addBindValue(FuzzyClamp(vRot.z));
	qa.addBindValue(CreatedTime().UTC());
	qa.addBindValue(ModifyTime().UTC());
	qa.addBindValue(TockTime().UTC());
	qa.addBindValue(DeathTime().UTC());

	// a_World fields
	qa.addBindValue(systemId.GetID());
	qa.addBindValue(Name());
	qa.addBindValue(OrbitRadiusAu());
	qa.addBindValue(OrbitZone());

	// a_WorldLL fields
	qa.addBindValue(CaptId().GetID());
	qa.addBindValue(CaptName());
	qa.addBindValue(ClaimedByEmpire());
	qa.addBindValue(ClaimedAtLL().Longitude());
	qa.addBindValue(ClaimedAtLL().Latitude());
	qa.addBindValue(ClaimedByPersonId().GetID());
	qa.addBindValue(ClaimedByPersonName());
	qa.addBindValue(ClaimTime().UTC());
	{
		// Geological Features
		QByteArray ba;
		QDataStream out(&ba, QIODevice::WriteOnly);
		out.setVersion(QDataStream::Qt_4_1);
		LockGeologicalFeatures() >> out;
		UnlockGeologicalFeatures();
		qa.addBindValue(ba);
	}

	// a_WorldGlobe fields
	qa.addBindValue(m_byAtmDensity);
	qa.addBindValue(m_AtmType);
	{
		// DNA of indigenous.
		QByteArray ba;
		qa.addBindValue(ba);	// Empty the old dna field.
		if(m_pSentient)
		{
			QDataStream out(&ba, QIODevice::WriteOnly);
			out.setVersion(QDataStream::Qt_5_7);
			out << *m_pSentient;
		}
		qa.addBindValue(ba);
	}
	qa.addBindValue(m_Radius100km);
	{
		// Terrain data.
		QByteArray ba;
		QDataStream out(&ba, QIODevice::WriteOnly);
		out.setVersion(QDataStream::Qt_4_1);

		out << m_TerrainFrequency;
		out << m_TerrainPersFactor;
		out << m_TerrainPersistence;
		out << m_TerrainXOff;
		out << m_TerrainYOff;
		out << m_TerrainWaterFactor;
		out << m_OrbitIndex;

		qa.addBindValue(ba);
	}
	qa.addBindValue(m_byWater);

	{
		// Village(s)
		QByteArray ba;
		QDataStream out(&ba, QIODevice::WriteOnly);
		out.setVersion(QDataStream::Qt_4_1);

		quint8 count;	// In case we decide to have more than one village per planet.
		const AuVillage* village = LockVillage();
		if(village)
		{
			count = 1;
			out << count;
			out << *village;
		}
		else
		{
			count = 0;
			out << count;
		}
		UnlockVillage();

		qa.addBindValue(ba);
	}

	{
		// Fog of War
		QByteArray ba;
		QDataStream out(&ba, QIODevice::WriteOnly);
		out.setVersion(QDataStream::Qt_4_1);
		out << *m_FogOfWar;
		qa.addBindValue(ba);
	}

	// Flora
	if(m_pFlora)
	{
		QByteArray ba;
		QDataStream out(&ba, QIODevice::WriteOnly);
		out.setVersion(QDataStream::Qt_4_1);
		for(int rz=0; rz<ResourceZones(); rz++)
			m_pFlora[rz] >> out;
		out << m_tmFloraChange.UTC();
		QByteArray bac = qCompress(ba);                 // Compress the flora data and store it.
		qa.addBindValue(bac);
	}

	// Fauna
	if(m_pFauna)
	{
		const unsigned int uisize = m_pFauna->DataSize()*ResourceZones();
		QByteArray ba = qCompress(m_pFauna[0].Data(), uisize);
		qa.addBindValue(ba);
	}

	if(!qa.exec())
		qWarning("DaWorldGlobe::Insert %s FAILED. %s sq '%s'",
				(const char*)Name().toLatin1(),
				(const char*)qa.lastError().text().toLatin1(),
				(const char*)sq.toLatin1());
}

// Update existing database record.
void DaWorldGlobe::Update(QSqlDatabase& db) const
{
	if(IsDead())
		return;

	AuAtomPos pos(Pos());
	AuPoint vLoc = pos.Translation();
	AuPoint vRot = pos.Rotation();

	QString sq("UPDATE a_WorldGlobe SET idp=?, locX=?, locY=?, locZ=?, rotX=?, rotY=?, rotZ=?, timeModified=?, "
			"timeTock=?, timeDeath=?, "
			"name=?, orbitRadius=?, "
			"captId=?, captName=?, claimedBy=?, claimLon=?, claimLat=?, claimId=?, claimName=?, claimTime=?, geoFeatures=?, "
			"dna=?, indSpec=?, village=?, fogOfWar=?, terrain=?");
	if(m_pFlora)
		sq += ", flora=?";
	if(m_pFauna)
		sq += ", fauna=?";
	sq += QString(" WHERE id=%1;").arg(Id().GetID());

	AuDbStmt qa(db);
	qa.prepare(sq);
	qa.addBindValue(pos.ParentId().GetID());
	qa.addBindValue(FuzzyClamp(vLoc.x));
	qa.addBindValue(FuzzyClamp(vLoc.y));
	qa.addBindValue(FuzzyClamp(vLoc.z));
	qa.addBindValue(FuzzyClamp(vRot.x));
	qa.addBindValue(FuzzyClamp(vRot.y));
	qa.addBindValue(FuzzyClamp(vRot.z));
	qa.addBindValue(ModifyTime().UTC());
	qa.addBindValue(TockTime().UTC());
	qa.addBindValue(DeathTime().UTC());

	// a_World fields
	qa.addBindValue(Name());
	qa.addBindValue(OrbitRadiusAu());	// Orbit radius can change when a moon is moved to an asteroid belt.

	// a_WorldLL fields
	qa.addBindValue(CaptId().GetID());
	qa.addBindValue(CaptName());
	qa.addBindValue(ClaimedByEmpire());
	qa.addBindValue(ClaimedAtLL().Longitude());
	qa.addBindValue(ClaimedAtLL().Latitude());
	qa.addBindValue(ClaimedByPersonId().GetID());
	qa.addBindValue(ClaimedByPersonName());
	qa.addBindValue(ClaimTime().UTC());
	{
		// Geological Features
		QByteArray ba;
		QDataStream out(&ba, QIODevice::WriteOnly);
		out.setVersion(QDataStream::Qt_4_1);
		LockGeologicalFeatures() >> out;
		UnlockGeologicalFeatures();
		qa.addBindValue(ba);
	}

	// a_WorldGlobe fields
	{
		// DNA of indigenous.
		QByteArray ba;
		qa.addBindValue(ba);	// Empty the old dna field.
		if(m_pSentient)
		{
			QDataStream out(&ba, QIODevice::WriteOnly);
			out.setVersion(QDataStream::Qt_5_7);
			out << *m_pSentient;
		}
		qa.addBindValue(ba);
	}

	{
		// Village(s)
		QByteArray ba;
		QDataStream out(&ba, QIODevice::WriteOnly);
		out.setVersion(QDataStream::Qt_4_1);

		quint8 count;	// In case we decide to have more than one village per planet.
		const AuVillage* village = LockVillage();
		if(village)
		{
			count = 1;
			out << count;
			out << *village;
		}
		else
		{
			count = 0;
			out << count;
		}
		UnlockVillage();

		qa.addBindValue(ba);
	}

	{
		// Fog of War
		QByteArray ba;
		QDataStream out(&ba, QIODevice::WriteOnly);
		out.setVersion(QDataStream::Qt_4_1);
		out << *m_FogOfWar;
		qa.addBindValue(ba);
	}

	{
		QByteArray ba;
		QDataStream out(&ba, QIODevice::WriteOnly);
		out.setVersion(QDataStream::Qt_4_1);
		out << m_TerrainFrequency;
		out << m_TerrainPersFactor;
		out << m_TerrainPersistence;
		out << m_TerrainXOff;
		out << m_TerrainYOff;
		out << m_TerrainWaterFactor;
		out << m_OrbitIndex;
		qa.addBindValue(ba);
	}

	// Flora
	if(m_pFlora)
	{
		QByteArray ba;
		QDataStream out(&ba, QIODevice::WriteOnly);
		out.setVersion(QDataStream::Qt_4_1);
		for(int rz=0; rz<ResourceZones(); rz++)
			m_pFlora[rz] >> out;
		out << m_tmFloraChange.UTC();
		QByteArray bac = qCompress(ba);                 // Compress the flora data and store it.
		qa.addBindValue(bac);
	}

	// Fauna
	if(m_pFauna)
	{
		const unsigned int uisize = m_pFauna->DataSize()*ResourceZones();
		QByteArray ba = qCompress(m_pFauna[0].Data(), uisize);
		qa.addBindValue(ba);
	}
	
	if(!qa.exec())
	{
		// Execution of the query failed. Report the error.
		QSqlError err = qa.lastError();
		qWarning("DaWorldGlobe::Update %d %s FAILED '%s' err '%s'.",
				Id().GetID(), (const char*)Name().toLatin1(), (const char*)sq.toLatin1(), (const char*)err.text().toLatin1());
	}
	else if(qa.numRowsAffected() == 0)
	{
		// Execution succeeded but did not affect any records.
		// This happens when an atom is created that gets transferred to another server before the INSERT query is ever posted.
		// On arrival to the destination server, all atoms are touched with SetModified so they'll get saved.
		//qDebug("DaWorldGlobe::Update %d %s affected NO records. Trying Insert instead.",
				//Id().GetID(), (const char*)Name().toAscii());
		Insert(db);
	}
}

// static
// Load all of these atoms whose parent is idParent.
// Returns 0 if 'idToLoad' == 0, which loads all atoms subordinate to 'aParent'.
// Returns address of loaded atom if 'idToLoad' != 0 and it is successfully
// loaded.
DaWorldGlobe* DaWorldGlobe::LoadSubatoms(AuEther& ether, QSqlDatabase& db, const AuId& parentId, 
		LOADSUBATOMS loadWhat, const AuId& idToLoad)
{
	QString sq;
	sq = QString("SELECT id,locX,locY,locZ,rotX,rotY,rotZ,timeCreate,timeModified,timeTock,timeDeath, "
			"name,orbitRadius,orbitZone, "
			"captId,captName,claimedBy,claimLon,claimLat,claimId,claimName,claimTime,geoFeatures, "
			"atmDensity,atmType,radius,dna,indSpec,fauna,flora,terrain,water,village,fogOfWar "
			"FROM a_WorldGlobe WHERE ");
	if(!idToLoad.IsNull())
		sq += QString("id=%1;").arg(idToLoad.GetID());
	else
		sq += QString("idp=%1;").arg(parentId.GetID());
	AuDbQuery qa(db);
	AuDbLoad::Exec(qa, sq, idToLoad.IsNull() ? parentId : AuId(), "a_worldglobe");
	while(qa.next())
	{
		DaWorldGlobe *pnu = new DaWorldGlobe;
		if(pnu)
		{
			// DaAtom values.
			int qv=0;	// query value index
			AuId id = AuId(qa.value(qv++).toUInt());
			pnu->SetId(id);
			double vx = qa.value(qv++).toDouble();
			double vy = qa.value(qv++).toDouble();
			double vz = qa.value(qv++).toDouble();
			double rx = qa.value(qv++).toDouble();
			double ry = qa.value(qv++).toDouble();
			double rz = qa.value(qv++).toDouble();
			AuAtomPos pos(parentId, vx,vy,vz, rx,ry,rz);
			pnu->SetPosAndOrient(pos);

			QDateTime tmCreated = qa.value(qv++).toDateTime();
			QDateTime tmModify = qa.value(qv++).toDateTime();
			QDateTime tmTocked = qa.value(qv++).toDateTime();
			QDateTime tmDeath = qa.value(qv++).toDateTime();
			tmCreated.setTimeSpec(Qt::UTC);
			tmModify.setTimeSpec(Qt::UTC);
			tmTocked.setTimeSpec(Qt::UTC);
			tmDeath.setTimeSpec(Qt::UTC);
			QDateTime now(QDateTime::currentDateTime());
			now.setTimeSpec(Qt::UTC);
			if(tmCreated > now)
				tmCreated = now;
			if(tmModify > now)
				tmModify = now;
			if(tmTocked > now)
				tmTocked = now;
			pnu->SetCreatedTime(tmCreated);
			pnu->SetModifyTime(tmModify);
			pnu->SetTockTime(tmTocked);
			pnu->SetDeathTime(tmDeath);

			// a_World fields
			pnu->SetName(qa.value(qv++).toString());
			pnu->SetOrbitRadiusAu(qa.value(qv++).toDouble());
			pnu->m_OrbitZone = (ORBITZONE)qa.value(qv++).toInt();

			// a_WorldLL fields
			AuId captId = AuId(qa.value(qv++).toUInt());
			QString captName = qa.value(qv++).toString();
			pnu->SetCapt(captId, captName);
			quint32 empireId = qa.value(qv++).toUInt();
			float clon = qa.value(qv++).toFloat();
			float clat = qa.value(qv++).toFloat();
			AuId claimId = AuId(qa.value(qv++).toUInt());
			QString claimName = qa.value(qv++).toString();
			QDateTime tmClaimed = qa.value(qv++).toDateTime();
			tmClaimed.setTimeSpec(Qt::UTC);
			if(tmClaimed > now)
				tmClaimed = now;
			pnu->SetClaim(empireId, AuGlobeLLF(clon, clat), claimId, claimName, tmClaimed);
			int qvi=qv++;
			if(!qa.value(qvi).isNull())
			{
				// Load geological features.
				QByteArray ba = qa.value(qvi).toByteArray();
				QDataStream in(ba);
				in.setVersion(QDataStream::Qt_4_1);
				AuGeologicalFeatures& geof = pnu->LockGeologicalFeaturesForWrite();
				geof << in;

				// Make sure no henges remain open after a reload.
				for(AuGeologicalFeatures::iterator gi = geof.begin(); gi != geof.end(); gi++)
				{
					AuGeoHenge* henge = dynamic_cast<AuGeoHenge*>(*gi);
					if(!henge)
						continue;

					// Activate my henge portal.
					henge->SetActive(false);
				}

				pnu->UnlockGeologicalFeatures();
			}

			// a_WorldGlobe fields
			pnu->m_byAtmDensity = qa.value(qv++).toInt();
			pnu->m_AtmType = (ATMTYPE)qa.value(qv++).toInt();
			pnu->m_Radius100km = qa.value(qv++).toInt();	// Radius needed for proper ResourceZones count.

			{
				// DNA of indigenous.
				QByteArray badna = qa.value(qv++).toByteArray();
				QByteArray badna4 = qa.value(qv++).toByteArray();
				if(!badna.isEmpty())
				{
					DhDNA dna(badna);
					pnu->m_pSentient = new AuSpecies(dna.Species());
				}
				else if(!badna4.isEmpty())
				{
					QDataStream in(badna4);
					in.setVersion(QDataStream::Qt_5_7);
					pnu->m_pSentient = new AuSpecies;
					in >> *pnu->m_pSentient;
				}
				if(pnu->m_pSentient && pnu->m_pSentient->IsNull())
				{
					delete pnu->m_pSentient;
					pnu->m_pSentient = 0;
				}
			}

			pnu->m_pFauna = 0;
			qvi=qv++;
			if(!qa.value(qvi).isNull())
			{
				// Fauna
				pnu->m_pFauna = new DePlanetFauna[pnu->ResourceZones()];
				const int uisize = pnu->m_pFauna->DataSize();
				QByteArray bau = qa.value(qvi).toByteArray();
				QByteArray ba;
				if(!bau.isEmpty())
					ba = AuUncompress(bau, __FILE__, __LINE__,id.StringId());
				if(uisize*pnu->ResourceZones() == ba.count())
				{
					for(int rz=0; rz<pnu->ResourceZones(); rz++)
						pnu->m_pFauna[rz].SetData(ba.begin() + rz*uisize);
				}
				else
				{
					qWarning() << "warning: DaWorldGlobe::LoadSubatoms" << *pnu << "fauna data size mismatch." << bau.count()
						<< "uncompressed to" << ba.count() << "instead of" << uisize*pnu->ResourceZones() << "creating new data";
					pnu->InitAnimalEncounterTable(g_Au.Dice());
				}
			}
			pnu->m_pFlora = 0;
			qvi=qv++;
			if(!qa.value(qvi).isNull())
			{
				// Flora
				QByteArray bac = qa.value(qvi).toByteArray();	// Load compressed byte array from blob.
				QByteArray ba;
				if(!bac.isEmpty())
					ba = AuUncompress(bac, __FILE__, __LINE__,id.StringId());
				if(!ba.isEmpty())
				{
					QDataStream in(ba);
					in.setVersion(QDataStream::Qt_4_1);
					pnu->m_pFlora = new DePlanetFlora[pnu->ResourceZones()];
					for(int rz=0; rz<pnu->ResourceZones(); rz++)
						pnu->m_pFlora[rz] << in;

					QDateTime tm;
					in >> tm;
					tm.setTimeSpec(Qt::UTC);
					pnu->m_tmFloraChange = tm;
				}
				else
					qWarning("ERROR - DaWorldGlobe::LoadSubatoms - %d %s Flora data error. %d bytes loaded",
						pnu->Id().GetID(), (const char*)pnu->Name().toLatin1(), ba.count());
			}
			qvi=qv++;
			if(!qa.value(qvi).isNull())
			{
				// Terrain
				QByteArray ba = qa.value(qvi).toByteArray();
				QDataStream in(ba);
				in.setVersion(QDataStream::Qt_4_1);

				in >> pnu->m_TerrainFrequency;
				in >> pnu->m_TerrainPersFactor;
				in >> pnu->m_TerrainPersistence;
				in >> pnu->m_TerrainXOff;
				in >> pnu->m_TerrainYOff;
				in >> pnu->m_TerrainWaterFactor;
				in >> pnu->m_OrbitIndex;
			}
			pnu->m_byWater = qa.value(qv++).toInt();

			qvi=qv++;
			if(!qa.value(qvi).isNull())
			{
				// Village(s)
				QByteArray ba = qa.value(qvi).toByteArray();
				QDataStream in(ba);
				in.setVersion(QDataStream::Qt_4_1);

				quint8 count;
				in >> count;
				if(count)
				{
					AuVillage village;
					in >> village;
					pnu->SetVillage(village);
				}
			}

			qvi=qv++;
			if(!qa.value(qvi).isNull())
			{
				// Fog of war
				QByteArray ba = qa.value(qvi).toByteArray();
				QDataStream in(ba);
				in.setVersion(QDataStream::Qt_4_1);

				AuFogOfWar fow;
				in >> fow;
				pnu->SetFogOfWar(fow);
			}

			pnu->ConnectSignals();
			ether.AddAtom(pnu);
			pnu->SetNormal();	// New atom is ready for normal thread processing. This must be done before loading subatoms.

			// Load subatoms of the nu atom AFTER adding it to its pnu parent.
			// We never get here if we're the SceneMaster.
			// The SceneManager needs planets and moons.
			if((loadWhat & LOAD_Moons) == LOAD_Moons)
			{
				DaWorldGlobe::LoadSubatoms(ether, db, pnu->Id(), loadWhat);			// Moons
				DaWorldRing::LoadSubatoms(ether, db, pnu->Id(), loadWhat);			// Rings
			}
			if(loadWhat & LOAD_GamePieces)
			{
				pnu->SetEnclosureNotReady();

				DaAsteroid::LoadSubatoms(ether, db, pnu->Id());
				DaBd::LoadSubatoms(ether, db, pnu->Id());
				DaSc::LoadSubatoms(ether, db, pnu->Id());
				DaVehicle::LoadSubatoms(ether, db, pnu->Id());
				DaPerson::LoadSubatoms(ether, db, pnu->Id());
				DaAnimal::LoadSubatoms(ether, db, pnu->Id());
				DaItem::LoadSubatoms(ether, db, pnu->Id());
				DaDesigner::LoadSubatoms(ether, db, pnu->Id());
				DaArena::LoadSubatoms(ether, db, pnu->Id());
				DaNpc::LoadSubatoms(ether, db, pnu->Id());

				pnu->m_BdBits = 0x80 | 0x20 | 0x08;
				pnu->JurisdictionUpdate();
				pnu->UpdateRoadMap();
				pnu->UpdateIrrigationCache();
				pnu->CitizenSupplierUpdate();
				pnu->TroopSupplierUpdate();
				pnu->SendBdFacilities();	// Notify master server of bd cities and their facilities.
				pnu->InvalidateEnclosureCache();
			}
		}
		if(!idToLoad.IsNull())
			return pnu;
	}
	return 0;
}

double DaWorldGlobe::UndevelopedVirginTerrainAltitudeMSL(const AuGlobeLL& ll) const
{
	// Determine the altitude of the terrain due to geology.
	double altMSL = GeologicalTerrainAltitudeMSL(ll);

	// Adjust altitude for geological features.
	altMSL = LockGeologicalFeatures().AdjustAltMSLUndeveloped(*this, ll, altMSL);
	UnlockGeologicalFeatures();
	if(OrbitZone() == OZONE_Penumbral && altMSL < s_PenumbralIceMSL)
		altMSL = s_PenumbralIceMSL;
	return altMSL;
}

double DaWorldGlobe::VirginTerrainAltitudeMSL(const AuGlobeLL& ll, WORLDTEX_TYPE& pavementType, AuTime& newest) const
{
	// Determine the altitude of the terrain due to geology.
	double altMSL = GeologicalTerrainAltitudeMSL(ll);

	// Adjust altitude for geological features.
	pavementType = WORLDTEX_Count;
	altMSL = LockGeologicalFeatures().AdjustAltMSL(*this, ll, altMSL, pavementType, newest);
	UnlockGeologicalFeatures();
	if(OrbitZone() == OZONE_Penumbral && altMSL < s_PenumbralIceMSL)
		altMSL = s_PenumbralIceMSL;
	return altMSL;
}

double DaWorldGlobe::VirginTerrainAltitudeMSL(const AuGlobeLL& ll, bool& hideRocks, int& hideGrass, bool& hideShrubs,
		bool& hideTrees, WORLDTEX_TYPE& pavementType, AuTime& newest) const
{
	// Native terrain is textured according to terrain altitude.
	hideRocks = false;
	hideGrass = 0;
	hideShrubs = false;
	hideTrees = false;
	pavementType = WORLDTEX_Count;

	// Determine the altitude of the terrain due to geology.
	double altMSL = GeologicalTerrainAltitudeMSL(ll);

	// Adjust altitude for geological features.
	altMSL = LockGeologicalFeatures().AdjustAltMSL(*this, ll, altMSL, hideRocks, hideGrass, hideShrubs, hideTrees, pavementType,
			newest);
	UnlockGeologicalFeatures();
	if(OrbitZone() == OZONE_Penumbral && altMSL < s_PenumbralIceMSL)
		altMSL = s_PenumbralIceMSL;
	return altMSL;
}

double DaWorldGlobe::GeologicalTerrainAltitudeMSL(const AuGlobeLL& ll) const
{
	m_GlobeLock.lockForRead();
	int customTag = AuCustomWorlds::TagOf(m_TerrainWaterFactor);
	const AuCustomWorld* custom = customTag ? AuCustomWorlds::ByTag(customTag) : 0;
	const AuTerrainGen::Params& gen = m_TerrainGenCache.Get(m_TerrainXOff, m_TerrainYOff, m_TerrainFrequency,
			m_TerrainPersistence, m_Radius100km, m_byWater, 0, custom ? custom->m_Style : -1);
	m_GlobeLock.unlock();
	double alt = AuTerrainGen::AltitudeFactor(gen, ll.Latitude(), ll.Longitude()) * TreeLineMSL();
	if(custom && custom->HasHeightmap())
		return custom->HeightmapM(ll.Latitude(), ll.Longitude())*FeetPerMeter() + alt*custom->m_Detail;
	return alt;
}

// Returns the GL texture id for a given terrain patch.
GLuint DaWorldGlobe::FloraTexture(int resourceZone) const
{
	if(m_pFlora)
		return m_pFlora[resourceZone].Texture();
	return 0;
}

// Calculate sea level temperature in kelvin at a given long/lat.
// This does not account for altitude. The effect of altitude must be applied to the
// result of this calculation. See AuWeather::TemperatureAt.
float DaWorldGlobe::SeaLevelTempAt(const AuGlobeLLF& longLat, float solarOrbitRadius, float sunLightAtten) const
{
	// Insure longitude and latitude are within valid ranges we're looking for.
	float fy = longLat.Latitude();
	// We can wrap longitude (fx) to be within the range 0 <= fx < PI*2
	float fx = longLat.Longitude();
	while(fx >= PIf*2)
		fx -= PIf*2;
	while(fx < 0)
		fx += PIf*2;

	// Estimate the equatorial temperature based on solar intensity and atmosphere
	// density. Intensity is 1 in the habitable zone.
	// Earth maximum is around 50 degrees celsius; Earth actually lessens slightly at
	// the equator to about 40 degrees C due to the increased cooling due to increased
	// rainfall. We'll just call the maximum 45 and split the difference.
	float equatorTemp = 273.f + 20.f + 40.f * MSLAtmosphereDensity();	// Nominal equator temp in kelvin.
	switch(OrbitZone())
	{
	case OZONE_Inferno:
	case OZONE_Frigid:
	case OZONE_Penumbral:
		// Determine solar intensity at this orbit range. Intensity will be 1 in the
		// habitable zone. This gives us a way to attenuate the equatorial temperature.
		equatorTemp /= (sunLightAtten * solarOrbitRadius * solarOrbitRadius);
		break;
	case OZONE_Inner:
		// Inner zone is a few degrees hotter than the Habitable zone.
		// Using the solar intensity calc produces too hot of temperatures.
		// This gives us a nice muggy planet without incinerating all life.
		equatorTemp += 15;
		break;
	case OZONE_Habitable:
	case OZONE_DeepSpace:
		// Use the nominal equator temperature that we already calculated.
		break;
	case OZONE_Outer:
		// Outer zone is a few degrees colder than the Habitable zone.
		// Using the solar intensity calc produces too cold of temperatures.
		// This gives us a nice cold planet without freezing all life.
		equatorTemp -= 20;
		break;
	}

	// Min pole temperature is moderated by atmosphere density.
	// We consider Earth to be about 70% atmosphere density.
	// This calc results in Earth pole temp of about 223 kelvin = -50C = -58F, which is
	// just about right. Lowest recorded Earth temperature was -90C.
	float poleTemp = equatorTemp * MSLAtmosphereDensity();

	// Adjust the temp for latitude.
	float tempRange = equatorTemp - poleTemp;
	float cfy = cosf(fy);
	float seaLevelTemp = poleTemp + cfy * tempRange;

	// Return the sea level temperature in Kelvin. The actual ground level might
	// be higher. This calculation doesn't account for altitude.
	return seaLevelTemp;
}

// Locate a spawn location near 'startLoc' for a ship with id 'shipId' that has a rough radius of 'shipRadius'.
AuPoint DaWorldGlobe::FindOrbitSpawnLoc(const AuPoint& startLoc, const AuId& spawnShipId, double spawnShipRadius,
		double orbitAlt, bool avoidCreatures) const
{
	// Insure requested spawn location is at the proper altitude.
	AuPoint startLocAlt(startLoc);
	startLocAlt.Unit(orbitAlt);

	// Move around the globe until we find a spot that is far enough from the station and other vessels.
	AuPoint spawnAt(startLocAlt);							// Start location relative to the planet or ringworld.
	const double circumference = spawnAt.Length() * 2 * PI;	// Length of spawnAt vector is arc radius.
	const double segs = circumference / (100. * FeetPerMeter());	// Number of 100m arc segments.
	const double segAng = (PI*2) / segs;					// Angle per arc segment to move 100m.
	const double mindist = spawnShipRadius*2;				// min dist required from existing atoms when the ship spawns
	int tries = 100;										// Prevent infinite loop. Could happen near pole.
	while(ClosestShipInOrbit(spawnAt, spawnShipId, avoidCreatures) < mindist && tries)
	{
		spawnAt = spawnAt.RotateZ(segAng);
		tries--;
	}
	if(tries)
		return spawnAt;	// Found a spawn location.

	// Failed to find a clear spawn location rotating around Z; try again rotating around Y.
	spawnAt = startLocAlt;									// Start location relative to the planet or ringworld.
	tries = 100;											// Prevent infinite loop. Could happen near pole.
	while(ClosestShipInOrbit(spawnAt, spawnShipId, avoidCreatures) < mindist && tries)
	{
		spawnAt = spawnAt.RotateY(segAng);
		tries--;
	}
	if(tries)
		return spawnAt;	// Found a spawn location.

	// Failed to find a clear spawn location rotating around Z and Y; try again rotating around X.
	spawnAt = startLocAlt;									// Start location relative to the planet or ringworld.
	tries = 100;											// Prevent infinite loop. Could happen near pole.
	while(ClosestShipInOrbit(spawnAt, spawnShipId, avoidCreatures) < mindist && tries)
	{
		spawnAt = spawnAt.RotateX(segAng);
		tries--;
	}
	if(tries)
		return spawnAt;	// Found a spawn location.

	// This is highly unlikely but we must not fail.
	// Recursively call this function, moving up 1000' per call, until we find a spot.
	qWarning("DaWorldGlobe::FindOrbitSpawnLoc %d %s could not find a spawn location in 300 tries at %g' alt, moving up.",
			Id().GetID(), (const char*)Name().toLatin1(), orbitAlt);
	return FindOrbitSpawnLoc(startLoc, spawnShipId, spawnShipRadius, orbitAlt + 1000, avoidCreatures);
}

void DaWorldGlobe::FindStartupResources(int& eludium, int& lumenite)
{
	// Check each resource zone on this planet for the resources.
	AuZoneResource res;
	for(int rz=0; rz<ResourceZones(); rz++)
	{
		QueryNaturalResources(res, rz);
		eludium += res.m_Eludium;
		lumenite += res.m_Lumenite;
	}

	DaAtomList subs;
	ListNormalSubatoms(subs);
	for(DaAtomList::const_iterator it = subs.cbegin(); it != subs.cend(); it++)
	{
		DaAtom* pAtom = *it;
		DaWorldGlobe* pPlanet = dynamic_cast<DaWorldGlobe*>(pAtom);
		if(pPlanet)
		{
			// Found a moon.
			pPlanet->FindStartupResources(eludium, lumenite);
		}
	}
}

void DaWorldGlobe::CreateFloraTextures(AuGLEffects& re, int resourceZone)
{
	Q_ASSERT(m_pFlora);											// Caller insured this to be true.
	Q_ASSERT(!m_pFlora[resourceZone].Texture());				// Caller already checked this for us.
	if(g_Au.NewFlora())
	{
		AuPlantJobs& pj = GetPlantJobs(m_PlantJobs);
		AuPlantStats& st = AuPlantStats::Get();
		pj.DropTextures(re, false);
		AuFloraTexJob* job = pj.m_TexJobs.value(resourceZone);
		if(!job)
		{
			if(!pj.MayStart(resourceZone))
				return;
			job = new AuFloraTexJob(m_pFlora[resourceZone], GenSeed(), resourceZone, m_tmFloraChange, false);
			pj.m_TexJobs.insert(resourceZone, job);
			pj.Start(job, AuPlantJobs::TexturePriority);
			st.texStarted++;
			return;
		}
		if(!job->m_Done.loadAcquire())
			return;
		if(job->m_Failed)
		{
			pj.m_TexJobs.remove(resourceZone);
			delete job;
			pj.Failed(resourceZone);
			return;
		}
		if(job->m_Loaded)
		{
			int bandRows = MAX((1 << 20) / (job->m_Width * 4), 1);
			while(job->m_Row < job->m_Height && AuGLModelMaker::UploadAllowed())
			{
				QElapsedTimer band;
				band.start();
				GLint bound = 0, align = 4;
				re.glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
				re.glGetIntegerv(GL_UNPACK_ALIGNMENT, &align);
				if(!job->m_Tex)
				{
					re.glGenTextures(1, &job->m_Tex);
					re.glBindTexture(GL_TEXTURE_2D, job->m_Tex);
					re.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
					re.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
					re.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, job->m_Width, job->m_Height, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
				}
				else
					re.glBindTexture(GL_TEXTURE_2D, job->m_Tex);
				re.glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
				int rows = MIN(bandRows, job->m_Height - job->m_Row);
				re.glTexSubImage2D(GL_TEXTURE_2D, 0, 0, job->m_Row, job->m_Width, rows, GL_RGBA, GL_UNSIGNED_BYTE,
						job->m_Rgba.constData() + (size_t)job->m_Row * job->m_Width * 4);
				re.glPixelStorei(GL_UNPACK_ALIGNMENT, align);
				re.glBindTexture(GL_TEXTURE_2D, bound);
				job->m_Row += rows;
				qint64 ns = band.nsecsElapsed();
				AuGLModelMaker::UploadDone(ns);
				AuPerfTimers::AddDetail(AuPerfTimers::CD_FloraTexture, ns);
				st.texBands++;
				st.texNs += ns;
			}
			if(job->m_Row < job->m_Height)
				return;
			m_pFlora[resourceZone].AdoptPainted(job->m_Flora, GenSeed());
			m_pFlora[resourceZone].SetTexture(job->m_Tex);
			pj.m_OwnedTex.append(job->m_Tex);
			pj.m_TexJobs.remove(resourceZone);
			delete job;
			st.texDone++;
			return;
		}
		pj.m_TexJobs.remove(resourceZone);
		delete job;
		st.texMissed++;
	}
	AuCpuDetailScope cpuFloraTexture(AuPerfTimers::CD_FloraTexture);
	//qDebug("DaWorldGlobe::CreateFloraTextures %d %s creating flora textures for zone %d", Id().GetID(),
			//(const char*)Name().toAscii(), resourceZone);
	m_pFlora[resourceZone].CreateDeviceObjects(re, Id(), GenSeed(), resourceZone, m_tmFloraChange);
	//qDebug("DaWorldGlobe::CreateFloraTextures %d %s creating flora textures for zone %d done", Id().GetID(),
			//(const char*)Name().toAscii(), resourceZone);
}

void DaWorldGlobe::CopyFlora(const DePlanetFlora* flora)
{
	m_GlobeLock.lockForWrite();
	if(m_pFlora)
		for(int rz=0; rz<ResourceZones(); rz++)
			m_pFlora[rz] = flora[rz];
	m_GlobeLock.unlock();
}

DaAtom* DaWorldGlobe::SightTarget(const DaAtom* sightingAtom, const AuPoint& eyeLoc, const AuMatrix4x4 &tModel, DaAtom* pBest,
		AuPoint& sightedLoc, unsigned int& sightedPart, bool& sightedShield, AuPoint* sightedSurfaceNormal) const
{
	if(dynamic_cast<const DaPerson*>(sightingAtom) && IsCachedSightTarget(eyeLoc, sightedLoc))
	{
		bool detailsOk;
		AuPoint sightLoc;
		if(!CachedSightTarget(detailsOk, sightLoc))
			return pBest;
		if(detailsOk)
		{
			pBest = (DaAtom*)this;								// Must cast me to non-const.
			sightedLoc = sightLoc;
			sightedShield = false;
			if(sightedSurfaceNormal)
				*sightedSurfaceNormal = AuPoint(0,0);
		}
	}
	else
	{
		// Test the segment to see if it enters the zone of control of this world.
		// Spherical bodies can be tested readily to see if the segment passes within their zone of control.
		// A miss means we can ignore subatoms too.
		double zoneOfControl = ZoneRadius();
		AuSphere sphere(tModel.Project(AuPoint(0,0)), zoneOfControl);
		AuPoint hit1, hit2;
		AuPoint sightLoc(sightedLoc);
		int isect = sphere.Intersect(eyeLoc, sightLoc, hit1, hit2);
		if(!isect)
		{
			SetCachedSightTarget(eyeLoc, sightedLoc, isect, false, AuPoint(0,0));
			return pBest;									// The segment does not enter the zone of control of this world.
		}

		// The rough test passed, we need to get more detailed.
		if(SightTargetDetails(eyeLoc, tModel, sightLoc, sightedPart, sightedShield) && sightLoc.Length2() < sightedLoc.Length2())
		{
			SetCachedSightTarget(eyeLoc, sightedLoc, isect, true, sightLoc);
			pBest = (DaAtom*)this;								// Must cast me to non-const.
			sightedLoc = sightLoc;
			if(sightedSurfaceNormal)
				*sightedSurfaceNormal = AuPoint(0,0);
		}
		else
			SetCachedSightTarget(eyeLoc, sightedLoc, isect, false, AuPoint(0,0));
	}

	// Base class performs a recursive search.
	return DaWorldSphere::SightTarget(sightingAtom, eyeLoc, tModel, pBest, sightedLoc, sightedPart, sightedShield,
			sightedSurfaceNormal);
}

bool DaWorldGlobe::IsSightTarget(const DaAtom* /*toWho*/) const
{
	return true;
}

// Returns true if all the flags in all the cities on this planet are controlled by the 'empireId' and if none of those
// cities is an occupied city.
int DaWorldGlobe::OkToRename(quint32 empireId) const
{
	if(!HasSubatoms())
		return 1;

	// Check all cities. All flags of all cities must belong to 'empireId' and no city may be occupied.
	bool anyCityOfEmpire = false;
	DaAtomList subs;
	ListNormalSubatoms(subs);
	for(DaAtomList::const_iterator it = subs.cbegin(); it != subs.cend(); it++)
	{
		const DaBd* city = dynamic_cast<const DaBd*>(*it);
		if(!city)
			continue;
		if(city->IndustryId() != IID_Capitol && city->IndustryId() != IID_BaseHeadquarters)
			continue;
		if(city->EmpireId() != empireId)
			return 3;										// Any flag controlled by a different empire prevents rename.

		// We have found one city that enables rename of the planet.
		anyCityOfEmpire = true;
	}

	// If we get here, we need to have found a city of the empire to enable rename.
	return anyCityOfEmpire ? 0 : 1;
}

/*
// Create the distant model.
void DaWorldGlobe::CreateNearGlobeVAO()
{
	//qDebug() << "DaWorldGlobe::CreateNearGlobeVAO" << Id() << Name() << "started";
	QList<AuGlobeTriTexNShine> tris;			// Triangles that make up this model.
	CreateNearGlobeSurfaceTriangles(tris);

	// Store count of triangles in the far globe vertex array object. This value is needed when displaying the VAO.
	GLuint vertices = tris.count()*3;

	// Copy surface triangles into gl array buffers.
	GLfloat* globePos = new GLfloat[vertices*3];				// vertices for triangles that make up the model.
	GLfloat* globeN = new GLfloat[vertices*3];					// normals for vertices that make up the model.
	GLfloat* globeTex = new GLfloat[vertices*3];				// texture coords and shininess

	unsigned int globePosIdx = 0;
	unsigned int globeNIdx = 0;
	unsigned int globeTexIdx = 0;
	for(QList<AuGlobeTriTexNShine>::const_iterator vi = tris.cbegin(); vi != tris.cend(); vi++)
	{
		globePos[globePosIdx++] = (float)(*vi).m_Vert0.m_Loc.x;
		globePos[globePosIdx++] = (float)(*vi).m_Vert0.m_Loc.y;
		globePos[globePosIdx++] = (float)(*vi).m_Vert0.m_Loc.z;

		globeN[globeNIdx++] = (float)(*vi).m_Vert0.m_N.x;
		globeN[globeNIdx++] = (float)(*vi).m_Vert0.m_N.y;
		globeN[globeNIdx++] = (float)(*vi).m_Vert0.m_N.z;

		globeTex[globeTexIdx++] = (*vi).m_Vert0.m_TexCoord.x();
		globeTex[globeTexIdx++] = (*vi).m_Vert0.m_TexCoord.y();
		globeTex[globeTexIdx++] = (*vi).m_Vert0.m_Shininess;

		globePos[globePosIdx++] = (float)(*vi).m_Vert1.m_Loc.x;
		globePos[globePosIdx++] = (float)(*vi).m_Vert1.m_Loc.y;
		globePos[globePosIdx++] = (float)(*vi).m_Vert1.m_Loc.z;

		globeN[globeNIdx++] = (float)(*vi).m_Vert1.m_N.x;
		globeN[globeNIdx++] = (float)(*vi).m_Vert1.m_N.y;
		globeN[globeNIdx++] = (float)(*vi).m_Vert1.m_N.z;

		globeTex[globeTexIdx++] = (*vi).m_Vert1.m_TexCoord.x();
		globeTex[globeTexIdx++] = (*vi).m_Vert1.m_TexCoord.y();
		globeTex[globeTexIdx++] = (*vi).m_Vert1.m_Shininess;

		globePos[globePosIdx++] = (float)(*vi).m_Vert2.m_Loc.x;
		globePos[globePosIdx++] = (float)(*vi).m_Vert2.m_Loc.y;
		globePos[globePosIdx++] = (float)(*vi).m_Vert2.m_Loc.z;

		globeN[globeNIdx++] = (float)(*vi).m_Vert2.m_N.x;
		globeN[globeNIdx++] = (float)(*vi).m_Vert2.m_N.y;
		globeN[globeNIdx++] = (float)(*vi).m_Vert2.m_N.z;

		globeTex[globeTexIdx++] = (*vi).m_Vert2.m_TexCoord.x();
		globeTex[globeTexIdx++] = (*vi).m_Vert2.m_TexCoord.y();
		globeTex[globeTexIdx++] = (*vi).m_Vert2.m_Shininess;
	}

	// Generate vertex array(s) for this object. We only need one.
	m_NearGlobe.CreateGL(vertices, 3);

	// Select vertex array to construct.
	m_NearGlobe.SelectGL();

	// bind buffer for vertices and copy data into buffer.
	GLf.glBindBuffer(GL_ARRAY_BUFFER, m_NearGlobe.Buffer(0));
	GLf.glBufferData(GL_ARRAY_BUFFER, globePosIdx*sizeof(GLfloat), globePos, GL_STATIC_DRAW);
	GLf.glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);		// Describe the data in the buffer.

	// bind buffer for normals and copy data into buffer.
	GLf.glBindBuffer(GL_ARRAY_BUFFER, m_NearGlobe.Buffer(1));
	GLf.glBufferData(GL_ARRAY_BUFFER, globeNIdx*sizeof(GLfloat), globeN, GL_STATIC_DRAW);
	GLf.glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 0, 0);		// Describe the data in the buffer.

	// bind buffer for tex coordinates and shininess and copy data into buffer.
	GLf.glBindBuffer(GL_ARRAY_BUFFER, m_NearGlobe.Buffer(2));
	GLf.glBufferData(GL_ARRAY_BUFFER, globeTexIdx*sizeof(GLfloat), globeTex, GL_STATIC_DRAW);
	GLf.glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, 0, 0);		// Describe the data in the buffer.

	GLf.glBindBuffer(GL_ARRAY_BUFFER, 0);

	// Disable the vertex array object.
	re.glBindVertexArray(0);

	delete [] globePos;
	delete [] globeN;
	delete [] globeTex;
	//qDebug() << "DaWorldGlobe::CreateNearGlobeVAO" << Id() << Name() << "created" << tris.count() << "triangles";
}
*/

void DaWorldGlobe::CreateAtTerrainSurfaceTriangle(QList<AuGlobeTriAltVegNPave>& tris, const AuGlobeLL& ll0, const AuGlobeLL& ll1,
		const AuGlobeLL& ll2, QMap<AuGlobeLL, AuGlobeTerrainAltInfo>& terAltInfo) const
{
	int texreps = SeaLevelEquatorDivisions() * TERRAIN_TEXTURE_REPS;

	// Wrap texture properly at the seam.
	float ll0long = ll0.Longitude();
	if(FuzzyEquals((float)ll0.Longitude(), -PIf) && (ll1.Longitude() > 0 || ll2.Longitude() > 0))
		ll0long = PIf;
	float ll1long = ll1.Longitude();
	if(FuzzyEquals((float)ll1.Longitude(), -PIf) && (ll0.Longitude() > 0 || ll2.Longitude() > 0))
		ll1long = PIf;
	float ll2long = ll2.Longitude();
	if(FuzzyEquals((float)ll2.Longitude(), -PIf) && (ll0.Longitude() > 0 || ll1.Longitude() > 0))
		ll2long = PIf;

	// Calculate triangle vertex altitudes above the center of the globe.
	// Pavement type is the TERTEX tile index as a single linear value from 0..1.
	bool hideRocks, hideShrubs, hideTrees;
	COMMODITYID farmShrub, orchardTree;
	double farmShrubMSL, orchardTreeMSL;
	QMap<AuGlobeLL, AuGlobeTerrainAltInfo>::iterator ti0 = terAltInfo.find(ll0);
	if(ti0 == terAltInfo.end())
	{
		AuGlobeTerrainAltInfo t;
		t.m_TerAltMSL = TerrainAltitudeMSLPave(ll0, hideRocks, t.m_HideGrass, hideShrubs, hideTrees, t.m_PavementType, farmShrub,
				farmShrubMSL, orchardTree, orchardTreeMSL);
		t.m_CityAmbience = CityAmbientLight(ll0.ToLLF(), t.m_PavementType);
		int inEnclosure = InEnclosure(ll0, t.m_TerAltMSL);
		if(inEnclosure < 0)
			inEnclosure = 0;
		t.m_TerCoord = GetTerrainLocation(ll0, -2./12.);
		t.m_TerNormal = TerrainNormal(t.m_TerCoord);
		int irrigated = IsIrrigated(ll0);

		// Calculate vegetation density.
		if(t.m_HideGrass == 1)
			t.m_Veg = 0;	// No grass at all.
		else if(t.m_HideGrass == 3)
			t.m_Veg = 100;	// Grassy lawn.
		else if(t.m_TerAltMSL < 0 && inEnclosure != 2)
			t.m_Veg = 0;
		else
			t.m_Veg = VegetationAt(ll0, t.m_TerAltMSL, inEnclosure, irrigated);

		// Calculate snow due to polar caps and mountain peaks.
		// Do not put snow on pavement that is used on roads and around buildings. This allows snow in other "paved" areas such as
		// yards and farmland.
		t.m_Snow = (t.m_PavementType <= WORLDTEX_CobblestoneLight) ? 0 : SnowCoverage(t.m_TerAltMSL, ll0.Latitude(), inEnclosure);
		t.m_TerTex.setX((ll0long)/(PIf*2) * texreps * cosf(ll0.Latitude()));
		t.m_TerTex.setY((ll0.Latitude() + PIf/2)/PIf * texreps);
		ti0 = terAltInfo.insert(ll0, t);
	}
	else
	{
		(*ti0).m_TerTex.setX((ll0long)/(PIf*2) * texreps * cosf(ll0.Latitude()));
	}
	
	QMap<AuGlobeLL, AuGlobeTerrainAltInfo>::iterator ti1 = terAltInfo.find(ll1);
	if(ti1 == terAltInfo.end())
	{
		AuGlobeTerrainAltInfo t;
		t.m_TerAltMSL = TerrainAltitudeMSLPave(ll1, hideRocks, t.m_HideGrass, hideShrubs, hideTrees, t.m_PavementType, farmShrub,
				farmShrubMSL, orchardTree, orchardTreeMSL);
		t.m_CityAmbience = CityAmbientLight(ll1.ToLLF(), t.m_PavementType);
		int inEnclosure = InEnclosure(ll1, t.m_TerAltMSL);
		if(inEnclosure < 0)
			inEnclosure = 0;
		t.m_TerCoord = GetTerrainLocation(ll1, -2./12.);
		t.m_TerNormal = TerrainNormal(t.m_TerCoord);
		int irrigated = IsIrrigated(ll1);

		// Calculate vegetation density.
		if(t.m_HideGrass == 1)
			t.m_Veg = 0;	// No grass at all.
		else if(t.m_HideGrass == 3)
			t.m_Veg = 100;	// Grassy lawn.
		else if(t.m_TerAltMSL < 0 && inEnclosure != 2)
			t.m_Veg = 0;
		else
			t.m_Veg = VegetationAt(ll1, t.m_TerAltMSL, inEnclosure, irrigated);

		// Calculate snow due to polar caps and mountain peaks.
		// Do not put snow on pavement that is used on roads and around buildings. This allows snow in other "paved" areas such as
		// yards and farmland.
		t.m_Snow = (t.m_PavementType <= WORLDTEX_CobblestoneLight) ? 0 : SnowCoverage(t.m_TerAltMSL, ll1.Latitude(), inEnclosure);
		t.m_TerTex.setX((ll1long)/(PIf*2) * texreps * cosf(ll1.Latitude()));
		t.m_TerTex.setY((ll1.Latitude() + PIf/2)/PIf * texreps);
		ti1 = terAltInfo.insert(ll1, t);
	}
	else
	{
		(*ti1).m_TerTex.setX((ll1long)/(PIf*2) * texreps * cosf(ll1.Latitude()));
	}
	
	QMap<AuGlobeLL, AuGlobeTerrainAltInfo>::iterator ti2 = terAltInfo.find(ll2);
	if(ti2 == terAltInfo.end())
	{
		AuGlobeTerrainAltInfo t;
		t.m_TerAltMSL = TerrainAltitudeMSLPave(ll2, hideRocks, t.m_HideGrass, hideShrubs, hideTrees, t.m_PavementType, farmShrub,
				farmShrubMSL, orchardTree, orchardTreeMSL);
		t.m_CityAmbience = CityAmbientLight(ll2.ToLLF(), t.m_PavementType);
		int inEnclosure = InEnclosure(ll2, t.m_TerAltMSL);
		if(inEnclosure < 0)
			inEnclosure = 0;
		t.m_TerCoord = GetTerrainLocation(ll2, -2./12.);
		t.m_TerNormal = TerrainNormal(t.m_TerCoord);
		int irrigated = IsIrrigated(ll2);

		// Calculate vegetation density.
		if(t.m_HideGrass == 1)
			t.m_Veg = 0;	// No grass at all.
		else if(t.m_HideGrass == 3)
			t.m_Veg = 100;	// Grassy lawn.
		else if(t.m_TerAltMSL < 0 && inEnclosure != 2)
			t.m_Veg = 0;
		else
			t.m_Veg = VegetationAt(ll2, t.m_TerAltMSL, inEnclosure, irrigated);

		// Calculate snow due to polar caps and mountain peaks.
		// Do not put snow on pavement that is used on roads and around buildings. This allows snow in other "paved" areas such as
		// yards and farmland.
		t.m_Snow = (t.m_PavementType <= WORLDTEX_CobblestoneLight) ? 0 : SnowCoverage(t.m_TerAltMSL, ll2.Latitude(), inEnclosure);
		t.m_TerTex.setX((ll2long)/(PIf*2) * texreps * cosf(ll2.Latitude()));
		t.m_TerTex.setY((ll2.Latitude() + PIf/2)/PIf * texreps);
		ti2 = terAltInfo.insert(ll2, t);
	}
	else
	{
		(*ti2).m_TerTex.setX((ll2long)/(PIf*2) * texreps * cosf(ll2.Latitude()));
	}

	// Pavement coverage fades off to the vertexes with no pavement.
	float paveCover0 = ((*ti0).m_PavementType == WORLDTEX_Count) ? 0 : 1;
	float paveCover1 = ((*ti1).m_PavementType == WORLDTEX_Count) ? 0 : 1;
	float paveCover2 = ((*ti2).m_PavementType == WORLDTEX_Count) ? 0 : 1;

	// We have to select only one of the pave values and use it for every vertex.
	// Prefer the lowest numbered pavement type to look more consistent when different types areas collide.
	float paveType;
	if((*ti0).m_PavementType == WORLDTEX_Count && (*ti1).m_PavementType == WORLDTEX_Count &&
			(*ti2).m_PavementType == WORLDTEX_Count)
		paveType = 0;					// No pavement at all.
	else
	{
		// Select the lowest numbered pavement type for consistency. This also avoids the one(s) that are WORLDTEX_Count.
		if((*ti0).m_PavementType < (*ti1).m_PavementType && (*ti0).m_PavementType < (*ti2).m_PavementType)
			paveType = (float)(*ti0).m_PavementType / 7.f;
		else if((*ti1).m_PavementType < (*ti2).m_PavementType)
			paveType = (float)(*ti1).m_PavementType / 7.f;
		else
			paveType = (float)(*ti2).m_PavementType / 7.f;
	}

	// Construct a terrain triangle.
	AuGlobeTriAltVegNPave tri;
	tri.m_Vert0 = AuGlobeVertAltVegNPave((*ti0).m_TerCoord, (*ti0).m_TerTex, SeaLevelRadius() + (*ti0).m_TerAltMSL, (*ti0).m_Snow,
			(*ti0).m_Veg, (*ti0).m_TerNormal, paveCover0, paveType, (*ti0).m_CityAmbience);
	tri.m_Vert1 = AuGlobeVertAltVegNPave((*ti1).m_TerCoord, (*ti1).m_TerTex, SeaLevelRadius() + (*ti1).m_TerAltMSL, (*ti1).m_Snow,
			(*ti1).m_Veg, (*ti1).m_TerNormal, paveCover1, paveType, (*ti1).m_CityAmbience);
	tri.m_Vert2 = AuGlobeVertAltVegNPave((*ti2).m_TerCoord, (*ti2).m_TerTex, SeaLevelRadius() + (*ti2).m_TerAltMSL, (*ti2).m_Snow,
			(*ti2).m_Veg, (*ti2).m_TerNormal, paveCover2, paveType, (*ti2).m_CityAmbience);
	if(RoadNetHidesTerrainTri(ll0, ll1, ll2, (*ti0).m_TerAltMSL, (*ti1).m_TerAltMSL, (*ti2).m_TerAltMSL))
		return;
	tris.append(tri);
}

int DaWorldGlobe::CanHaveFloraAtAltitude(float altitudeMSL) const
{
	// Test for under water.
	if(m_byWater && altitudeMSL <= 0)
	{
		// Location is beneath the waves of some liquid.
		// What liquid?
		switch(OrbitZone())
		{
		case OZONE_Inner:
		case OZONE_Habitable:
		case OZONE_Outer:
			break;		// Water provides the atmosphere for aquatic plants.
		case OZONE_Inferno:
		case OZONE_Frigid:
		case OZONE_Penumbral:
		case OZONE_DeepSpace:
			return 0;	// Plants cannot survive in liquid here.
		}

		// Verify underwater altitude is ok for plants. They exist in a narrow band just below the waves.
		if(altitudeMSL > -10 || altitudeMSL < -SeaEuphoticDepth())
			return 0;	// Not in the depth zone for plants.
	}
	else
	{
		// Location is above the waves.
		// Orbit-zone specific tests.
		switch(OrbitZone())
		{
		case OZONE_Habitable:
			// Check for snow capped peaks.
			if(altitudeMSL >= TreeLineMSL())
				return 2;	// Enclosure required.
			break;
		case OZONE_Inner:
		case OZONE_Outer:
			// Plants exist only at the shore on inner and outer worlds.
			if(altitudeMSL >= AltitudeIncrement())
				return 2;	// Enclosure required.
			break;
		case OZONE_Inferno:
		case OZONE_Frigid:
		case OZONE_Penumbral:
		case OZONE_DeepSpace:
			return 2;	// Enclosure required.
		}
	}

	// Test for planet size, not moon or gas giant.
	if(!CanHaveAtmosphere())
		return 2;	// Enclosure required.

	// Test atmosphere type.
	if(m_byAtmDensity < 10 || m_AtmType > ATMTYPE_Exotic)
		return 2;	// Enclosure required.

	// Passed all the tests.
	return 1;
}

quint8 DaWorldGlobe::VegetationAt(const AuGlobeLL& ll, float terAltMSL, int inEnclosure, int irrigated) const
{
	unsigned char avgFoliage;
	if(inEnclosure == 2 || (inEnclosure == 1 && !HasBreathableAtmosphere()))
	{
		// In undersea enclosure or in harsh environment enclosure.
		if(irrigated)
			avgFoliage = 60;
		else
			avgFoliage = 50;
	}
	else
	{
		int fat = CanHaveFloraAtAltitude(terAltMSL);
		if(fat == 0)
			return 0;
		else if(fat == 2)
		{
			// No foliage unless there is an enclosure there.
			if(!inEnclosure)
				return 0;
			avgFoliage = 50;
		}
		else if(irrigated)
			avgFoliage = 60;
		else
		{
			avgFoliage = AverageFoliage();
			if(inEnclosure && avgFoliage < 50)
				avgFoliage = 50;
		}
	}

	bool underwater = m_byWater && terAltMSL < 0;

	//return (int)(0.5f/8.f * 100);	// Desert
	//return (int)(1.5f/8.f * 100);	// Grassland
	//return (int)(2.5f/8.f * 100);	// Shrubland
	//return (int)(3.5f/8.f * 100);	// Light forest
	//return (int)(4.5f/8.f * 100);	// Moderate forest
	//return (int)(5.5f/8.f * 100);	// Heavy forest
	//return (int)(6.5f/8.f * 100);	// Dense forest
	//return (int)(7.5f/8.f * 100);	// Heart of the forest

	m_GlobeLock.lockForRead();
	const AuTerrainGen::Params& gen = m_TerrainGenCache.Get(m_TerrainXOff, m_TerrainYOff, m_TerrainFrequency,
			m_TerrainPersistence, m_Radius100km, m_byWater);
	m_GlobeLock.unlock();
	double treeLine = TreeLineMSL();
	double altFactor = underwater ? -1. : (treeLine > 0 && terAltMSL > 0 ? terAltMSL/treeLine : 0.);
	double moisture = AuTerrainGen::Moisture(gen, ll.Latitude(), ll.Longitude(), altFactor);
	double wonderFloor = 0;
	const AuGeologicalFeatures& geof = LockGeologicalFeatures();
	for(AuGeologicalFeatures::const_iterator gi = geof.cbegin(); gi != geof.cend(); gi++)
		if((*gi)->Type() == AuGeoLandform::GeoType(AuGeoLandform::KIND_CraterGarden)
				|| (*gi)->Type() == AuGeoLandform::GeoType(AuGeoLandform::KIND_MountainWall))
			((const AuGeoLandform*)*gi)->ClimateAdjust(*this, ll, moisture, wonderFloor);
	UnlockGeologicalFeatures();
	float vegFactor = (float)AuTerrainGen::VegetationFactor(gen, moisture);

	// Nobody expects deserts in their Enclosures or irrigated areas.
	if((inEnclosure || irrigated) && vegFactor < .25f)
		vegFactor = .25f;

	// Calculate the amount based on overall plant density attributed to water and atmosphere.
	float vegAt = vegFactor * avgFoliage * 2;
	if(vegAt > 100)
		vegAt = 100;
	if(!inEnclosure && !irrigated && !underwater && avgFoliage)
		vegAt = MAX((float)(MAX(wonderFloor, AuTerrainGen::GrowthFloor(gen, moisture, ll.Longitude()))*100), vegAt);
	return (quint8)(vegAt);
}


static const double s_GrassReach = 8, s_ShrubReach = 40, s_TreeReach = 140;

static float FloraLodFt(bool tree)
{
	return tree ? MAX(sqrtf((float)g_Au.TreeViewRangeFt2()) * .25f, 200.f) : MAX(sqrtf((float)g_Au.ShrubViewRangeFt2()) * .2f,
			80.f);
}

static float FloraLodBlend(float dist, float lodFt)
{
	float band = lodFt * .2f;
	return MAX(MIN(1.f, (dist - (lodFt - band * .5f)) / band), 0.f);
}

static void FloraCrownSphere(const AuGlobeFlora& plant, float trunkLength, const AuFloraBounds* bounds, double baseReach,
		const AuMatrix4x4& model, AuPoint& view, double& reach)
{
	float top = 0.f, rad = 0.f;
	if(bounds)
	{
		AuFloraBounds::const_iterator bi = bounds->constFind(plant.m_VAOIndex);
		if(bi != bounds->cend())
		{
			top = (*bi).first;
			rad = (*bi).second;
		}
	}
	if(top <= 0.f)
	{
		top = MAX(trunkLength*2.2f, 20.f);
		rad = top*.45f;
	}
	AuPoint up = plant.Transform().ProjectVector(AuPoint(0,0,1));
	double scale = up.Length();
	view = model.Project(plant.Location() + up*(top*.5f));
	reach = MAX(sqrt((double)top*top*.25 + (double)rad*rad)*scale*1.25, baseReach + top*.5*scale);
}

static float FloraPlantTrunk(const AuGlobeTree& plant)
{
	return plant.TrunkLength();
}

static float FloraPlantTrunk(const AuGlobeFlora&)
{
	return 0.f;
}

static AuPoint s_SunShadowWind[10];
static AuPoint s_NoWind[10];

struct AuFloraTextures
{
	DePlanetFlora*						m_Flora;

	AuFloraTextures(DePlanetFlora* flora) : m_Flora(flora)
	{
	}

	GLuint operator()(int zone) const
	{
		return m_Flora[zone].Texture();
	}
};

struct AuOneTexture
{
	GLuint								m_Tex;

	AuOneTexture(GLuint tex) : m_Tex(tex)
	{
	}

	GLuint operator()(int) const
	{
		return m_Tex;
	}
};

struct AuShadowPlantEntry
{
	void*								m_Plant;
	AuPoint								m_View;
};

struct AuShadowPlantList
{
	unsigned long long					m_Frame;
	const void*							m_Owner;
	QVector<AuShadowPlantEntry>			m_Plants;

	AuShadowPlantList() : m_Frame(0), m_Owner(0)
	{
	}
};

template<class PLANT, class FLORA> static void SunShadowDepthPlant(PLANT& plant, const AuPoint& pv, FLORA* flora, AuGLVAO** vaos,
		double reach, double viewRange2, const AuMatrix4x4& model, AuGLSLFloraDepth& shader, AuSunShadowPass& sp,
		AuGLVAO*& curvao, AuFloraInstances* instances, AuGLVAO** farVaos, float lodFt, bool crown, const AuFloraBounds* bounds,
		bool lightAll, int& resourceZone, int& windIndex)
{
	AuPoint cv = pv;
	double cr = reach;
	if(crown)
		FloraCrownSphere(plant, FloraPlantTrunk(plant), bounds, reach, model, cv, cr);
	if(pv.Length2() > viewRange2 || !sp.Asked(cv.x, cv.y, cv.z, cr) || !sp.Reaches(cv.x, cv.y, cv.z, cr))
		return;
	if(sp.Covered(cv.x, cv.y, cv.z, cr))
	{
		sp.m_Covered++;
		return;
	}
	AuGLVAO* vao = vaos[plant.m_VAOIndex];
	if(farVaos && (lightAll || pv.Length2() > (double)lodFt * lodFt))
	{
		AuGLVAO* fv = farVaos[plant.m_VAOIndex];
		if(fv && fv->VAO())
			vao = fv;
	}
	if(!vao || !vao->VAO() || !flora[plant.m_ResourceZone].Texture())
		return;
	if(plant.m_ResourceZone != resourceZone)
	{
		resourceZone = plant.m_ResourceZone;
		shader.SetTexture(flora[resourceZone].Texture());
	}
	if(plant.m_WindIndex != windIndex && plant.m_WindIndex < 10)
	{
		windIndex = plant.m_WindIndex;
		shader.SetForceVector(s_SunShadowWind[windIndex].x, s_SunShadowWind[windIndex].y, s_SunShadowWind[windIndex].z);
	}
	if(instances && instances->Add(vao, plant.m_ResourceZone, plant.Transform(), 0, 0, 0, plant.m_WindIndex))
	{
		sp.Drew();
		return;
	}
	shader.SetPlantMatrix(plant.Transform());
	if(vao != curvao)
	{
		if(curvao)
			curvao->DeselectGL();
		vao->SelectGL();
		curvao = vao;
	}
	vao->DrawGL();
	sp.Drew();
}

template<class PLANTS, class FLORA> static void SunShadowDepthPlants(PLANTS& plants, FLORA* flora, AuGLVAO** vaos,
		double reach, double viewRange2, const AuMatrix4x4& model, AuGLSLFloraDepth& shader, AuSunShadowPass& sp,
				AuGLVAO*& curvao,
		AuFloraInstances* instances = 0, AuGLVAO** farVaos = 0, float lodFt = 0.f, AuShadowPlantList* list = 0,
				const void* owner = 0,
		bool crown = false, const AuFloraBounds* bounds = 0)
{
	typedef typename PLANTS::mapped_type Plant;
	if(list && (list->m_Frame != sp.m_Frame || list->m_Owner != owner))
	{
		list->m_Frame = sp.m_Frame;
		list->m_Owner = owner;
		list->m_Plants.clear();
		for(typename PLANTS::iterator gi = plants.begin(); gi != plants.end(); gi++)
		{
			if((*gi).IsInsideHull())
				continue;
			AuPoint pv = model.Project((*gi).Location());
			AuPoint cv = pv;
			double cr = reach;
			if(crown)
				FloraCrownSphere(*gi, FloraPlantTrunk(*gi), bounds, reach, model, cv, cr);
			if(pv.Length2() <= viewRange2 && sp.InRange(cv.x, cv.y, cv.z, cr))
			{
				AuShadowPlantEntry entry;
				entry.m_Plant = &(*gi);
				entry.m_View = pv;
				list->m_Plants.append(entry);
			}
		}
	}
	bool lightAll = farVaos && sp.m_FarCasters > 0 && sp.m_Cascade % SUN_SHADOW_CASCADES > 0;
	int resourceZone = -1;
	int windIndex = -1;
	if(list)
	{
		int count = list->m_Plants.count();
		for(int i=0; i<count; i++)
		{
			const AuShadowPlantEntry& e = list->m_Plants.at(i);
			SunShadowDepthPlant(*(Plant*)e.m_Plant, e.m_View, flora, vaos, reach, viewRange2, model, shader, sp, curvao,
					instances, farVaos, lodFt, crown, bounds, lightAll, resourceZone, windIndex);
		}
	}
	else
		for(typename PLANTS::iterator gi = plants.begin(); gi != plants.end(); gi++)
			SunShadowDepthPlant(*gi, model.Project((*gi).Location()), flora, vaos, reach, viewRange2, model, shader, sp,
					curvao, instances, farVaos, lodFt, crown, bounds, lightAll, resourceZone, windIndex);
}

unsigned int DaWorldGlobe::SunShadowFamilies() const
{
	return (1u << SSF_Terrain) | (1u << SSF_Plants);
}

unsigned int DaWorldGlobe::SunShadowVariants(int family) const
{
	return family == SSF_Terrain ? (1u << SSV_Main) | (1u << SSV_Low) : 1u;
}

static int TerrainShadowLod(int cascade)
{
	static AuTimedSetting s_Timed("/Settings/ShadowTerrainLod", 1);
	static int s_Setting = -1;
	int setting = s_Timed.Value();
	if(setting != s_Setting)
	{
		AuTerrainShadowSerial()++;
		s_Setting = setting;
	}
	return s_Setting ? MAX(MIN(2, cascade % SUN_SHADOW_CASCADES), 0) : 0;
}

static int TerrainDetailLod(const AuGLTriVAO& vao, const AuPoint& viewer)
{
	static AuTimedSetting s_Setting("/Settings/TerrainDetail", 1);
	int detail = AuVolClouds::Classic() ? 0 : s_Setting.Value();
	if(detail <= 0 || !vao.HasBound())
		return 0;
	double range = sqrt(g_Au.DetailedTerrainRangeFt2());
	double gap = vao.BoundCenter().Distance(viewer) - vao.BoundRadius();
	double half = range*(detail >= 2 ? .15 : .3);
	double fifth = range*(detail >= 2 ? .35 : .6);
	return gap > fifth ? 2 : (gap > half ? 1 : 0);
}

struct AuTerrainDraw
{
	double								m_Gap;
	AuGLTriVAO*							m_Vao;
	int									m_Lod;
};

static bool TerrainDrawNearer(const AuTerrainDraw& a, const AuTerrainDraw& b)
{
	return a.m_Gap < b.m_Gap;
}

static void DrawTerrainNearFirst(QVector<AuTerrainDraw>& draws)
{
	std::stable_sort(draws.begin(), draws.end(), TerrainDrawNearer);
	for(int i=0; i<draws.size(); i++)
	{
		draws[i].m_Vao->SelectGL();
		draws[i].m_Vao->DrawLodGL(draws[i].m_Lod);
		draws[i].m_Vao->DeselectGL();
	}
	draws.clear();
}

static bool TerrainPatchSeen(const AuViewFrustum& frustum, const AuMatrix4x4& model, const AuGLTriVAO& vao, const AuPoint& cen, double reach)
{
	if(vao.HasBound())
		return frustum.Sees(model.Project(vao.BoundCenter()), vao.BoundRadius());
	return frustum.Sees(model.Project(cen), reach);
}

void DaWorldGlobe::RenderSunShadowDepth(AuAtomRenderInfo& ari, AuModelMatrixHash& rmod, const DaPerson* sceneAtom, AuSunShadowPass& sp)
{
	Q_UNUSED(sceneAtom);
	if(sp.m_Variant == SSV_Low)
	{
		if(sp.m_Family != SSF_Terrain || !m_AtGlobe.m_Low.VAO() || m_SunShadowClipCos > 1.5f)
			return;
		if(m_SunShadowClipCos < 1.f &&
				(sp.m_Cascade >= SUN_SHADOW_CASCADES*SUN_SHADOW_SUNS
						|| sp.m_Cascade % SUN_SHADOW_CASCADES < SUN_SHADOW_CASCADES - 1))
		{
			const AuMatrix4x4& lowModel = rmod.Matrix(Id());
			const AuSunShadowFit& fit = *sp.m_Fit;
			AuPoint at = lowModel.UnProject(AuPoint(fit.m_Center[0], fit.m_Center[1], fit.m_Center[2]));
			double atLength = at.Length();
			if(atLength > 0)
			{
				AuPoint atUp = at/atLength;
				double gap = (acos(MAX(MIN(1., (double)m_SunShadowClipCos), -1.)) - acos(MAX(MIN(1.,
						atUp.Dot(m_SunShadowClipUp)), -1.)))*
						SeaLevelRadius() - fit.m_Radius*1.415;
				if(gap > 0)
				{
					if(sp.m_Cascade >= SUN_SHADOW_CASCADES*SUN_SHADOW_SUNS)
						return;
					AuPoint toSun = lowModel.UnProjectVector(AuPoint(fit.m_Dir[0], fit.m_Dir[1], fit.m_Dir[2]));
					toSun.Unit();
					double rise = SeaLevelRadius() + m_AtGlobe.m_MaxAltMSL - (atLength - fit.m_Radius*SUN_SHADOW_MAP_DEPTH);
					if(rise <= 0 || toSun.Dot(atUp) > 1.5*rise/sqrt(rise*rise + gap*gap) + .02)
						return;
				}
			}
		}
		AuGLSLGlobeDepth& shader = ari.re->GLSL().GlobeDepthShader();
		shader.SetModelView(rmod.Matrix(Id()));
		shader.SetClip(m_SunShadowClipCos, m_SunShadowClipUp.x, m_SunShadowClipUp.y, m_SunShadowClipUp.z);
		m_AtGlobe.m_Low.SelectGL();
		m_AtGlobe.m_Low.DrawGL();
		m_AtGlobe.m_Low.DeselectGL();
		sp.Drew();
		return;
	}
	if(sp.m_Family == SSF_Plants)
	{
		const AuMatrix4x4& model = rmod.Matrix(Id());
		AuGLSLFloraDepth& shader = ari.re->GLSL().FloraDepthShader();
		shader.SetModelView(model);
		AuGLVAO* curvao = 0;
		if(m_pFlora && m_FloraVAOsHigh)
		{
			AuFloraInstances instances;
			AuFloraInstances* inst = &instances;
			AuGLVAO** lightModels = g_Au.NewFlora() ? m_FloraVAOsFar : 0;
			static AuShadowPlantList s_ShadowTrees, s_ShadowShrubs, s_ShadowGrass;
			bool lists = sp.m_FarCasters > 0 && sp.m_Frame != 0;
			SunShadowDepthPlants(m_Trees, m_pFlora, m_FloraVAOsHigh, 80, g_Au.TreeViewRangeFt2(), model, shader, sp, curvao, inst,
					lightModels, FloraLodFt(true), lists ? &s_ShadowTrees : 0, this, true,
					m_PlantJobs ? &m_PlantJobs->m_Bounds : 0);
			if(!g_Au.NewFlora() || sp.m_Cascade < SUN_SHADOW_CASCADES - 1)
				SunShadowDepthPlants(m_Shrubs, m_pFlora, m_FloraVAOsHigh, 25, g_Au.ShrubViewRangeFt2(), model, shader, sp, curvao, inst,
						lightModels, FloraLodFt(false), lists ? &s_ShadowShrubs : 0, this);
			if(g_Au.ShadowGrassDistance() > 0)
			{
				double grassFt = g_Au.ShadowGrassDistance() * FeetPerMeter();
				double grassRange2 = MIN(grassFt * grassFt, g_Au.GrassViewRangeFt2() * .64);
				SunShadowDepthPlants(m_Grass, m_pFlora, m_FloraVAOsHigh, 5, grassRange2, model, shader, sp, curvao, inst, 0, 0.f,
						lists ? &s_ShadowGrass : 0, this);
			}
			if(!instances.IsEmpty())
			{
				if(curvao)
				{
					curvao->DeselectGL();
					curvao = 0;
				}
				shader.SetForceVectors(s_SunShadowWind);
				DePlanetFlora* flora = m_pFlora;
				instances.Draw(*ari.re, shader, AuFloraTextures(flora));
			}
		}
		if(m_RockVAOs && !m_Rocks.isEmpty())
		{
			shader.SetTexture(s_TexRock);
			shader.SetForceVector(0, 0, 0);
			AuFloraInstances rockInstances;
			for(QMap<AuResKey, AuGlobeRock>::iterator gi = m_Rocks.begin(); gi != m_Rocks.end(); gi++)
			{
				double reach = 25;
				AuPoint pv = model.Project((*gi).Location());
				if(pv.Length2() > g_Au.RockViewRangeFt2() || !sp.Asked(pv.x, pv.y, pv.z, reach) || !sp.Reaches(pv.x, pv.y, pv.z, reach))
					continue;
				if(sp.Covered(pv.x, pv.y, pv.z, reach))
				{
					sp.m_Covered++;
					continue;
				}
				AuGLVAO* vao = m_RockVAOs[(*gi).m_VAOIndex];
				if(!vao || !vao->VAO())
					continue;
				if(rockInstances.Add(vao, 0, (*gi).Transform(), 0, 0, 0, 0))
				{
					sp.Drew();
					continue;
				}
				shader.SetPlantMatrix((*gi).Transform());
				if(vao != curvao)
				{
					if(curvao)
						curvao->DeselectGL();
					vao->SelectGL();
					curvao = vao;
				}
				vao->DrawGL();
				sp.Drew();
			}
			if(!rockInstances.IsEmpty())
			{
				if(curvao)
				{
					curvao->DeselectGL();
					curvao = 0;
				}
				shader.SetForceVectors(s_NoWind);
				const GLuint rockTexture = s_TexRock;
				rockInstances.Draw(*ari.re, shader, AuOneTexture(rockTexture));
			}
		}
		if(curvao)
			curvao->DeselectGL();
		return;
	}
	if(sp.m_Family != SSF_Terrain || m_AtGlobe.m_TriVAOs.empty())
		return;

	const AuMatrix4x4& model = rmod.Matrix(Id());
	bool modelSet = false;
	int shadowLod = TerrainShadowLod(sp.m_Cascade);
	for(unordered_map<int, AuGLTriVAO,
			AuTriHash>::iterator vi = m_AtGlobe.m_TriVAOs.begin(); vi != m_AtGlobe.m_TriVAOs.end(); vi++)
	{
		int vidx = (*vi).first;
		if(!(*vi).second.VAO() || vidx < 0 || vidx >= m_AtGlobe.m_TerrainTris.size())
			continue;

		const AuGlobeTerrainTriCen& tri = m_AtGlobe.m_TerrainTris.at(vidx);
		AuPoint cen = (tri.m_Loc0 + tri.m_Loc1 + tri.m_Loc2) / 3;
		double reach = MAX(MAX(cen.Distance(tri.m_Loc2), cen.Distance(tri.m_Loc1)), cen.Distance(tri.m_Loc0))*1.25 + 1000;
		if((*vi).second.HasBound())
		{
			cen = (*vi).second.BoundCenter();
			reach = (*vi).second.BoundRadius();
		}
		AuPoint pv = model.Project(cen);
		if(!sp.Asked(pv.x, pv.y, pv.z, reach) || !sp.Reaches(pv.x, pv.y, pv.z, reach))
			continue;

		if(!modelSet)
		{
			ari.re->GLSL().ScDepthShader().SetModelView(model);
			modelSet = true;
		}
		(*vi).second.SelectGL();
		(*vi).second.DrawShadowGL(shadowLod);
		(*vi).second.DeselectGL();
		sp.Drew();
	}
}

void DaWorldGlobe::RenderNearGlobe(const AuMatrix4x4& projection, const AuMatrix4x4& model, AuAtomRenderInfo& ari,
		float ambientLight)
{
	m_NearCapDrew = false;
	if(AuGLSLShader::ExpGraphics() && AuExpPost::FrameActive())
	{
		double k = (AuPoint(model.UnProject(ari.re->EyeLocation())).Length()/MAX(SeaLevelRadius(), 1.) - 1.02)/.06;
		k = MAX(MIN(k, 1.), 0.);
		ambientLight *= (float)(1. - k*k*(3. - 2.*k));
	}
	if(g_Au.m_DebugSwitches & 0x00000008)
		return;

	if(!m_NearGlobe.VAO())
		m_NearGlobe = ari.mm.NearGlobeModel(*ari.re, this);

	if(!m_NearGlobe.VAO() || !m_glTexNearSurface)
	{
		// Near globe model or surface texture is not ready yet so render distant globe model.
		RenderAtmosphere(projection, model, *ari.re, ari.mm, 3, 0, false, ambientLight,1);
		return;
	}

	//glDisable(GL_CULL_FACE);
	//glPolygonMode(GL_BACK, GL_LINE);

	m_NearGlobe.SelectGL();

	// Cities use the inferno shader for the glow effect of the city lights.
	if(OrbitZone() == OZONE_Inferno || BdHere())
	{
		ari.re->GLSL().NearGlobeLavaShader().Select();
		ari.re->GLSL().NearGlobeLavaShader().SetProjectionModelView(projection * model);
		ari.re->GLSL().NearGlobeLavaShader().SetSurfaceTexture(m_glTexNearSurface);

		// Set eye position in object space for specular lighting calculations.
		AuPoint eyeLoc = model.UnProject(ari.re->EyeLocation());
		ari.re->GLSL().NearGlobeLavaShader().SetEyeLocation(eyeLoc.x, eyeLoc.y, eyeLoc.z);

		// Ambient light
		ari.re->GLSL().NearGlobeLavaShader().SetAmbientLight(ambientLight);

		ari.re->GLSL().NearGlobeLavaShader().SetShadowBodiesLocal(model);
		if(AuGLSLShader::ExpGraphics())
		{
			AuPoint eyeExp = model.UnProject(ari.re->EyeLocation());
			AuGLSLExpEye(*ari.re, (float)eyeExp.x, (float)eyeExp.y, (float)eyeExp.z, m_byAtmDensity ? 0.f : 1.f);
		}

		// Suns
		for(int sunIndex=0; sunIndex<MAX_SUNS; sunIndex++)
		{
			// Sun location was stored in eye space. LavaShaders want it in the space of this object for lighting calculations.
			const AuGLSun& sun = ari.re->Sun(sunIndex);
			AuPoint sunLoc = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);	// Sun location relative to me.

			// Configure shader for object space lighting.
			ari.re->GLSL().NearGlobeLavaShader().SetSun(sunIndex, sun.m_Enabled, sun.m_Attenuation, sun.m_ColorR, sun.m_ColorG,
					sun.m_ColorB, sunLoc.x, sunLoc.y, sunLoc.z, sun.m_DiskRadius);
		}

		DrawNearGlobeCapped(*ari.re, projection * model);

		ari.re->GLSL().NearGlobeLavaShader().Deselect();
	}
	else
	{
		ari.re->GLSL().NearGlobeShader().Select();
		ari.re->GLSL().NearGlobeShader().SetProjectionModelView(projection * model);
		ari.re->GLSL().NearGlobeShader().SetSurfaceTexture(m_glTexNearSurface);

		// Set eye position in object space for specular lighting calculations.
		AuPoint eyeLoc = model.UnProject(ari.re->EyeLocation());
		ari.re->GLSL().NearGlobeShader().SetEyeLocation(eyeLoc.x, eyeLoc.y, eyeLoc.z);

		// Ambient light
		ari.re->GLSL().NearGlobeShader().SetAmbientLight(ambientLight);

		ari.re->GLSL().NearGlobeShader().SetShadowBodiesLocal(model);
		if(AuGLSLShader::ExpGraphics())
		{
			AuPoint eyeExp = model.UnProject(ari.re->EyeLocation());
			AuGLSLExpEye(*ari.re, (float)eyeExp.x, (float)eyeExp.y, (float)eyeExp.z, m_byAtmDensity ? 0.f : 1.f);
		}

		// Suns
		for(int sunIndex=0; sunIndex<MAX_SUNS; sunIndex++)
		{
			// Sun location was stored in eye space. Shaders want it in the space of this object for lighting calculations.
			const AuGLSun& sun = ari.re->Sun(sunIndex);
			AuPoint sunLoc = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);	// Sun location relative to me.

			// Configure shader for object space lighting.
			ari.re->GLSL().NearGlobeShader().SetSun(sunIndex, sun.m_Enabled, sun.m_Attenuation, sun.m_ColorR, sun.m_ColorG,
					sun.m_ColorB, sunLoc.x, sunLoc.y, sunLoc.z, sun.m_DiskRadius);
		}

		DrawNearGlobeCapped(*ari.re, projection * model);

		ari.re->GLSL().NearGlobeShader().Deselect();
	}

	m_NearGlobe.DeselectGL();

	//glPolygonMode(GL_BACK, GL_FILL);
	//glEnable(GL_CULL_FACE);
}

void DaWorldGlobe::RenderNearGlobeFog(const AuMatrix4x4& projection, const AuMatrix4x4& model, AuAtomRenderInfo& ari,
		float ambientLight, float fogDensity, float fogR, float fogG, float fogB)
{
	m_NearCapDrew = false;
	if(fogDensity <= 0)
	{
		// Don't bother with fog calculations when there is no fog.
		RenderNearGlobe(projection, model, ari, ambientLight);
		return;
	}

	if(!m_NearGlobe.VAO())
		m_NearGlobe = ari.mm.NearGlobeModel(*ari.re, this);

	if(!m_NearGlobe.VAO() || !m_glTexNearSurface)
	{
		// Near globe model or surface texture is not ready yet so render distant globe model.
		RenderAtmosphere(projection, model, *ari.re, ari.mm, 3, 0, false, ambientLight,1);
		return;
	}

	//glDisable(GL_CULL_FACE);
	//glPolygonMode(GL_BACK, GL_LINE);

	m_NearGlobe.SelectGL();

	// Cities use the inferno shader for the glow effect of the city lights.
	if(OrbitZone() == OZONE_Inferno || BdHere())
	{
		ari.re->GLSL().NearGlobeLavaFogShader().Select();
		ari.re->GLSL().NearGlobeLavaFogShader().SetProjectionModelView(projection * model);
		ari.re->GLSL().NearGlobeLavaFogShader().SetSurfaceTexture(m_glTexNearSurface);
		ari.re->GLSL().NearGlobeLavaFogShader().SetFog(fogDensity, fogR, fogG, fogB);

		// Set eye position in object space for specular lighting calculations.
		AuPoint eyeLoc = model.UnProject(ari.re->EyeLocation());
		ari.re->GLSL().NearGlobeLavaFogShader().SetEyeLocation(eyeLoc.x, eyeLoc.y, eyeLoc.z);

		// Ambient light
		ari.re->GLSL().NearGlobeLavaFogShader().SetAmbientLight(ambientLight);

		ari.re->GLSL().NearGlobeLavaFogShader().SetShadowBodiesLocal(model);

		// Suns
		for(int sunIndex=0; sunIndex<MAX_SUNS; sunIndex++)
		{
			// Sun location was stored in eye space. LavaShaders want it in the space of this object for lighting calculations.
			const AuGLSun& sun = ari.re->Sun(sunIndex);
			AuPoint sunLoc = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);	// Sun location relative to me.

			// Configure shader for object space lighting.
			ari.re->GLSL().NearGlobeLavaFogShader().SetSun(sunIndex, sun.m_Enabled, sun.m_Attenuation, sun.m_ColorR, sun.m_ColorG,
					sun.m_ColorB, sunLoc.x, sunLoc.y, sunLoc.z, sun.m_DiskRadius);
		}

		DrawNearGlobeCapped(*ari.re, projection * model);

		ari.re->GLSL().NearGlobeLavaFogShader().Deselect();
	}
	else
	{
		ari.re->GLSL().NearGlobeFogShader().Select();
		ari.re->GLSL().NearGlobeFogShader().SetProjectionModelView(projection * model);
		ari.re->GLSL().NearGlobeFogShader().SetSurfaceTexture(m_glTexNearSurface);
		ari.re->GLSL().NearGlobeFogShader().SetFog(fogDensity, fogR, fogG, fogB);

		// Set eye position in object space for specular lighting calculations.
		AuPoint eyeLoc = model.UnProject(ari.re->EyeLocation());
		ari.re->GLSL().NearGlobeFogShader().SetEyeLocation(eyeLoc.x, eyeLoc.y, eyeLoc.z);

		// Ambient light
		ari.re->GLSL().NearGlobeFogShader().SetAmbientLight(ambientLight);

		ari.re->GLSL().NearGlobeFogShader().SetShadowBodiesLocal(model);

		// Suns
		for(int sunIndex=0; sunIndex<MAX_SUNS; sunIndex++)
		{
			// Sun location was stored in eye space. Shaders want it in the space of this object for lighting calculations.
			const AuGLSun& sun = ari.re->Sun(sunIndex);
			AuPoint sunLoc = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);	// Sun location relative to me.

			// Configure shader for object space lighting.
			ari.re->GLSL().NearGlobeFogShader().SetSun(sunIndex, sun.m_Enabled, sun.m_Attenuation, sun.m_ColorR, sun.m_ColorG,
					sun.m_ColorB, sunLoc.x, sunLoc.y, sunLoc.z, sun.m_DiskRadius);
		}

		DrawNearGlobeCapped(*ari.re, projection * model);

		ari.re->GLSL().NearGlobeFogShader().Deselect();
	}

	m_NearGlobe.DeselectGL();

	//glPolygonMode(GL_BACK, GL_FILL);
	//glEnable(GL_CULL_FACE);
}

void DaWorldGlobe::CreateAtGlobe(AuGLEffects& re, AuGLModelMaker& mm)
{
	Q_ASSERT(!m_AtGlobe.m_Low.VAO());

	// Request low-tessellation of at-globe model from model maker thread. We may make this request many times before it succeeds.
	mm.GlobeModel(re, m_AtGlobe, this);
	if(m_AtGlobe.m_Low.VAO())
	{
		//qDebug() << "DaWorldGlobe::CreateAtGlobe" << Id() << Name() << "terrainTris" << m_AtGlobe.m_TerrainTris.count();
		// We got a globe model so create the lookup tables used for texture selection based on altitudes of terrain.
		// Altitude range of all land, for altitude factor calculation.
		m_AtGlobe.m_TexLookup = CreateAtLookupTable(re, m_AtGlobe.m_MaxAltMSL, m_AtGlobe.m_MinAltMSL, m_AtGlobe.m_TerElevTex);
	}
}

void DaWorldGlobe::UpdateNearSurfaceTexture(AuAtomRenderInfo& ari)
{
	if(m_glTexNearSurface && !m_glTexNearValid)
	{
		ari.re->glDeleteTextures(1, &m_glTexNearSurface);
		m_glTexNearSurface = 0;
	}
	if(!m_glTexNearSurface)
	{
		m_glTexNearSurface = CreatePlanetTexture(ari, 4096, true);	// Create detailed surface texture for near globe model.
		if(m_glTexNearSurface)
			m_glTexNearValid = true;
		else
			m_glTexNearValid = false;
	}
}

// Render the globe when the viewer is inside the atmosphere.
void DaWorldGlobe::RenderAtGlobe(const AuMatrix4x4& projection, const AuMatrix4x4& model, AuAtomRenderInfo& ari,
		const AuPoint& viewerPos, float ambientLight, float fogDensity, float fogR, float fogG, float fogB)
{
	AuGpuPassScope gpuPass(AuPerfTimers::GP_Terrain);
	//qDebug() << "DaWorldGlobe::RenderAtGlobe" << Id() << Name() << "vao" << m_AtGlobe.VAO();
	m_DetailUsed.restart();
	m_DetailReleased = false;
	GroundTileFilter(*ari.re);
	AuVolClouds::SetLandPeak((float)m_AtGlobe.m_MaxAltMSL);
	if(m_AtGlobe.m_TexLookup)
		GetGroundTiles(*this, m_AtGlobe.m_TerElevTex);
	if(!m_AtGlobe.m_Low.VAO())
	{
		CreateAtGlobe(*ari.re, ari.mm);			// Request low-tessellated 'at' globe model from background model maker thread.
		if(!m_AtGlobe.m_Low.VAO())
		{
			// At-this-world globe model is not ready so render the near globe model instead.
			RenderNearGlobeFog(projection, model, ari, ambientLight, fogDensity, fogR, fogG, fogB);
			return;
		}
	}

	if(g_Au.m_DebugSwitches & 0x00000040)
		return;

//#if !defined(QT_NO_DEBUG)
	//glDisable(GL_CULL_FACE);
	//glPolygonMode(GL_BACK, GL_LINE);
//#endif

	// Periodically we cleanup unneeded terrain patches. Our frame rate drops to a crawl if we do this in every frame.
	bool timeForCleanup = !m_TerrainCleanupTime.isValid() || m_TerrainCleanupTime.elapsed() > 3000;
	if(timeForCleanup)
		m_TerrainCleanupTime.restart();

	// Render high tessellation of nearby globe patches.
	// Need to know viewer pos on the ground so we don't clip away terrain when they are high in the air.
	int countAttempted = 0;				// Number of highly tessellated patches we attempt to display.
	int countShown = 0;					// Number of highly tessellated patches we actually displayed.
	AuGlobeLL viewerLL;
	LLOfLoc(viewerLL, viewerPos);
	double radius = GlobeRadius();
	AuPoint groundPos = viewerLL.GlobeLocation(radius);
	if(CanHaveFlora() || BdHere())
	{
		// Flora shader.
		ari.re->GLSL().TerrainLitFloraShader().Select(projection);
		ari.re->GLSL().TerrainLitFloraShader().SetModelView(model);
		ari.re->GLSL().TerrainLitFloraShader().SetNoiseTexture(s_TexNoise);
		ari.re->GLSL().TerrainLitFloraShader().SetPavementPalette(s_TexTerPalette);	// First ones are the commonly used pavements.
		ari.re->GLSL().TerrainLitFloraShader().SetSnowTexture(s_TexTerPalette[WORLDTEX_SnowModerate]);
		ari.re->GLSL().TerrainLitFloraShader().SetTerrainPalette(m_AtGlobe.m_TerElevTex);
		ari.re->GLSL().TerrainLitFloraShader().SetGrassTexture(m_glTexGrass);
		ari.re->GLSL().TerrainLitFloraShader().SetTerrainLookup(m_AtGlobe.m_TexLookup);
		ari.re->GLSL().TerrainLitFloraShader().SetTerrainLook(GetTerrainLook(*this, m_AtGlobe.m_MaxAltMSL, m_AtGlobe.m_MinAltMSL, false, false));
		ari.re->GLSL().TerrainLitFloraShader().SetTerrainMorph(groundPos / groundPos.Length(),
				(float)g_Au.DetailedTerrainRangeFt(),
				g_Au.ClassicGroundTextures() ? 0.f : 1.f);
		ari.re->GLSL().TerrainLitFloraShader().SetAltitudeNoiseFactor(m_AtGlobe.AltNoiseFactor(AltitudeIncrement()/3));
		ari.re->GLSL().TerrainLitFloraShader().SetFog(fogDensity, fogR, fogG, fogB);
		//qDebug() << "DaWorldGlobe::RenderAtGlobe" << Id() << Name() << "fog" << fogR << fogG << fogB;

		// Ambient light
		ari.re->GLSL().TerrainLitFloraShader().SetAmbientLight(ambientLight);
		const QColor& c = AuGLLight::ColorSodiumVapor();
		ari.re->GLSL().TerrainLitFloraShader().SetCityAmbientLight(c.redF() * (float)AuGLLight::AmbientLitCity(),
				c.greenF() * (float)AuGLLight::AmbientLitCity(),
				c.blueF() * (float)AuGLLight::AmbientLitCity());

		ari.re->GLSL().TerrainLitFloraShader().SetShadowBodiesLocal(model);

		// Suns
		for(int sunIndex=0; sunIndex<MAX_SUNS; sunIndex++)
		{
			// Sun location was stored in eye space. Shaders want it in the space of this object for lighting calculations.
			const AuGLSun& sun = ari.re->Sun(sunIndex);
			AuPoint sunLoc = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);	// Sun location relative to me.

			// Configure shader for object space lighting.
			ari.re->GLSL().TerrainLitFloraShader().SetSun(sunIndex, sun.m_Enabled, sun.m_Attenuation, sun.m_ColorR, sun.m_ColorG,
					sun.m_ColorB, sunLoc.x, sunLoc.y, sunLoc.z, sun.m_DiskRadius);
		}

		// Point lights
		for(unsigned int lightIndex=0; lightIndex<ari.re->MaxLights(); lightIndex++)
		{
			// Light location was stored in eye space. Shaders want it in the space of this object for lighting calculations.
			const AuGLLight& light = ari.re->Light(lightIndex);
			AuPoint lightLoc = model.UnProject(light.m_Position);					// Light location relative to me.
			AuPoint spotDir;
			if(!light.m_Direction.IsZero())
				spotDir = model.UnProjectVector(light.m_Direction);					// Light direction relative to me.

			// Configure shader for object space lighting.
			ari.re->GLSL().TerrainLitFloraShader().SetLight(lightIndex, light.m_bEnabled, light.m_kL, light.m_kQ, light.m_ColorR,
					light.m_ColorG, light.m_ColorB, lightLoc.x, lightLoc.y, lightLoc.z,
					light.m_cosOuter, light.m_cosInner, spotDir.x, spotDir.y, spotDir.z);
		}

		// Display highly tessellated globe VAOs.
		const AuViewFrustum terrainFrustum(projection);
		double altSpan = fabs(m_AtGlobe.m_MaxAltMSL) + fabs(m_AtGlobe.m_MinAltMSL) + 50*FeetPerMeter();
		int vidx=0;
		QVector<AuTerrainDraw> terrainDraws;
		for(QList<AuGlobeTerrainTriCen>::const_iterator tti = m_AtGlobe.m_TerrainTris.cbegin();
				tti != m_AtGlobe.m_TerrainTris.cend(); tti++, vidx++)
		{
			// When they are close enough, we show the high tessellation VAO of the surface triangle.
			double d0 = (*tti).m_Loc0.Distance2(groundPos);
			double d1 = (*tti).m_Loc1.Distance2(groundPos);
			double d2 = (*tti).m_Loc2.Distance2(groundPos);
			if(d0 < g_Au.DetailedTerrainRangeFt2() ||
					d1 < g_Au.DetailedTerrainRangeFt2() ||
					d2 < g_Au.DetailedTerrainRangeFt2())
			{
				// Triangle location is close enough to see high level of detail.
				countAttempted++;
				unordered_map<int, AuGLTriVAO, AuTriHash>::iterator vi = m_AtGlobe.m_TriVAOs.find(vidx);
				if(vi == m_AtGlobe.m_TriVAOs.end() || !(*vi).second.VAO() || !(*vi).second.IsValid())
				{
					// Request high tessellation VAO of surface triangle from model maker thread.
					// We could get none, or the same invalid one back, again until the nu model becomes valid.
					AuGLTriVAO vao;
					ari.mm.GlobeModelTri(*ari.re, vao, this, vidx, *tti, m_AtGlobe.m_MaxAltMSL, m_AtGlobe.m_MinAltMSL);
					if(vao.VAO())
					{
						// Got a VAO, could be invalid but still usable.
						vi = m_AtGlobe.m_TriVAOs.find(vidx);
						GLuint before = vi != m_AtGlobe.m_TriVAOs.end() ? (*vi).second.VAO() : 0;
						if(vi != m_AtGlobe.m_TriVAOs.end())
							m_AtGlobe.m_TriVAOs.erase(vi);
						vi = m_AtGlobe.m_TriVAOs.insert(pair<int, AuGLTriVAO>(vidx, vao)).first;
						if(before != vao.VAO())
							AuTerrainShadowSerial()++;
						m_AtGlobe.m_TriWait.remove(vidx);
					}
					else
						m_AtGlobe.m_TriWait.insert(vidx);	// Remember that the VAO was requested so we can delete it.
				}
				AuPoint patchCen = ((*tti).m_Loc0 + (*tti).m_Loc1 + (*tti).m_Loc2) / 3;
				double patchReach = MAX(MAX(patchCen.Distance((*tti).m_Loc2), patchCen.Distance((*tti).m_Loc1)),
						patchCen.Distance((*tti).m_Loc0)) + altSpan;
				if(vi != m_AtGlobe.m_TriVAOs.end() && !TerrainPatchSeen(terrainFrustum, model, (*vi).second, patchCen, patchReach))
					countShown++;
				else if(vi != m_AtGlobe.m_TriVAOs.end())
				{
					AuTerrainDraw td;
					td.m_Vao = &(*vi).second;
					td.m_Gap = (*vi).second.HasBound()
							? (*vi).second.BoundCenter().Distance(viewerPos) - (*vi).second.BoundRadius() :
							patchCen.Distance(viewerPos) - patchReach;
					td.m_Lod = TerrainDetailLod((*vi).second, viewerPos);
					terrainDraws.append(td);
					countShown++;
				}
			}
			else if(timeForCleanup)
			{
				// Terrain patch is far enough away to kill it. Otherwise they build up.
				m_AtGlobe.DeleteGlobeTriVAO(Id(), vidx, ari.mm);
			}
		}
		DrawTerrainNearFirst(terrainDraws);
		ari.re->GLSL().TerrainLitFloraShader().Deselect();
	}
	else
	{
		// No flora shader.
		ari.re->GLSL().TerrainLitShader().Select(projection);
		ari.re->GLSL().TerrainLitShader().SetModelView(model);
		ari.re->GLSL().TerrainLitShader().SetNoiseTexture(s_TexNoise);
		ari.re->GLSL().TerrainLitShader().SetPavementPalette(s_TexTerPalette);	// First ones are the commonly used pavements.
		ari.re->GLSL().TerrainLitShader().SetSnowTexture(s_TexTerPalette[WORLDTEX_SnowModerate]);
		ari.re->GLSL().TerrainLitShader().SetTerrainPalette(m_AtGlobe.m_TerElevTex);
		ari.re->GLSL().TerrainLitShader().SetTerrainLookup(m_AtGlobe.m_TexLookup);
		ari.re->GLSL().TerrainLitShader().SetTerrainLook(GetTerrainLook(*this, m_AtGlobe.m_MaxAltMSL, m_AtGlobe.m_MinAltMSL, false, false));
		ari.re->GLSL().TerrainLitShader().SetTerrainMorph(groundPos / groundPos.Length(), (float)g_Au.DetailedTerrainRangeFt(),
				g_Au.ClassicGroundTextures() ? 0.f : 1.f);
		ari.re->GLSL().TerrainLitShader().SetAltitudeNoiseFactor(m_AtGlobe.AltNoiseFactor(AltitudeIncrement()/3));
		ari.re->GLSL().TerrainLitShader().SetFog(fogDensity, fogR, fogG, fogB);

		// Ambient light
		ari.re->GLSL().TerrainLitShader().SetAmbientLight(ambientLight);
		const QColor& c = AuGLLight::ColorSodiumVapor();
		ari.re->GLSL().TerrainLitShader().SetCityAmbientLight(c.redF() * (float)AuGLLight::AmbientLitCity(),
				c.greenF() * (float)AuGLLight::AmbientLitCity(),
				c.blueF() * (float)AuGLLight::AmbientLitCity());

		ari.re->GLSL().TerrainLitShader().SetShadowBodiesLocal(model);

		// Suns
		for(int sunIndex=0; sunIndex<MAX_SUNS; sunIndex++)
		{
			// Sun location was stored in eye space. Shaders want it in the space of this object for lighting calculations.
			const AuGLSun& sun = ari.re->Sun(sunIndex);
			AuPoint sunLoc = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);	// Sun location relative to me.

			// Configure shader for object space lighting.
			ari.re->GLSL().TerrainLitShader().SetSun(sunIndex, sun.m_Enabled, sun.m_Attenuation, sun.m_ColorR, sun.m_ColorG,
					sun.m_ColorB, sunLoc.x, sunLoc.y, sunLoc.z, sun.m_DiskRadius);
		}

		// Point lights
		for(unsigned int lightIndex=0; lightIndex<ari.re->MaxLights(); lightIndex++)
		{
			// Light location was stored in eye space. Shaders want it in the space of this object for lighting calculations.
			const AuGLLight& light = ari.re->Light(lightIndex);
			AuPoint lightLoc = model.UnProject(light.m_Position);					// Light location relative to me.
			AuPoint spotDir;
			if(!light.m_Direction.IsZero())
				spotDir = model.UnProjectVector(light.m_Direction);					// Light direction relative to me.

			// Configure shader for object space lighting.
			ari.re->GLSL().TerrainLitShader().SetLight(lightIndex, light.m_bEnabled, light.m_kL, light.m_kQ, light.m_ColorR,
					light.m_ColorG, light.m_ColorB, lightLoc.x, lightLoc.y, lightLoc.z,
					light.m_cosOuter, light.m_cosInner, spotDir.x, spotDir.y, spotDir.z);
		}

		// Display highly tessellated globe VAOs.
		const AuViewFrustum terrainFrustum(projection);
		double altSpan = fabs(m_AtGlobe.m_MaxAltMSL) + fabs(m_AtGlobe.m_MinAltMSL) + 50*FeetPerMeter();
		int vidx=0;
		QVector<AuTerrainDraw> terrainDraws;
		for(QList<AuGlobeTerrainTriCen>::const_iterator tti = m_AtGlobe.m_TerrainTris.cbegin();
				tti != m_AtGlobe.m_TerrainTris.cend(); tti++, vidx++)
		{
			// When they are close enough, we show the high tessellation VAO of the surface triangle.
			double d0 = (*tti).m_Loc0.Distance2(groundPos);
			double d1 = (*tti).m_Loc1.Distance2(groundPos);
			double d2 = (*tti).m_Loc2.Distance2(groundPos);
			if(d0 < g_Au.DetailedTerrainRangeFt2() ||
					d1 < g_Au.DetailedTerrainRangeFt2() ||
					d2 < g_Au.DetailedTerrainRangeFt2())
			{
				// Triangle location is close enough to see high level of detail.
				countAttempted++;
				unordered_map<int, AuGLTriVAO, AuTriHash>::iterator vi = m_AtGlobe.m_TriVAOs.find(vidx);
				if(vi == m_AtGlobe.m_TriVAOs.end() || !(*vi).second.VAO() || !(*vi).second.IsValid())
				{
					// Request high tessellation VAO of surface triangle from model maker thread.
					// We could get none, or the same invalid one back, again until the nu model becomes valid.
					AuGLTriVAO vao;
					ari.mm.GlobeModelTri(*ari.re, vao, this, vidx, *tti, m_AtGlobe.m_MaxAltMSL, m_AtGlobe.m_MinAltMSL);
					if(vao.VAO())
					{
						// Got a VAO, could be invalid but still usable.
						vi = m_AtGlobe.m_TriVAOs.find(vidx);
						GLuint before = vi != m_AtGlobe.m_TriVAOs.end() ? (*vi).second.VAO() : 0;
						if(vi != m_AtGlobe.m_TriVAOs.end())
							m_AtGlobe.m_TriVAOs.erase(vi);
						vi = m_AtGlobe.m_TriVAOs.insert(pair<int, AuGLTriVAO>(vidx, vao)).first;
						if(before != vao.VAO())
							AuTerrainShadowSerial()++;
						m_AtGlobe.m_TriWait.remove(vidx);
					}
					else
						m_AtGlobe.m_TriWait.insert(vidx);	// Remember that the VAO was requested so we can delete it.
				}
				AuPoint patchCen = ((*tti).m_Loc0 + (*tti).m_Loc1 + (*tti).m_Loc2) / 3;
				double patchReach = MAX(MAX(patchCen.Distance((*tti).m_Loc2), patchCen.Distance((*tti).m_Loc1)),
						patchCen.Distance((*tti).m_Loc0)) + altSpan;
				if(vi != m_AtGlobe.m_TriVAOs.end() && !TerrainPatchSeen(terrainFrustum, model, (*vi).second, patchCen, patchReach))
					countShown++;
				else if(vi != m_AtGlobe.m_TriVAOs.end())
				{
					AuTerrainDraw td;
					td.m_Vao = &(*vi).second;
					td.m_Gap = (*vi).second.HasBound()
							? (*vi).second.BoundCenter().Distance(viewerPos) - (*vi).second.BoundRadius() :
							patchCen.Distance(viewerPos) - patchReach;
					td.m_Lod = TerrainDetailLod((*vi).second, viewerPos);
					terrainDraws.append(td);
					countShown++;
				}
			}
			else if(timeForCleanup)
			{
				// Terrain patch is far enough away to kill it. Otherwise they build up.
				m_AtGlobe.DeleteGlobeTriVAO(Id(), vidx, ari.mm);
			}
		}
		DrawTerrainNearFirst(terrainDraws);
		ari.re->GLSL().TerrainLitShader().Deselect();
	}
	//AuGLTexture::OutputGlError("DaWorldGlobe::RenderAtGlobe finished terrain patches.");

	// Select clipping parameters to omit the fragments of the globe that are within the highly tessellated globe arc of the
	// viewer's position.
	float clipCos;
	AuPoint clipUp;
	if((float)countShown/(float)countAttempted < .7071f)
	{
		// We did not draw all of the highly tessellated ground patches. Don't make a hole until they are all present.
		clipCos = 1;											// No clipping when there are no highly tessellated VAOs ready yet.
	}
	else
	{
		// We drew all of the highly tessellated ground patches we wanted to display. Set clipping to cut out the circle.
		float arcAngle = g_Au.DetailedTerrainRangeFt() / radius;	// Angle of arc to the detailed terrain creation range.
		clipCos = cosf(arcAngle);
		clipUp = viewerPos;
		clipUp.Unit();
	}
#define SUN_SHADOW_CLIP_STEP_FT 250.
	AuPoint shadowClipUp = clipUp;
	if(clipCos < 1.f && m_SunShadowClipCos == clipCos && m_SunShadowLowVAO == m_AtGlobe.m_Low.VAO() &&
			m_SunShadowClipUp.Dot(clipUp) > cos(SUN_SHADOW_CLIP_STEP_FT/radius))
		shadowClipUp = m_SunShadowClipUp;
	if(m_SunShadowClipCos != clipCos || m_SunShadowClipUp.x != shadowClipUp.x || m_SunShadowClipUp.y != shadowClipUp.y ||
			m_SunShadowClipUp.z != shadowClipUp.z || m_SunShadowLowVAO != m_AtGlobe.m_Low.VAO())
		AuTerrainShadowSerial()++;
	m_SunShadowClipCos = clipCos;
	m_SunShadowClipUp = shadowClipUp;
	m_SunShadowLowVAO = m_AtGlobe.m_Low.VAO();

	//qDebug() << "DaWorldGlobe::RenderAtGlobe" << Id() << Name() << "attempted" << countAttempted << "shown" << countShown
		//<< "clipCos" << clipCos;

	// Render low tessellation of globe model, with shader configured to omit the portion near the viewer.
	if(CanHaveFlora())
	{
		//qDebug() << "GlobeLitFloraShader" << m_AtGlobe.m_MinAltMSL << m_AtGlobe.m_MaxAltMSL << m_AtGlobe.m_TexLookup;
		// Flora shader.
		ari.re->GLSL().GlobeLitFloraShader().Select();
		ari.re->GLSL().GlobeLitFloraShader().SetProjectionModelView(projection * model);
		ari.re->GLSL().GlobeLitFloraShader().SetNoiseTexture(s_TexNoise);
		ari.re->GLSL().GlobeLitFloraShader().SetSnowTexture(s_TexTerPalette[WORLDTEX_SnowModerate]);
		ari.re->GLSL().GlobeLitFloraShader().SetTerrainPalette(m_AtGlobe.m_TerElevTex);
		ari.re->GLSL().GlobeLitFloraShader().SetGrassTexture(m_glTexGrass);
		ari.re->GLSL().GlobeLitFloraShader().SetTerrainLookup(m_AtGlobe.m_TexLookup);
		ari.re->GLSL().GlobeLitFloraShader().SetTerrainLook(GetTerrainLook(*this, m_AtGlobe.m_MaxAltMSL, m_AtGlobe.m_MinAltMSL, false, false));
		ari.re->GLSL().GlobeLitFloraShader().SetAltitudeNoiseFactor(m_AtGlobe.AltNoiseFactor(AltitudeIncrement()/3));
		ari.re->GLSL().GlobeLitFloraShader().SetFog(fogDensity, fogR, fogG, fogB);
		ari.re->GLSL().GlobeLitFloraShader().SetClip(clipCos, clipUp.x, clipUp.y, clipUp.z);

		// Ambient light
		ari.re->GLSL().GlobeLitFloraShader().SetAmbientLight(ambientLight);

		ari.re->GLSL().GlobeLitFloraShader().SetShadowBodiesLocal(model);

		// Suns
		for(int sunIndex=0; sunIndex<MAX_SUNS; sunIndex++)
		{
			// Sun location was stored in eye space. Shaders want it in the space of this object for lighting calculations.
			const AuGLSun& sun = ari.re->Sun(sunIndex);
			AuPoint sunLoc = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);	// Sun location relative to me.

			// Configure shader for object space lighting.
			ari.re->GLSL().GlobeLitFloraShader().SetSun(sunIndex, sun.m_Enabled, sun.m_Attenuation, sun.m_ColorR, sun.m_ColorG,
					sun.m_ColorB, sunLoc.x, sunLoc.y, sunLoc.z, sun.m_DiskRadius);
		}
		//AuGLTexture::OutputGlError("DaWorldGlobe::RenderAtGlobe lit.");

		// Display low tessellation of globe.
		m_AtGlobe.m_Low.SelectGL();
		m_AtGlobe.m_Low.DrawGL();
		m_AtGlobe.m_Low.DeselectGL();
		//AuGLTexture::OutputGlError("DaWorldGlobe::RenderAtGlobe rendered.");
		ari.re->GLSL().GlobeLitFloraShader().Deselect();
		//AuGLTexture::OutputGlError("DaWorldGlobe::RenderAtGlobe deselect.");
	}
	else
	{
		// No flora shader.
		ari.re->GLSL().GlobeLitShader().Select();
		ari.re->GLSL().GlobeLitShader().SetProjectionModelView(projection * model);
		ari.re->GLSL().GlobeLitShader().SetNoiseTexture(s_TexNoise);
		ari.re->GLSL().GlobeLitShader().SetSnowTexture(s_TexTerPalette[WORLDTEX_SnowModerate]);
		ari.re->GLSL().GlobeLitShader().SetTerrainPalette(m_AtGlobe.m_TerElevTex);
		ari.re->GLSL().GlobeLitShader().SetTerrainLookup(m_AtGlobe.m_TexLookup);
		ari.re->GLSL().GlobeLitShader().SetTerrainLook(GetTerrainLook(*this, m_AtGlobe.m_MaxAltMSL, m_AtGlobe.m_MinAltMSL, false, false));
		ari.re->GLSL().GlobeLitShader().SetAltitudeNoiseFactor(m_AtGlobe.AltNoiseFactor(AltitudeIncrement()/3));
		ari.re->GLSL().GlobeLitShader().SetFog(fogDensity, fogR, fogG, fogB);
		ari.re->GLSL().GlobeLitShader().SetClip(clipCos, clipUp.x, clipUp.y, clipUp.z);

		// Ambient light
		ari.re->GLSL().GlobeLitShader().SetAmbientLight(ambientLight);

		ari.re->GLSL().GlobeLitShader().SetShadowBodiesLocal(model);

		// Suns
		for(int sunIndex=0; sunIndex<MAX_SUNS; sunIndex++)
		{
			// Sun location was stored in eye space. Shaders want it in the space of this object for lighting calculations.
			const AuGLSun& sun = ari.re->Sun(sunIndex);
			AuPoint sunLoc = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);	// Sun location relative to me.

			// Configure shader for object space lighting.
			ari.re->GLSL().GlobeLitShader().SetSun(sunIndex, sun.m_Enabled, sun.m_Attenuation, sun.m_ColorR, sun.m_ColorG,
					sun.m_ColorB, sunLoc.x, sunLoc.y, sunLoc.z, sun.m_DiskRadius);
		}

		// Display low tessellation of globe.
		m_AtGlobe.m_Low.SelectGL();
		m_AtGlobe.m_Low.DrawGL();
		m_AtGlobe.m_Low.DeselectGL();
		ari.re->GLSL().GlobeLitShader().Deselect();
	}
	//AuGLTexture::OutputGlError("DaWorldGlobe::RenderAtGlobe finished globe.");

	// Delete terrain triangle VAOs that get too old so we don't keep too many of them around.
	m_AtGlobe.DeleteOldGlobeTriVAOs(Id(), ari.mm);

//#if !defined(QT_NO_DEBUG)
	//glPolygonMode(GL_BACK, GL_FILL);
	//glEnable(GL_CULL_FACE);
//#endif
}

static AuGLVAO* PlantVAO(const DaWorldGlobe& world, AuGLEffects& re, DePlanetFlora& flora, AuGLVAO** vaosHigh, AuGLVAO** vaosFar,
		AuPlantJobs*& plantJobs, AuPlantUploads& pendingUploads, const AuResKey& resKey, const AuGlobeFlora& plant,
		const AuPoint& viewPt, bool tree, bool light)
{
	AuGLVAO*& slot = (light ? vaosFar : vaosHigh)[plant.m_VAOIndex];
	if(!slot)
		slot = new AuGLVAO;
	if(!slot->VAO())
	{
		AuDice dice;
		dice.Seed(world.GenSeed() + plant.m_VAOIndex);
		if(!flora.NewPalette())
		{
			AuCpuDetailScope plantSync(AuPerfTimers::CD_PlantSync);
			if(tree)
				flora.CreateTreeVAO(re, *slot, resKey.LatitudeRegion(), plant.m_CID, dice, light ? 1 : 2);
			else
				flora.CreateShrubVAO(re, *slot, resKey.LatitudeRegion(), plant.m_CID, dice, light ? 1 : 2);
		}
		else
		{
			AuPlantJobs& pj = GetPlantJobs(plantJobs);
			int key = plant.m_VAOIndex * 2 + (light ? 1 : 0);
			AuPlantJob* job = pj.m_Jobs.value(key);
			if(!job)
			{
				job = new AuPlantJob(&flora, tree, resKey.LatitudeRegion(), plant.m_CID, dice, light ? 1 : 2, true);
				pj.m_Jobs.insert(key, job);
				pj.Start(job, AuPlantJobs::DistancePriority(viewPt.Length2()));
				AuPlantStats::Get().jobsStarted++;
			}
			else if(job->m_Done.loadAcquire())
				pendingUploads.Note(key, slot, job, viewPt.Length2());
			else if(job->m_Done.loadAcquire() && AuGLModelMaker::UploadAllowed())
			{
				QElapsedTimer upload;
				upload.start();
				if(job->m_Packed)
					DeFlora::UploadIndexedVAO(re, *slot, job->m_Mesh);
				else
					DeFlora::CreateIndexedVAOFromTriangles(re, *slot, job->m_Tris);
				AuGLModelMaker::UploadDone(upload.nsecsElapsed());
				AuPerfTimers::AddDetail(AuPerfTimers::CD_PlantUpload, upload.nsecsElapsed());
				plantJobs->SetBounds(key, job);
				plantJobs->m_Jobs.remove(key);
				delete job;
			}
		}
	}
	return slot;
}

void DaWorldGlobe::RenderFlora(const AuMatrix4x4& projection, const AuMatrix4x4& model, AuGLEffects& re, AuGLModelMaker& mm,
		const AuPoint& viewerPos, float ambientLight, float fogDensity, float fogR, float fogG, float fogB)
{
	AuGpuPassScope gpuPass(AuPerfTimers::GP_Plants);
	if(g_Au.m_DebugSwitches & 0x00000200)
		return;
	AuPlantStats::LogSecond();

	AuGlobeLLF viewerLL;
	//if(!LLOfLoc(viewerLL, viewerPos))
		//return;
	LLOfLoc(viewerLL, viewerPos);	// There are no invalid loc to LL conversions on a globe.

	Q_ASSERT(m_pFlora);
	if(!m_FloraVAOsHigh)
	{
		// We will create a static array big enough for every possible VAO. We will only create the individual VAOs as they are
		// referenced so we don't do all that grunt work at once.
		int maxFlora = PLANT_VAOS * AuFloraDNA::Zones * (1 + ZONE_TREES + ZONE_SHRUBS) * ResourceZones();
		m_FloraVAOsHigh = new AuGLVAO*[maxFlora];
		AuGLVAO** pvao = m_FloraVAOsHigh;
		for(int fauna=0; fauna<maxFlora; fauna++, pvao++)
			*pvao = 0;
	}
	if(!m_FloraVAOsFar)
	{
		int maxFlora = PLANT_VAOS * AuFloraDNA::Zones * (1 + ZONE_TREES + ZONE_SHRUBS) * ResourceZones();
		m_FloraVAOsFar = new AuGLVAO*[maxFlora];
		for(int flora=0; flora<maxFlora; flora++)
			m_FloraVAOsFar[flora] = 0;
	}

	// Determine wind vectors.
	AuPoint vup = -GravityDir(viewerPos);
	AuPoint windVec[10];
	// Get wind force and direction from planet's weather model or enclosure.
	QPointF wind = WindAt(viewerLL);
	if(wind.x() != 0.f || wind.y() != 0.f)
	{
		AuPoint w(wind.x(), wind.y());
		float windDir = w.ArcTangent_2D();
		if(m_WindDir > 100)
			m_WindDir = windDir;
		else
		{
			float diff = windDir - m_WindDir;
			if(diff < -PIf)
				diff += PIf*2;
			else if(diff > PIf)
				diff -= PIf*2;

			if(diff > DEG2RADf)
				m_WindDir += DEG2RADf/10.f;
			else if(diff < -DEG2RADf)
				m_WindDir -= DEG2RADf/10.f;
			else
				m_WindDir = windDir;
			//qDebug() << "DaWorldGlobe::RenderFlora windDir" << (windDir*RAD2DEGf) << "wind" << wind << "diff" << (diff*RAD2DEGf);
		}
		float windForce = w.Length();	// miles per hour
		windForce = sqrtf(windForce / 100);
		if(windForce > 1)
			windForce = 1;
		if(m_WindForce < 0)
			m_WindForce = windForce;
		else
		{
			float diff = windForce - m_WindForce;
			if(diff > .001f)
				m_WindForce += .001f;
			else if(diff < -.001f)
				m_WindForce -= .001f;
			else
				m_WindForce = windForce;
			//qDebug() << "windForce" << windForce << "wind" << wind << "diff" << diff;
		}

		// Calculate wind vector.
		AuPoint vnorth(0,0,1);
		AuPoint veast = vnorth.Cross(vup);
		veast.Unit(m_WindForce);			// Wind vec pointing east.
		AuMatrix4x4 tWind;
		tWind.RotateAxis(m_WindDir, vup);
		AuPoint vwind = tWind.Project(veast);

		// Project wind vector into eye space for the shader.
		vwind = model.ProjectVector(vwind);

		// Now calculate ten individual wind vectors based on the nominal wind.
		float time = AuTime::CurrentMinCycle() * 60.f;	// 0 to 60 seconds.
		float period = 10;		// seconds per cycle
		float periods = time/period;
		for(int iwv=0; iwv<10; iwv++)
		{
			float force = sinf(periods * PIf*2) * 2;
			if(force < 0)
				force /= 2.f;		// Spring back a little weaker.
			windVec[iwv] = vwind * force;
			periods += .1f;			// Offset each wind vector from the next
		}
	}
	else
	{
		for(int iwv=0; iwv<10; iwv++)
			windVec[iwv] = AuPoint(0,0);
	}

	for(int iwv=0; iwv<10; iwv++)
		s_SunShadowWind[iwv] = windVec[iwv];

	// Place plants in the environment.
	// Calculate location of viewer on the ground.
	AuPoint groundPos = GetSurfaceLocation(viewerLL);
	if(m_FloraViewer.Distance2(groundPos) > 50*FeetPerMeter()*50*FeetPerMeter())
	{
		//qDebug() << "DaWorldGlobe::RenderFlora" << *this << this << "dist" << m_FloraViewer.Distance(groundPos)
			//<< "updating flora" << "Enclosures" << HasEnclosure();
		// mm returns plants when it is ready
		if(!m_FloraJobPending)
		{
			m_FloraJobGen = m_FloraGen;
			m_FloraJobPending = true;
		}
		AuCpuDetailScope plantSync(AuPerfTimers::CD_PlantSync);
		if(mm.CreateFlora(this, groundPos, m_Grass, m_Shrubs, m_Trees, m_AquaticGrass, m_AquaticShrubs))
		{
			// Model maker is instructed to delete the plant distribution model. We have what we need. When the viewer moves far
			// enough, we'll ask for a nu plant distribution model. They're too transient to keep around.
			m_FloraJobPending = false;
			if(m_FloraJobGen == m_FloraGen)
				m_FloraViewer = groundPos;						// mm updates viewer pos with pos of actual plant distribution
			mm.DeleteFloraModel(Id());
		}
	}

//#if !defined(QT_NO_DEBUG)
	//glDisable(GL_CULL_FACE);
	//glPolygonMode(GL_BACK, GL_LINE);
//#endif

	re.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

	re.GLSL().FloraShader().Select(projection, re);
	re.GLSL().FloraShader().SetModelView(model);				// Model view matrix of the globe.
	re.GLSL().FloraShader().SetFog(fogDensity, fogR, fogG, fogB);

	// Globe position in eye space is needed to calculate sun over-the-horizon effect.
	AuPoint globeP = model.Project(AuPoint(0,0));
	re.GLSL().FloraShader().SetGlobeLocation(globeP.x, globeP.y, globeP.z);

	// Ambient light
	re.GLSL().FloraShader().SetAmbientLight(ambientLight, ambientLight, ambientLight);
	AuPoint ambientUp = model.ProjectVector(vup);				// Up vector in eye space for spherical ambient light calc.
	re.GLSL().FloraShader().SetAmbientLightUp(ambientUp.x, ambientUp.y, ambientUp.z);

	// Configure glow state.
	float glowR, glowG, glowB;
	if(!m_Grass.isEmpty())
	{
		// All grass is the same specie so we only do this once for the grass.
		// We also do not apply city ambient light glow to grass because it's too numerous.
		glowR = (*m_Grass.begin()).m_GlowR;
		glowG = (*m_Grass.begin()).m_GlowG;
		glowB = (*m_Grass.begin()).m_GlowB;
	}
	else
	{
		glowR = 0;
		glowG = 0;
		glowB = 0;
	}
	float plantAlpha = 1.f, curPlantAlpha = 1.f;
	re.GLSL().FloraShader().SetGlowAlpha(glowR, glowG, glowB, plantAlpha);

	int resourceZone = -1;
	int windIndex = -1;
	AuGLVAO* curvao = 0;

	bool newFlora = g_Au.NewFlora();
	AuPlantUploads pendingUploads;
	bool instancing = true;
	AuFloraInstances instances;
	const AuViewFrustum frustum(projection);
	double gfadeDist = g_Au.GrassViewRangeFt() * .8;				// Distance at which plants start to become transparent
	double gfadeRange = g_Au.GrassViewRangeFt() - gfadeDist;
	m_FloraOccluders.Begin(*this, groundPos, g_Au.TreeViewRangeFt() + 100*FeetPerMeter());
	const AuFloraBounds* occBounds = m_PlantJobs ? &m_PlantJobs->m_Bounds : 0;
	for(QMap<AuResKey, AuGlobeFlora>::const_iterator gi = m_Grass.cbegin(); gi != m_Grass.cend(); gi++)
	{
		double dist2 = (*gi).Location().Distance2(groundPos);
		if(dist2 <= g_Au.GrassViewRangeFt2() && m_FloraOccluders.Hidden(*gi, AuFloraOccluders::Grass, occBounds))
			continue;
		if(dist2 > g_Au.GrassViewRangeFt2())
			continue;												// Grass is too far away from the viewer.
		if(dist2 > 4*4)
		{
			// Clip when too far behind the viewer.
			AuPoint viewPt = model.Project((*gi).Location());
			if(viewPt.z > 0)
				continue;
			if(instancing && !frustum.Sees(viewPt, s_GrassReach))
				continue;	// Grass is behind viewer.
		}

		// Calculate alpha based on distance from viewer.
		double dist = sqrt(dist2);
		if(dist > gfadeDist)
			plantAlpha = 1.f - (float)((dist - gfadeDist)/gfadeRange);
		else
			plantAlpha = 1.f;

		// Insure we have the appropriate texture loaded based on resource zone.
		// This MUST be completed before we create the 3D model of the plant.
		if((*gi).m_ResourceZone != resourceZone)
		{
			resourceZone = (*gi).m_ResourceZone;
			if(!m_pFlora[resourceZone].Texture())
			{
				CreateFloraTextures(re, resourceZone);
				if(!m_pFlora[resourceZone].Texture())
					continue;
			}
			re.GLSL().FloraShader().SetTexture(m_pFlora[resourceZone].Texture());
		}
		if(!m_pFlora[resourceZone].Texture())
			continue;

		// Configure glow.
		if((*gi).m_GlowR != glowR || (*gi).m_GlowG != glowG || (*gi).m_GlowB != glowB || plantAlpha != curPlantAlpha)
		{
			glowR = (*gi).m_GlowR;
			glowG = (*gi).m_GlowG;
			glowB = (*gi).m_GlowB;
			curPlantAlpha = plantAlpha;
			re.GLSL().FloraShader().SetGlowAlpha(glowR, glowG, glowB, plantAlpha);
			if(plantAlpha >= 1.f)
				re.glDisable(GL_BLEND);
			else
				re.glEnable(GL_BLEND);
		}

		// Select a wind vector for the plant.
		if((*gi).m_WindIndex != windIndex)
		{
			windIndex = (*gi).m_WindIndex;
			re.GLSL().FloraShader().SetForceVector(windVec[windIndex].x, windVec[windIndex].y, windVec[windIndex].z);
		}

		// Insure we have the specific VAO that is referenced.
		AuGLVAO* vao = m_FloraVAOsHigh[(*gi).m_VAOIndex];
		if(!vao || !vao->VAO())
		{
			// Create the specific VAO model we need.
			if(!vao)
			{
				vao = new AuGLVAO;
				m_FloraVAOsHigh[(*gi).m_VAOIndex] = vao;
			}

			// Create VAO of typical grass.
			AuDice dice;
			dice.Seed(GenSeed() + (*gi).m_VAOIndex);
			AuCpuDetailScope plantSync(AuPerfTimers::CD_PlantSync);
			m_pFlora[resourceZone].CreateGroundCoverVAO(re, *vao, gi.key().LatitudeRegion(), dice, 2);
		}

		Q_ASSERT(vao->VAO());

		if(instancing && plantAlpha >= 1.f &&
				instances.Add(vao, resourceZone, (*gi).Transform(), (*gi).m_GlowR, (*gi).m_GlowG, (*gi).m_GlowB, (*gi).m_WindIndex))
			continue;

		// Multiply by model matrix to place the plant in the view.
		re.GLSL().FloraShader().SetPlantMatrix((*gi).Transform());

		if(vao != curvao)
		{
			if(curvao)
				curvao->DeselectGL();
			vao->SelectGL();
			curvao = vao;
		}
		vao->DrawGL();
	}

	if(curvao)
	{
		curvao->DeselectGL();
		curvao = 0;
	}

	float ambR = ambientLight;
	float ambG = ambientLight;
	float ambB = ambientLight;

	for(QMap<AuResKey, AuGlobeFlora>::iterator gi = m_Shrubs.begin(); gi != m_Shrubs.end(); gi++)
	{
		if(m_FloraOccluders.Hidden(*gi, AuFloraOccluders::Shrub, occBounds))
			continue;
		// Calculate alpha based on position in the scene.
		AuPoint viewPt = model.Project((*gi).Location());
		float plantAlpha = (*gi).ViewAlpha(33, viewPt, groundPos, g_Au.ShrubViewRangeFt2(), 50);
		if(plantAlpha <= 0.)
			continue;

		// Insure we have the appropriate texture loaded based on resource zone.
		// This MUST be completed before we create the 3D model of the plant.
		if((*gi).m_ResourceZone != resourceZone)
		{
			resourceZone = (*gi).m_ResourceZone;
			if(!m_pFlora[resourceZone].Texture())
			{
				CreateFloraTextures(re, resourceZone);
				if(!m_pFlora[resourceZone].Texture())
					continue;
			}
			re.GLSL().FloraShader().SetTexture(m_pFlora[resourceZone].Texture());
		}
		if(!m_pFlora[resourceZone].Texture())
			continue;

		if(instancing && !frustum.Sees(viewPt, s_ShrubReach))
			continue;
		float lightShare = newFlora ? FloraLodBlend(sqrtf((float)viewPt.Length2()), FloraLodFt(false)) : 0.f;

		if(instancing && plantAlpha >= 1.f && (*gi).m_CityR == 0 && (*gi).m_CityG == 0 && (*gi).m_CityB == 0 &&
				instances.Room(lightShare > 0.f && lightShare < 1.f ? 2 : 1))
		{
			const AuMatrix4x4& t = (*gi).Transform();
			AuGLVAO* fullVao = lightShare < 1.f ? PlantVAO(*this, re, m_pFlora[resourceZone], m_FloraVAOsHigh,
					m_FloraVAOsFar, m_PlantJobs, pendingUploads, gi.key(), *gi, viewPt, false, false) : 0;
			AuGLVAO* lightVao = lightShare > 0.f ? PlantVAO(*this, re, m_pFlora[resourceZone], m_FloraVAOsHigh,
					m_FloraVAOsFar, m_PlantJobs, pendingUploads, gi.key(), *gi, viewPt, false, true) : 0;
			if(fullVao && !fullVao->VAO())
				fullVao = 0;
			if(lightVao && !lightVao->VAO())
				lightVao = 0;
			float fullFade = lightShare, lightFade = lightShare < 1.f ? -lightShare : 0.f;
			if(!fullVao || !lightVao)
			{
				fullFade = 0.f;
				lightFade = 0.f;
				if(!fullVao && !lightVao)
				{
					AuGLVAO* other = (lightShare < 1.f ? m_FloraVAOsFar : m_FloraVAOsHigh)[(*gi).m_VAOIndex];
					if(other && other->VAO())
					{
						if(lightShare < 1.f)
							lightVao = other;
						else
							fullVao = other;
					}
				}
			}
			if(fullVao)
				instances.Add(fullVao, resourceZone, t, (*gi).m_GlowR, (*gi).m_GlowG, (*gi).m_GlowB, (*gi).m_WindIndex, fullFade);
			if(lightVao)
				instances.Add(lightVao, resourceZone, t, (*gi).m_GlowR, (*gi).m_GlowG, (*gi).m_GlowB, (*gi).m_WindIndex, lightFade, true);
			continue;
		}

		// Configure ambient light.
		float iambR = ambientLight + (*gi).m_CityR;
		float iambG = ambientLight + (*gi).m_CityG;
		float iambB = ambientLight + (*gi).m_CityB;
		if(iambR != ambR || iambG != ambG || iambB != ambB)
		{
			ambR = iambR;
			ambG = iambG;
			ambB = iambB;
			re.GLSL().FloraShader().SetAmbientLight(ambR, ambG, ambB);
		}

		// Configure glow.
		if((*gi).m_GlowR != glowR || (*gi).m_GlowG != glowG || (*gi).m_GlowB != glowB || plantAlpha != curPlantAlpha)
		{
			glowR = (*gi).m_GlowR;
			glowG = (*gi).m_GlowG;
			glowB = (*gi).m_GlowB;
			curPlantAlpha = plantAlpha;
			re.GLSL().FloraShader().SetGlowAlpha(glowR, glowG, glowB, plantAlpha);
			if(plantAlpha >= 1.f)
				re.glDisable(GL_BLEND);
			else
				re.glEnable(GL_BLEND);
		}

		// Select a wind vector for the plant.
		if((*gi).m_WindIndex != windIndex)
		{
			windIndex = (*gi).m_WindIndex;
			re.GLSL().FloraShader().SetForceVector(windVec[windIndex].x, windVec[windIndex].y, windVec[windIndex].z);
		}

		// Insure we have the specific VAO that is referenced.

		AuGLVAO* vao = PlantVAO(*this, re, m_pFlora[resourceZone], m_FloraVAOsHigh,
					m_FloraVAOsFar, m_PlantJobs, pendingUploads, gi.key(), *gi, viewPt, false, lightShare >= .5f);
		if(!vao->VAO())
			continue;
			// Create the specific VAO model we need.

			// Create VAO of typical shrub.


		// Multiply by model matrix to place the plant in the view.
		re.GLSL().FloraShader().SetPlantMatrix((*gi).Transform());

		if(vao != curvao)
		{
			if(curvao)
				curvao->DeselectGL();
			vao->SelectGL();
			curvao = vao;
		}
		vao->DrawGL();
	}

	if(curvao)
	{
		curvao->DeselectGL();
		curvao = 0;
	}

	for(QMap<AuResKey, AuGlobeTree>::iterator gi = m_Trees.begin(); gi != m_Trees.end(); gi++)
	{
		if(m_FloraOccluders.Hidden(*gi, AuFloraOccluders::Tree, occBounds, (*gi).TrunkLength()))
			continue;

		// Calculate alpha based on position in the scene.
		AuPoint viewPt = model.Project((*gi).Location());
		AuPoint crownPt;
		double crownReach;
		FloraCrownSphere(*gi, (*gi).TrunkLength(), occBounds, s_TreeReach, model, crownPt, crownReach);
		float plantAlpha = (*gi).ViewAlpha(33, viewPt, groundPos, g_Au.TreeViewRangeFt2(), 1000000000.f);
		if(plantAlpha <= 0.)
			continue;

		// Insure we have the appropriate texture loaded based on resource zone.
		// This MUST be completed before we create the 3D model of the plant.
		if((*gi).m_ResourceZone != resourceZone)
		{
			resourceZone = (*gi).m_ResourceZone;
			if(!m_pFlora[resourceZone].Texture())
			{
				CreateFloraTextures(re, resourceZone);
				if(!m_pFlora[resourceZone].Texture())
					continue;
			}
			re.GLSL().FloraShader().SetTexture(m_pFlora[resourceZone].Texture());
		}
		if(!m_pFlora[resourceZone].Texture())
			continue;

		if(instancing && !frustum.Sees(crownPt, crownReach))
			continue;
		float lightShare = newFlora ? FloraLodBlend(sqrtf((float)viewPt.Length2()), FloraLodFt(true)) : 0.f;

		if(instancing && plantAlpha >= 1.f && (*gi).m_CityR == 0 && (*gi).m_CityG == 0 && (*gi).m_CityB == 0 &&
				instances.Room(lightShare > 0.f && lightShare < 1.f ? 2 : 1))
		{
			const AuMatrix4x4& t = (*gi).Transform();
			AuGLVAO* fullVao = lightShare < 1.f ? PlantVAO(*this, re, m_pFlora[resourceZone], m_FloraVAOsHigh,
					m_FloraVAOsFar, m_PlantJobs, pendingUploads, gi.key(), *gi, viewPt, true, false) : 0;
			AuGLVAO* lightVao = lightShare > 0.f ? PlantVAO(*this, re, m_pFlora[resourceZone], m_FloraVAOsHigh,
					m_FloraVAOsFar, m_PlantJobs, pendingUploads, gi.key(), *gi, viewPt, true, true) : 0;
			if(fullVao && !fullVao->VAO())
				fullVao = 0;
			if(lightVao && !lightVao->VAO())
				lightVao = 0;
			float fullFade = lightShare, lightFade = lightShare < 1.f ? -lightShare : 0.f;
			if(!fullVao || !lightVao)
			{
				fullFade = 0.f;
				lightFade = 0.f;
				if(!fullVao && !lightVao)
				{
					AuGLVAO* other = (lightShare < 1.f ? m_FloraVAOsFar : m_FloraVAOsHigh)[(*gi).m_VAOIndex];
					if(other && other->VAO())
					{
						if(lightShare < 1.f)
							lightVao = other;
						else
							fullVao = other;
					}
				}
			}
			if(fullVao)
				instances.Add(fullVao, resourceZone, t, (*gi).m_GlowR, (*gi).m_GlowG, (*gi).m_GlowB, (*gi).m_WindIndex, fullFade);
			if(lightVao)
				instances.Add(lightVao, resourceZone, t, (*gi).m_GlowR, (*gi).m_GlowG, (*gi).m_GlowB, (*gi).m_WindIndex, lightFade, true);
			continue;
		}

		// Configure ambient light.
		float iambR = ambientLight + (*gi).m_CityR;
		float iambG = ambientLight + (*gi).m_CityG;
		float iambB = ambientLight + (*gi).m_CityB;
		if(iambR != ambR || iambG != ambG || iambB != ambB)
		{
			ambR = iambR;
			ambG = iambG;
			ambB = iambB;
			re.GLSL().FloraShader().SetAmbientLight(ambR, ambG, ambB);
		}

		// Configure glow.
		if((*gi).m_GlowR != glowR || (*gi).m_GlowG != glowG || (*gi).m_GlowB != glowB || plantAlpha != curPlantAlpha)
		{
			glowR = (*gi).m_GlowR;
			glowG = (*gi).m_GlowG;
			glowB = (*gi).m_GlowB;
			curPlantAlpha = plantAlpha;
			re.GLSL().FloraShader().SetGlowAlpha(glowR, glowG, glowB, plantAlpha);
			if(plantAlpha >= 1.f)
				re.glDisable(GL_BLEND);
			else
				re.glEnable(GL_BLEND);
		}

		// Select a wind vector for the plant.
		if((*gi).m_WindIndex != windIndex)
		{
			windIndex = (*gi).m_WindIndex;
			re.GLSL().FloraShader().SetForceVector(windVec[windIndex].x, windVec[windIndex].y, windVec[windIndex].z);
		}

		// Insure we have the specific VAO that is referenced.

		AuGLVAO* vao = PlantVAO(*this, re, m_pFlora[resourceZone], m_FloraVAOsHigh,
					m_FloraVAOsFar, m_PlantJobs, pendingUploads, gi.key(), *gi, viewPt, true, lightShare >= .5f);
		if(!vao->VAO())
			continue;
			// Create the specific VAO model we need.

			// Create VAO of typical tree.


		// Multiply by model matrix to place the plant in the view.
		re.GLSL().FloraShader().SetPlantMatrix((*gi).Transform());

		if(vao != curvao)
		{
			if(curvao)
				curvao->DeselectGL();
			vao->SelectGL();
			curvao = vao;
		}
		vao->DrawGL();
	}

	if(curvao)
	{
		curvao->DeselectGL();
		curvao = 0;
	}

	if(m_PlantJobs)
		pendingUploads.Upload(re, *m_PlantJobs);

	if(!instances.IsEmpty())
	{
		if(curvao)
		{
			curvao->DeselectGL();
			curvao = 0;
		}
		re.GLSL().FloraShader().SetAmbientLight(ambientLight, ambientLight, ambientLight);
		re.GLSL().FloraShader().SetGlowAlpha(0, 0, 0, 1.f);
		re.glDisable(GL_BLEND);
		re.GLSL().FloraShader().SetForceVectors(windVec);
		DePlanetFlora* flora = m_pFlora;
		const AuFloraTextures texture(flora);

		GLint depthFunc = GL_LESS;
		re.glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
		re.GLSL().FloraShader().SetDepthPass(true);
		instances.Draw(re, re.GLSL().FloraShader(), texture, true, false, 0);
		re.GLSL().FloraShader().SetDepthPass(false);
		re.glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
		instances.Draw(re, re.GLSL().FloraShader(), texture, false, false, 1);

		AuGLSLFlora& shade = re.GLSL().FloraShadeShader();
		shade.Select(projection, re);
		shade.SetModelView(model);
		shade.SetFog(fogDensity, fogR, fogG, fogB);
		shade.SetGlobeLocation(globeP.x, globeP.y, globeP.z);
		shade.SetAmbientLight(ambientLight, ambientLight, ambientLight);
		shade.SetAmbientLightUp(ambientUp.x, ambientUp.y, ambientUp.z);
		shade.SetGlowAlpha(0, 0, 0, 1.f);
		shade.SetForceVectors(windVec);
		re.glDepthFunc(GL_EQUAL);
		re.glDepthMask(GL_FALSE);
		instances.Draw(re, shade, texture, false, true, 0);
		re.glDepthMask(GL_TRUE);
		re.glDepthFunc(depthFunc);
		shade.Deselect();
	}

	re.GLSL().FloraShader().Deselect();

	// Aquatic plants
	if(!m_AquaticGrass.empty() || !m_AquaticShrubs.empty())
	{
		// Create water current vectors by scaling down the wind vectors.
		AuPoint waterVec[10];
		for(int iwv=0; iwv<10; iwv++)
			waterVec[iwv] = windVec[iwv]/2;

		re.GLSL().AquaticFloraShader().Select(projection, re);
		re.GLSL().AquaticFloraShader().SetModelView(model);				// Model view matrix of the globe.
		re.GLSL().AquaticFloraShader().SetFog(fogDensity, fogR, fogG, fogB);

		// Globe position in eye space is needed to calculate sun over-the-horizon effect.
		re.GLSL().AquaticFloraShader().SetGlobeLocation(globeP.x, globeP.y, globeP.z);

		// Ambient light
		re.GLSL().AquaticFloraShader().SetAmbientLight(ambientLight, ambientLight, ambientLight);
		re.GLSL().AquaticFloraShader().SetAmbientLightUp(ambientUp.x, ambientUp.y, ambientUp.z);

		float plantAlpha = 1.f, curPlantAlpha = 1.f;
		int resourceZone = -1;
		int windIndex = -1;
		AuGLVAO* curvao = 0;
		if(!m_AquaticGrass.empty())
		{
			// Configure glow state.
			// All grass is the same specie so we only do this once for the grass.
			// We also do not apply city ambient light glow to grass because it's too numerous.
			glowR = (*m_AquaticGrass.begin()).m_GlowR;
			glowG = (*m_AquaticGrass.begin()).m_GlowG;
			glowB = (*m_AquaticGrass.begin()).m_GlowB;
			re.GLSL().AquaticFloraShader().SetGlowAlpha(glowR, glowG, glowB, plantAlpha);

			for(QMap<AuResKey, AuGlobeFlora>::const_iterator gi = m_AquaticGrass.cbegin(); gi != m_AquaticGrass.cend(); gi++)
			{
				double dist2 = (*gi).Location().Distance2(groundPos);
				if(dist2 > g_Au.GrassViewRangeFt2())
					continue;												// Grass is too far away from the viewer.
				if(dist2 > 4*4)
				{
					// Clip when too far behind the viewer.
					AuPoint viewPt = model.Project((*gi).Location());
					if(viewPt.z > 0)
						continue;	// Grass is behind viewer.
				}

				// Calculate alpha based on distance from viewer.
				double dist = sqrt(dist2);
				if(dist > gfadeDist)
					plantAlpha = 1.f - (float)((dist - gfadeDist)/gfadeRange);
				else
					plantAlpha = 1.f;

				// Insure we have the appropriate texture loaded based on resource zone.
				// This MUST be completed before we create the 3D model of the plant.
				if((*gi).m_ResourceZone != resourceZone)
				{
					resourceZone = (*gi).m_ResourceZone;
					if(!m_pFlora[resourceZone].Texture())
					{
						CreateFloraTextures(re, resourceZone);
						if(!m_pFlora[resourceZone].Texture())
							continue;
					}
					re.GLSL().AquaticFloraShader().SetTexture(m_pFlora[resourceZone].Texture());
				}
				if(!m_pFlora[resourceZone].Texture())
					continue;

				// Configure glow.
				if((*gi).m_GlowR != glowR || (*gi).m_GlowG != glowG || (*gi).m_GlowB != glowB || plantAlpha != curPlantAlpha)
				{
					glowR = (*gi).m_GlowR;
					glowG = (*gi).m_GlowG;
					glowB = (*gi).m_GlowB;
					curPlantAlpha = plantAlpha;
					re.GLSL().AquaticFloraShader().SetGlowAlpha(glowR, glowG, glowB, plantAlpha);
					if(plantAlpha >= 1.f)
						re.glDisable(GL_BLEND);
					else
						re.glEnable(GL_BLEND);
				}

				// Select a wind vector for the plant.
				if((*gi).m_WindIndex != windIndex)
				{
					windIndex = (*gi).m_WindIndex;
					re.GLSL().AquaticFloraShader().SetForceVector(waterVec[windIndex].x, waterVec[windIndex].y, waterVec[windIndex].z);
				}

				// Insure we have the specific VAO that is referenced.
				AuGLVAO* vao = m_FloraVAOsHigh[(*gi).m_VAOIndex];
				if(!vao || !vao->VAO())
				{
					// Create the specific VAO model we need.
					if(!vao)
					{
						vao = new AuGLVAO;
						m_FloraVAOsHigh[(*gi).m_VAOIndex] = vao;
					}

					// Create VAO of typical grass.
					AuDice dice;
					dice.Seed(GenSeed() + (*gi).m_VAOIndex);
					AuCpuDetailScope plantSync(AuPerfTimers::CD_PlantSync);
					m_pFlora[resourceZone].CreateGroundCoverVAO(re, *vao, gi.key().LatitudeRegion(), dice, 2);
				}

				Q_ASSERT(vao->VAO());

				// Multiply by model matrix to place the plant in the view.
				re.GLSL().AquaticFloraShader().SetPlantMatrix((*gi).Transform());

				if(vao != curvao)
				{
					if(curvao)
						curvao->DeselectGL();
					vao->SelectGL();
					curvao = vao;
				}
				vao->DrawGL();
			}

			if(curvao)
			{
				curvao->DeselectGL();
				curvao = 0;
			}
		}
		else
		{
			glowR = 0;
			glowG = 0;
			glowB = 0;
			re.GLSL().AquaticFloraShader().SetGlowAlpha(glowR, glowG, glowB, plantAlpha);
		}

		if(!m_AquaticShrubs.empty())
		{
			float ambR = ambientLight;
			float ambG = ambientLight;
			float ambB = ambientLight;

			for(QMap<AuResKey, AuGlobeFlora>::iterator gi = m_AquaticShrubs.begin(); gi != m_AquaticShrubs.end(); gi++)
			{
				// Calculate alpha based on position in the scene.
				AuPoint viewPt = model.Project((*gi).Location());
				float plantAlpha = (*gi).ViewAlpha(33, viewPt, groundPos, g_Au.ShrubViewRangeFt2(), 50);
				if(plantAlpha <= 0.)
					continue;

				// Insure we have the appropriate texture loaded based on resource zone.
				// This MUST be completed before we create the 3D model of the plant.
				if((*gi).m_ResourceZone != resourceZone)
				{
					resourceZone = (*gi).m_ResourceZone;
					if(!m_pFlora[resourceZone].Texture())
					{
						CreateFloraTextures(re, resourceZone);
						if(!m_pFlora[resourceZone].Texture())
							continue;
					}
					re.GLSL().AquaticFloraShader().SetTexture(m_pFlora[resourceZone].Texture());
				}
				if(!m_pFlora[resourceZone].Texture())
					continue;

				// Configure ambient light.
				float iambR = ambientLight + (*gi).m_CityR;
				float iambG = ambientLight + (*gi).m_CityG;
				float iambB = ambientLight + (*gi).m_CityB;
				if(iambR != ambR || iambG != ambG || iambB != ambB)
				{
					ambR = iambR;
					ambG = iambG;
					ambB = iambB;
					re.GLSL().AquaticFloraShader().SetAmbientLight(ambR, ambG, ambB);
				}

				// Configure glow.
				if((*gi).m_GlowR != glowR || (*gi).m_GlowG != glowG || (*gi).m_GlowB != glowB || plantAlpha != curPlantAlpha)
				{
					glowR = (*gi).m_GlowR;
					glowG = (*gi).m_GlowG;
					glowB = (*gi).m_GlowB;
					curPlantAlpha = plantAlpha;
					re.GLSL().AquaticFloraShader().SetGlowAlpha(glowR, glowG, glowB, plantAlpha);
					if(plantAlpha >= 1.f)
						re.glDisable(GL_BLEND);
					else
						re.glEnable(GL_BLEND);
				}

				// Select a wind vector for the plant.
				if((*gi).m_WindIndex != windIndex)
				{
					windIndex = (*gi).m_WindIndex;
					re.GLSL().AquaticFloraShader().SetForceVector(waterVec[windIndex].x, waterVec[windIndex].y, waterVec[windIndex].z);
				}

				// Insure we have the specific VAO that is referenced.
				AuGLVAO* vao = m_FloraVAOsHigh[(*gi).m_VAOIndex];
				if(!vao || !vao->VAO())
				{
					// Create the specific VAO model we need.
					if(!vao)
					{
						vao = new AuGLVAO;
						m_FloraVAOsHigh[(*gi).m_VAOIndex] = vao;
					}

					// Create VAO of typical shrub.
					AuDice dice;
					dice.Seed(GenSeed() + (*gi).m_VAOIndex);
					m_pFlora[resourceZone].CreateShrubVAO(re, *vao, gi.key().LatitudeRegion(), (*gi).m_CID, dice, 2);
				}

				Q_ASSERT(vao->VAO());

				// Multiply by model matrix to place the plant in the view.
				re.GLSL().AquaticFloraShader().SetPlantMatrix((*gi).Transform());

				if(vao != curvao)
				{
					if(curvao)
						curvao->DeselectGL();
					vao->SelectGL();
					curvao = vao;
				}
				vao->DrawGL();
			}

			if(curvao)
			{
				curvao->DeselectGL();
				curvao = 0;
			}
		}

		// There are no aquatic trees.
		re.GLSL().AquaticFloraShader().Deselect();
	}

	re.glDisable(GL_BLEND);
//#if !defined(QT_NO_DEBUG)
	//glPolygonMode(GL_BACK, GL_FILL);
	//glEnable(GL_CULL_FACE);
//#endif
}

void DaWorldGlobe::RenderRocks(const AuMatrix4x4& projection, const AuMatrix4x4& model, AuGLEffects& re, AuGLModelMaker& mm,
		const AuPoint& viewerPos, float ambientLight, float fogDensity, float fogR, float fogG, float fogB)
{
	AuGpuPassScope gpuPass(AuPerfTimers::GP_Plants);
	if(g_Au.m_DebugSwitches & 0x10000000)
		return;
	if(!m_RockVAOs)
	{
		// We will create a static array big enough for every possible VAO. We will only create the individual VAOs as they are
		// referenced so we don't do all that grunt work at once.
		int maxRocks = DpRock::RockTypes();
		m_RockVAOs = new AuGLVAO*[maxRocks];
		AuGLVAO** pvao = m_RockVAOs;
		for(int rock=0; rock<maxRocks; rock++, pvao++)
			*pvao = 0;
	}

	// Place rocks in the environment.
	// Calculate location of viewer on the ground.
	AuGlobeLL viewerLL;
	LLOfLoc(viewerLL, viewerPos);
	AuPoint vup = -GravityDir(viewerPos);
	AuPoint groundPos = GetSurfaceLocation(viewerLL);
	if(m_RockViewer.Distance2(groundPos) > 50*FeetPerMeter()*50*FeetPerMeter())
	{
		//qDebug() << "DaWorldGlobe::RenderRocks" << Id() << Name() << "dist" << m_RockViewer.Distance(groundPos)
			//<< "updating rocks...";
		AuCpuDetailScope plantSync(AuPerfTimers::CD_PlantSync);
		if(mm.CreateRocks(this, groundPos, m_Rocks))
		{
			// Model maker is instructed to delete the rock distribution model. We have what we need. When the viewer moves far
			// enough, we'll ask for a nu rock distribution model. They're too transient to keep around.
			m_RockViewer = groundPos;
			m_OverlayRocks.clear();
			mm.DeleteRockModel(Id());
			//qDebug() << "DaWorldGlobe::RenderRocks" << Id() << Name() << "updated" << m_Rocks.count() << "rocks";
		}
	}

//#if !defined(QT_NO_DEBUG)
	//glDisable(GL_CULL_FACE);
	//glPolygonMode(GL_BACK, GL_LINE);
//#endif

	re.glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

	re.GLSL().RockShader().Select(projection, re);
	re.GLSL().RockShader().SetModelView(model);				// Model view matrix of the globe.
	re.GLSL().RockShader().SetFog(fogDensity, fogR, fogG, fogB);
	re.GLSL().RockShader().SetTexture(s_TexRock);

	// Globe position in eye space is needed to calculate sun over-the-horizon effect.
	AuPoint globeP = model.Project(AuPoint(0,0));
	re.GLSL().RockShader().SetGlobeLocation(globeP.x, globeP.y, globeP.z);

	// Ambient light
	re.GLSL().RockShader().SetAmbientLight(ambientLight, ambientLight, ambientLight);
	AuPoint ambientUp = model.ProjectVector(vup);				// Up vector in eye space for spherical ambient light calc.
	re.GLSL().RockShader().SetAmbientLightUp(ambientUp.x, ambientUp.y, ambientUp.z);

	// Configure glow state.
	float glowR=0, glowG=0, glowB=0;
	float rockAlpha = 1.f, curRockAlpha = 1.f;
	re.GLSL().RockShader().SetGlowAlpha(glowR, glowG, glowB, rockAlpha);

	float ambR = ambientLight;
	float ambG = ambientLight;
	float ambB = ambientLight;

	AuRockInstances instances;
	QVector<QPair<QMap<AuResKey, AuGlobeRock>::iterator, float> > blended;
	for(QMap<AuResKey, AuGlobeRock>::iterator gi = m_Rocks.begin(); gi != m_Rocks.end(); gi++)
	{
		// Calculate alpha based on position in the scene.
		AuPoint viewPt = model.Project((*gi).Location());
		float rockAlpha = (*gi).ViewAlpha(33, viewPt, groundPos, g_Au.RockViewRangeFt2(), 20);
		if(rockAlpha <= 0.)
			continue;

		// Insure we have the specific VAO that is referenced.
		AuGLVAO* vao = m_RockVAOs[(*gi).m_VAOIndex];
		if(!vao)
		{
			// Create a vao.
			vao = new AuGLVAO;
			m_RockVAOs[(*gi).m_VAOIndex] = vao;
		}

		if(!vao->VAO())
		{
			// Create the specific VAO model we need.
			AuCpuDetailScope plantSync(AuPerfTimers::CD_PlantSync);
			(*gi).CreateVAO(re, *vao);
		}
		if(!vao->VAO())
			continue;

		if(rockAlpha >= 1.f && instances.Add(vao, ambientLight + (*gi).m_CityR, ambientLight + (*gi).m_CityG,
				ambientLight + (*gi).m_CityB, (*gi).m_GlowR, (*gi).m_GlowG, (*gi).m_GlowB, (*gi).Transform()))
			continue;
		blended.append(qMakePair(gi, rockAlpha));
	}

	if(!instances.IsEmpty())
	{
		re.glDisable(GL_BLEND);
		instances.Draw(re, re.GLSL().RockShader());
		re.GLSL().RockShader().SetAmbientLight(ambR, ambG, ambB);
		re.GLSL().RockShader().SetGlowAlpha(glowR, glowG, glowB, curRockAlpha);
	}

	AuGLVAO* curvao = 0;
	for(int bi=0; bi<blended.count(); bi++)
	{
		QMap<AuResKey, AuGlobeRock>::iterator gi = blended.at(bi).first;
		float rockAlpha = blended.at(bi).second;

		// Configure ambient light.
		float iambR = ambientLight + (*gi).m_CityR;
		float iambG = ambientLight + (*gi).m_CityG;
		float iambB = ambientLight + (*gi).m_CityB;
		if(iambR != ambR || iambG != ambG || iambB != ambB)
		{
			ambR = iambR;
			ambG = iambG;
			ambB = iambB;
			re.GLSL().RockShader().SetAmbientLight(ambR, ambG, ambB);
		}

		// Configure glow.
		if((*gi).m_GlowR != glowR || (*gi).m_GlowG != glowG || (*gi).m_GlowB != glowB || rockAlpha != curRockAlpha)
		{
			glowR = (*gi).m_GlowR;
			glowG = (*gi).m_GlowG;
			glowB = (*gi).m_GlowB;
			curRockAlpha = rockAlpha;
			re.GLSL().RockShader().SetGlowAlpha(glowR, glowG, glowB, rockAlpha);
			if(rockAlpha >= 1.f)
				re.glDisable(GL_BLEND);
			else
				re.glEnable(GL_BLEND);
		}

		AuGLVAO* vao = m_RockVAOs[(*gi).m_VAOIndex];

		// Multiply by model matrix to place the rock in the view.
		re.GLSL().RockShader().SetRockMatrix((*gi).Transform());

		if(vao != curvao)
		{
			if(curvao)
				curvao->DeselectGL();
			vao->SelectGL();
			curvao = vao;
		}
		vao->DrawGL();
	}

	if(curvao)
	{
		curvao->DeselectGL();
		curvao = 0;
	}

	re.GLSL().RockShader().Deselect();

	re.glDisable(GL_BLEND);
//#if !defined(QT_NO_DEBUG)
	//glPolygonMode(GL_BACK, GL_FILL);
	//glEnable(GL_CULL_FACE);
//#endif
}

void DaWorldGlobe::RenderHenges(const AuMatrix4x4& projection, const AuMatrix4x4& model, AuAtomRenderInfo& ari,
		float ambientR, float ambientG, float ambientB, float fogDensity, float fogR, float fogG, float fogB)
{
	// Check to see if we have any henges before doing this work.
	if(!HasHenge())
		return;

	if(!m_HengeColumn)
	{
		// Start loading the 3ds model using a worker thread.
		QString modelFile = ":data/mHengeColumn.3ds";
		if(!QFile::exists(modelFile))
			modelFile = ":data/BoltCube.3dsX";			// The model file does not exist so substitute with the bold cube.
		// This does not create the open gl display list.
		m_HengeColumn = dynamic_cast<Au3dsGLSLModelInstance*>(ari.Models().LoadModelThreaded(modelFile, true, 1));
	}
	else if(!m_HengeColumn->HasGLModel())
		m_HengeColumn->GLModel(*ari.re);				// GL display list isn't done yet. Attempt to create the GL display list.

	if(!m_HengeFirePit)
	{
		// Start loading the 3ds model using a worker thread.
		QString modelFile = ":data/mHengeFirePit.3ds";
		if(!QFile::exists(modelFile))
			modelFile = ":data/BoltCube.3dsX";			// The model file does not exist so substitute with the bold cube.
		// This does not create the open gl display list.
		m_HengeFirePit = dynamic_cast<Au3dsGLSLModelInstance*>(ari.Models().LoadModelThreaded(modelFile, true, 1));
	}
	else if(!m_HengeFirePit->HasGLModel())
		m_HengeFirePit->GLModel(*ari.re);				// GL display list isn't done yet. Attempt to create the GL display list.

	if(!m_HengeRock)
	{
		// Start loading the 3ds model using a worker thread.
		QString modelFile = ":data/mHengeRock.3ds";
		if(!QFile::exists(modelFile))
			modelFile = ":data/BoltCube.3dsX";			// The model file does not exist so substitute with the bold cube.
		// This does not create the open gl display list.
		m_HengeRock = dynamic_cast<Au3dsGLSLModelInstance*>(ari.Models().LoadModelThreaded(modelFile, true, 1));
	}
	else if(!m_HengeRock->HasGLModel())
		m_HengeRock->GLModel(*ari.re);					// GL display list isn't done yet. Attempt to create the GL display list.

	AuPoint globeP = model.Translation();		// Globe's position in eye space.

	const AuGeologicalFeatures& geof = LockGeologicalFeatures();
	for(AuGeologicalFeatures::const_iterator gi = geof.cbegin(); gi != geof.cend(); gi++)
	{
		const AuGeoHenge* henge = dynamic_cast<const AuGeoHenge*>(*gi);
		if(!henge)
			continue;

		AuPoint hengeCenterLoc = LocOfLL(henge->LL(), henge->CentralSlabAltitudeMSL());
		AuPoint hpx = model.Project(hengeCenterLoc);	// Henge location in eye space.
		if(hpx.Length2() > 1000*FeetPerMeter() * 1000*FeetPerMeter())
			continue;					// We don't need to see henges too far away.

		// Create a genseed so each henge on the same planet is not identical.
		quint32 genSeed = GenSeed() + hengeCenterLoc.x + hengeCenterLoc.y + hengeCenterLoc.z;
		AuDice dice;
		dice.Seed(genSeed);

		AuPoint hengeUpVec = -GravityDir(hengeCenterLoc);
		AuMatrix4x4 hengeM(model);
		hengeM.Translate(hengeCenterLoc);
		hengeM *= AuPoint(0,0,1).GetAlignmentTransform(hengeUpVec);

		// Draw the fire pit at the center.
		AuPoint ambientUp = model.ProjectVector(hengeUpVec);
		AuPoint px = hengeM.Translation();
		if(px.z < 10)
			m_HengeFirePit->RenderGLSLModelTexFogGlobe(projection, hengeM, *ari.re, globeP, ambientR, ambientG, ambientB, ambientUp,
					false, fogDensity, fogR, fogG, fogB);

		int rockCount = henge->CentralSlabCount();
		double rockRad = henge->CentralSlabRadius();
		int colCount = henge->OuterRingColumnCount();
		double colRad = henge->OuterRingRadius();

		// Draw a ring of central slab stones.
		for(int rock=0; rock<rockCount; rock++)
		{
			double ang = rock * PI*2 / rockCount;
			double x = cos(ang) * rockRad;
			double y = sin(ang) * rockRad;

			AuMatrix4x4 rockM(hengeM);
			int orient = dice.Roll(1,100);
			if(orient <= 15)
			{
				// Slab sunken and tilted.
				rockM.Translate(x, y, -dice.Roll(1,40,20)/10.);	// Sunken
				rockM.RotateZ(ang);

				// Tilted
				rockM.RotateY(dice.Roll(1,150,-75)*DEG2RAD);
				rockM.RotateX(dice.Roll(1,150,-75)*DEG2RAD);
			}
			else if(orient <= (100-15)/2)
			{
				// Flipped vertically and properly aligned.
				rockM.Translate(x, y, 13 - .5);
				rockM.RotateY(PI);
				rockM.RotateZ(-ang);
			}
			else
			{
				// Properly aligned.
				rockM.Translate(x, y, 0 - .5);
				rockM.RotateZ(ang);
			}

			// Skip rocks behind the viewer.
			AuPoint px = rockM.Translation();
			if(px.z > 0)
				continue;

			m_HengeRock->RenderGLSLModelTexFogGlobe(projection, rockM, *ari.re, globeP, ambientR, ambientG, ambientB, ambientUp,
					false, fogDensity, fogR, fogG, fogB);
		}

		// Draw a ring of outer columns with lintels.
		double cola = PI*2/colCount;
		for(int col=0; col<colCount; col++)
		{
			double ang = cola * col;
			double x = cos(ang) * colRad;
			double y = sin(ang) * colRad;

			AuMatrix4x4 colM(hengeM);
			int orient = dice.Roll(1,100);
			if(orient <= 25)
			{
				// Lintel missing. Flip the column so the lintel is hidden under ground.
				colM.Translate(x, y, 8);
				colM.RotateY(PI);
				colM.RotateZ(-(ang - PI/2) - cola/2);
			}
			else
			{
				// Lintel present.
				colM.Translate(x, y, 0);
				colM.RotateZ(ang + PI/2 + cola/2);
			}

			// Skip columns behind the viewer.
			AuPoint px = colM.Translation();
			if(px.z > 0)
				continue;

			m_HengeColumn->RenderGLSLModelTexFogGlobe(projection, colM, *ari.re, globeP, ambientR, ambientG, ambientB, ambientUp,
					false, fogDensity, fogR, fogG, fogB);
		}
	}
	UnlockGeologicalFeatures();
}

void DaWorldGlobe::CreateGrass(QMap<AuResKey, AuGlobeFlora>& grass, QMap<AuResKey, AuGlobeFlora>& aquaticgrass,
		const AuPoint& groundLoc, const AuPoint& vx, const AuPoint& vy, quint32 worldGenSeed, int floraGlow) const
{
	const float userDensity = g_Au.GroundCoverQty() / 5000.f;
	//qDebug() << "DaWorldGlobe::CreateGrass userDensity" << userDensity;
	if(userDensity == 0)
		return;

	const double radius = GlobeRadius();
	int eqDivs = (int)(radius*2*PI);							// Circumference of globe in whole feet.
	eqDivs /= 3;												// 3' spacing for grass at highest density.

	const int range = g_Au.GrassViewRangeFt() + 50*FeetPerMeter();
	const float rangeOct = range * 1.414f;

	AuGlobeFlora plant;
	plant.m_CID = CID_Invalid;									// Not needed for grass.
	plant.m_FadeAlpha = 0.f;
	QMap<AuGlobeLL, bool> alreadyChecked;
	unsigned int randF = worldGenSeed % 12;						// Select the random number algorithm for noise.
	for(int ix=-range; ix<range; ix+=2)
	{
		AuPoint vxv = vx*ix;
		for(int iy=-range; iy<range; iy+=2)
		{
			if(abs(ix) + abs(iy) > rangeOct)
				continue;				// Octagon shaped area is close enough to a circle without the math.

			// Calculate ground location in a way that is consistent for everyone, regardless of where they are standing.
			// This also prevents bunching at the poles that results from using longitude latitude incremented grids.
			AuPoint plantLoc = groundLoc + vxv + vy*iy;
			AuGlobeLL plantLL;
			if(!LLOfLoc(plantLL, plantLoc))
				continue;

			plantLL = RoundedGlobeLoc(plantLL, eqDivs);	// As if tessellated to 2' increments at equator.
			if(alreadyChecked.contains(plantLL))
				continue;
			alreadyChecked.insert(plantLL, true);

			// Calculate location at ground level. This also determines if the location falls within a development site that hides
			// certain resources.
			bool aquaticPlant = false;
			bool hideRocks, hideShrubs, hideTrees;
			int hideGrass;
			WORLDTEX_TYPE pavementType;
			COMMODITYID farmShrub, orchardTree;
			double farmShrubMSL, orchardTreeMSL;
			plantLoc = plantLL.GlobeLocation(radius + TerrainAltitudeMSLPave(plantLL, hideRocks, hideGrass, hideShrubs, hideTrees,
						pavementType, farmShrub, farmShrubMSL, orchardTree, orchardTreeMSL));
			if(hideGrass == 1)
				continue;				// No grass at all.
			else if(hideGrass != 3)
			{
				// Test plant density at plantLL.
				// Flora density bands can be seen in the grass texture on the ground, which has 8 intensities.
				// 0 = Desert
				// 1 = Grasslands
				// 2 = Shrublands
				// 3 = Light forest and shrubs
				// 4-7 = Increasing forest, decreasing shrubs.
				float vegPercent;	// veg density present in the range of 0 to 1
				double plantAltMSL = TerrainAltitudeMSL(plantLL);
				int irrigated = IsIrrigated(plantLL);
				if(HasEnclosure())
				{
					int inEnclosure = InEnclosure(plantLL, plantAltMSL);
					if(inEnclosure < 0)
						inEnclosure = 0;
					if(plantAltMSL < 0 && inEnclosure != 2)
						aquaticPlant = true;	// Undersea enclosures have no water.
					else
						aquaticPlant = false;
					vegPercent = VegetationAt(plantLL, plantAltMSL, inEnclosure, irrigated)/100.f;
				}
				else
				{
					if(plantAltMSL < 0)
						aquaticPlant = true;
					else
						aquaticPlant = false;
					vegPercent = VegetationAt(plantLL, plantAltMSL, false, irrigated)/100.f;
				}
				if(vegPercent < 1.f/8.f)
					continue;										// No grass in desert.

				// Grass is most abundant where there is no vegetation and least abundant in the midst of heavy vegetation.
				float grassPercent = 1.f - vegPercent + .2f;
				grassPercent *= userDensity;						// Modulate with user density setting.

				// Generate a coherent noise factor for a clumpy distribution density. Range is -1 to 1.
				float densityN = AuNoiseF::CoherentNoise(randF, ceilf(plantLL.Longitude()*10000), ceilf(plantLL.Latitude()*10000));
				if(fabs(densityN) >= grassPercent)
					continue;
			}

			// Generate a random noise factor for rotation and sub vao index. Range is -1 to 1
			float intN = AuNoiseF::IntegerNoise(randF, ceilf(plantLL.Longitude()*10000), ceilf(plantLL.Latitude()*10000));

			AuFloraDNA::ZONE latRegion = LatitudeRegion(plantLL.Latitude());
			plant.m_ResourceZone = ResourceZone(plantLL.Longitude());
			QColor glowColor(0, 0, 0);
			plant.m_GlowR = glowColor.redF();
			plant.m_GlowG = glowColor.greenF();
			plant.m_GlowB = glowColor.blueF();
			float rotZ = intN * PIf;
			float scale;
			if(hideGrass == 2)
				scale = .5f + intN/20.f;	// Shorten the grass to a uniform shortened length; don't remove it entirely.
			else if(hideGrass == 3)
				scale = .25f + intN/20.f;	// Shorten the grass to a uniform mowed length; don't remove it entirely.
			else
				scale = 1 + intN/5.f;
			plant.SetPosition(plantLoc, -GravityDir(plantLoc), rotZ, 1, 1, scale);
			int plantVAOIndex = (int)((intN + 1.f) * PLANT_VAOS) % PLANT_VAOS;		// Range is 0 to (PLANT_VAOS-1)
			plant.m_VAOIndex = FloraVAOIndex(plant.m_ResourceZone, latRegion, 0, plantVAOIndex);
			plant.m_WindIndex = (int)((intN + 1.f) * 10) % 10;	// Range is 0 to 9

			if(aquaticPlant)
				aquaticgrass.insert(AuResKey(plant.m_VAOIndex, plant.m_ResourceZone, plantLL, latRegion, plant.m_WindIndex), plant);
			else
				grass.insert(AuResKey(plant.m_VAOIndex, plant.m_ResourceZone, plantLL, latRegion, plant.m_WindIndex), plant);
		}
	}
	//qDebug() << "DaWorldGlobe::CreateGrass" << grass.count();
}

void DaWorldGlobe::CreateShrubs(QMap<AuResKey, AuGlobeFlora>& shrubs, QMap<AuResKey, AuGlobeFlora>& aquaticshrubs,
		const AuPoint& groundLoc, const AuPoint& vx, const AuPoint& vy, quint32 worldGenSeed, int floraGlow) const
{
	const double radius = GlobeRadius();
	int eqDivs = (int)(radius*2*PI);							// Circumference of globe in whole feet.
	eqDivs /= 12;												// 12' spacing for shrubs at highest density.

	const int range = g_Au.ShrubViewRangeFt() + 100*FeetPerMeter();
	const float rangeOct = range * 1.414f;

	AuGlobeFlora plant;
	plant.m_FadeAlpha = 0.f;
	QMap<AuGlobeLL, bool> alreadyChecked;
	unsigned int randF = worldGenSeed % 12;						// Select the random number algorithm for noise.
	for(int ix=-range; ix<range; ix+=6)
	{
		AuPoint vxv = vx*ix;
		for(int iy=-range; iy<range; iy+=6)
		{
			if(abs(ix) + abs(iy) > rangeOct)
				continue;				// Octagon shaped area is close enough to a circle without the math.

			// Calculate ground location in a way that is consistent for everyone, regardless of where they are standing.
			// This also prevents bunching at the poles that results from using longitude latitude incremented grids.
			AuPoint plantLoc = groundLoc + vxv + vy*iy;
			AuGlobeLL plantLL;
			LLOfLoc(plantLL, plantLoc);
			plantLL = RoundedGlobeLoc(plantLL, eqDivs);	// As if tessellated to 12' increments at equator.
			if(alreadyChecked.contains(plantLL))
				continue;
			alreadyChecked.insert(plantLL, true);

			// Calculate location at ground level. This also determines if the location falls within a development site that hides
			// certain resources or cultivates certain plants.
			bool hideRocks, hideShrubs, hideTrees;
			int hideGrass;
			WORLDTEX_TYPE pavementType;
			COMMODITYID farmShrub, orchardTree;
			double farmShrubMSL, orchardTreeMSL;
			double plantMSL = TerrainAltitudeMSLPave(plantLL, hideRocks, hideGrass, hideShrubs, hideTrees, pavementType, farmShrub,
					farmShrubMSL, orchardTree, orchardTreeMSL);
			if(hideShrubs && farmShrub == CID_Invalid)
				continue;
			if(farmShrubMSL != 0)
				plantMSL = farmShrubMSL;	// Farm specified msl altitude of the shrub, must be on a platform.
			plantLoc = LocOfLL(plantLL, plantMSL);

			plant.m_CID = farmShrub;
			plant.m_Cultivated = plant.m_CID != CID_Invalid;
			bool aquaticPlant = false;
			if(plant.m_CID == CID_Invalid)
			{
				// No plant is cultivated here.
				// Check to see if there is a natural growing shrub at that grid location.
				plant.m_CID = SpotShrubAt(plantLL, worldGenSeed, aquaticPlant);
				if(plant.m_CID == CID_Invalid)
					continue;
			}

			// Determine city ambient light that falls on this thing.
			float cityAmbient = CityAmbientLight(plantLL.ToLLF(), pavementType);
			const QColor& c = AuGLLight::ColorSodiumVapor();
			plant.m_CityR = cityAmbient * c.redF() * (float)AuGLLight::AmbientLitCity();
			plant.m_CityG = cityAmbient * c.greenF() * (float)AuGLLight::AmbientLitCity();
			plant.m_CityB = cityAmbient * c.blueF() * (float)AuGLLight::AmbientLitCity();

			// Generate a random noise factor for rotation and sub vao index. Range is -1 to 1
			float intN = AuNoiseF::IntegerNoise(randF, ceilf(plantLL.Longitude()*10000), ceilf(plantLL.Latitude()*10000));

			int plantType = 1 + DeTerrainFlora::ShrubIndex(plant.m_CID);			// Grass is first (type 0).
			AuFloraDNA::ZONE latRegion = LatitudeRegion(plantLL.Latitude());
			plant.m_ResourceZone = ResourceZone(plantLL.Longitude());
			QColor glowColor(0, 0, 0);
			plant.m_GlowR = glowColor.redF();
			plant.m_GlowG = glowColor.greenF();
			plant.m_GlowB = glowColor.blueF();
			float rotZ = intN * PIf;
			float scale;
			if(farmShrub != CID_Invalid)
				scale = .75f;
			else
				scale = 1.3f + intN/2.f;
			plant.SetPosition(plantLoc, -GravityDir(plantLoc), rotZ, scale, scale, scale);
			int plantVAOIndex = (int)((intN + 1.f) * PLANT_VAOS) % PLANT_VAOS;		// Range is 0 to (PLANT_VAOS-1)
			plant.m_VAOIndex = FloraVAOIndex(plant.m_ResourceZone, latRegion, plantType, plantVAOIndex);
			plant.m_WindIndex = (int)((intN + 1.f) * 10) % 10;	// Range is 0 to 9

			if(aquaticPlant)
				aquaticshrubs.insert(AuResKey(plant.m_VAOIndex, plant.m_ResourceZone, plantLL, latRegion, plant.m_WindIndex),plant);
			else
				shrubs.insert(AuResKey(plant.m_VAOIndex, plant.m_ResourceZone, plantLL, latRegion, plant.m_WindIndex), plant);
		}
	}
	//qDebug() << "DaWorldGlobe::CreateShrubs" << shrubs.count();
}

void DaWorldGlobe::CreateTrees(QMap<AuResKey, AuGlobeTree>& trees, const AuPoint& groundLoc, const AuPoint& vx,
		const AuPoint& vy, quint32 worldGenSeed, int floraGlow) const
{
	const double radius = GlobeRadius();
	int eqDivs = (int)(radius*2*PI);							// Circumference of globe in whole feet.
	eqDivs /= 24;												// 24' spacing for trees at highest density.

	const int range = g_Au.TreeViewRangeFt() + 100*FeetPerMeter();
	const float rangeOct = range * 1.414f;

	AuGlobeTree plant;
	plant.m_FadeAlpha = 0.f;
	QMap<AuGlobeLL, bool> alreadyChecked;
	unsigned int randF = worldGenSeed % 12;						// Select the random number algorithm for noise.
	for(int ix=-range; ix<range; ix+=12)
	{
		AuPoint vxv = vx*ix;
		for(int iy=-range; iy<range; iy+=12)
		{
			if(abs(ix) + abs(iy) > rangeOct)
				continue;				// Octagon shaped area is close enough to a circle without the math.

			// Calculate ground location in a way that is consistent for everyone, regardless of where they are standing.
			// This also prevents bunching at the poles that results from using longitude latitude incremented grids.
			AuPoint plantLoc = groundLoc + vxv + vy*iy;
			AuGlobeLL plantLL;
			LLOfLoc(plantLL, plantLoc);
			plantLL = RoundedGlobeLoc(plantLL, eqDivs);	// As if tessellated to 24' increments at equator.
			if(alreadyChecked.contains(plantLL))
				continue;
			alreadyChecked.insert(plantLL, true);

			// Calculate location at ground level. This also determines if the location falls within a development site that hides
			// certain resources or cultivates certain plants.
			bool hideRocks, hideShrubs, hideTrees;
			int hideGrass;
			WORLDTEX_TYPE pavementType;
			COMMODITYID farmShrub, orchardTree;
			double farmShrubMSL, orchardTreeMSL;
			double plantMSL = TerrainAltitudeMSLPave(plantLL, hideRocks, hideGrass, hideShrubs, hideTrees, pavementType, farmShrub,
					farmShrubMSL, orchardTree, orchardTreeMSL);
			if(hideTrees && orchardTree == CID_Invalid)
				continue;
			if(orchardTreeMSL != 0)
				plantMSL = orchardTreeMSL;	// Orchard specified msl altitude of the tree, must be on a platform.
			plantLoc = LocOfLL(plantLL, plantMSL);

			plant.m_CID = orchardTree;
			plant.m_Cultivated = plant.m_CID != CID_Invalid;
			if(plant.m_CID == CID_Invalid)
			{
				// No plant is cultivated here.
				// Check to see if there is a natural growing tree at that grid location.
				plant.m_CID = SpotTreeAt(plantLL, worldGenSeed);
				if(plant.m_CID == CID_Invalid)
					continue;
				{
					unsigned int randJ = (worldGenSeed / 12 + 7) % 12;
					int jx = (int)ceilf(plantLL.Longitude()*10000), jy = (int)ceilf(plantLL.Latitude()*10000);
					double east = AuNoiseF::IntegerNoise(randJ, jx, jy) * 8.;
					double north = AuNoiseF::IntegerNoise((randJ + 3) % 12, jx, jy) * 8.;
					double cosLat = MAX(cos(plantLL.Latitude()), .05);
					AuGlobeLL jitterLL(plantLL.Longitude() + east / (radius * cosLat),
							MAX(MIN(PI/2, plantLL.Latitude() + north / radius), -PI/2));
					plantLoc = LocOfLL(jitterLL, TerrainAltitudeMSL(jitterLL));
				}
				{
					double crown = 10*FeetPerMeter();
					double near5 = 5*FeetPerMeter();
					double d = crown * .7071;
					const AuPoint around[12] = { vx*crown, vx*-crown, vy*crown, vy*-crown,
							(vx + vy)*d, (vx - vy)*d, (vy - vx)*d, (vx + vy)*-d,
							vx*near5, vx*-near5, vy*near5, vy*-near5 };
					bool overDevelopment = false;
					for(int ai=0; ai<12 && !overDevelopment; ai++)
					{
						AuGlobeLL edgeLL;
						LLOfLoc(edgeLL, plantLoc + around[ai]);
						bool edgeRocks, edgeShrubs, edgeTrees;
						int edgeGrass;
						WORLDTEX_TYPE edgePavement;
						COMMODITYID edgeShrub, edgeTree;
						double edgeShrubMSL, edgeTreeMSL;
						TerrainAltitudeMSLPave(edgeLL, edgeRocks, edgeGrass, edgeShrubs, edgeTrees, edgePavement, edgeShrub, edgeShrubMSL,
								edgeTree, edgeTreeMSL);
						overDevelopment = edgeTrees && edgeTree == CID_Invalid;
					}
					if(overDevelopment)
						continue;
				}
			}

			// Determine city ambient light that falls on this thing.
			float cityAmbient = CityAmbientLight(plantLL.ToLLF(), pavementType);
			const QColor& c = AuGLLight::ColorSodiumVapor();
			plant.m_CityR = cityAmbient * c.redF() * (float)AuGLLight::AmbientLitCity();
			plant.m_CityG = cityAmbient * c.greenF() * (float)AuGLLight::AmbientLitCity();
			plant.m_CityB = cityAmbient * c.blueF() * (float)AuGLLight::AmbientLitCity();

			// Generate a random noise factor for rotation and sub vao index. Range is -1 to 1
			float intN = AuNoiseF::IntegerNoise(randF, ceilf(plantLL.Longitude()*10000), ceilf(plantLL.Latitude()*10000));

			int plantType = 1 + ZONE_SHRUBS + DeTerrainFlora::TreeIndex(plant.m_CID);	// Grass and shrubs are first.
			AuFloraDNA::ZONE latRegion = LatitudeRegion(plantLL.Latitude());
			plant.m_ResourceZone = ResourceZone(plantLL.Longitude());
			QColor glowColor(0, 0, 0);
			plant.m_GlowR = glowColor.redF();
			plant.m_GlowG = glowColor.greenF();
			plant.m_GlowB = glowColor.blueF();
			float rotZ = intN * PIf;
			float scale;
			if(orchardTree != CID_Invalid)
				scale = .75f;
			else
				scale = 1.2f + intN/5.f;
			plant.SetPosition(plantLoc, -GravityDir(plantLoc), rotZ, scale, scale, scale);
			QueryTreeTrunkSize(plant.CommodityId(), plant.m_ResourceZone, latRegion, plant.m_TrunkLength, plant.m_TrunkRadius);
			int plantVAOIndex = (int)((intN + 1.f) * PLANT_VAOS) % PLANT_VAOS;		// Range is 0 to (PLANT_VAOS-1)
			plant.m_VAOIndex = FloraVAOIndex(plant.m_ResourceZone, latRegion, plantType, plantVAOIndex);
			plant.m_WindIndex = (int)((intN + 1.f) * 10) % 10;	// Range is 0 to 9

			trees.insert(AuResKey(plant.m_VAOIndex, plant.m_ResourceZone, plantLL, latRegion, plant.m_WindIndex), plant);
		}
	}
	//qDebug() << "DaWorldGlobe::CreateTrees" << trees.count();
}

namespace
{
const COMMODITYID c_DepositCIDs[AuDeposits::MIN_Count] = { CID_Ore, CID_Minerals, CID_Coal, CID_CrudeOil, CID_GoldOre, CID_Gems,
		CID_Crystals, CID_Radioactives };

const int c_DepositMapW = 1024, c_DepositMapH = 512, c_DepositMapSpread = 3;

struct AuDepositWorld
{
	AuDeposits::Ranks					ranks;
	QVector<QVector<double> >			abundance;
	QVector<double>						rate;
	QHash<qint64, QVector<AuDeposits::Cell> >	plans;
	std::vector<AuDeposits::Cell>		forced;
	QHash<int, qint8>					mapPix;
	QVector<QVector<QPair<int, double> > >	exotic;
	QVector<double>						rockTotal;
	QHash<int, int>						exoPix;
};

QMutex s_DepositLock;
QHash<quint64, AuDepositWorld*> s_DepositWorlds;

class AuGlobeDeposits
{
	const DaWorldGlobe&					m_World;
	quint32								m_Seed;
	bool								m_ByWater;
	double								m_TreeLine;
	double								m_Radius;
	quint64								m_Key;
	AuDepositWorld*						m_Data;
	bool								m_Owned;

public:
	AuGlobeDeposits(const DaWorldGlobe& world, quint32 seed, bool byWater) : m_World(world), m_Seed(seed), m_ByWater(byWater), m_Owned(false)
	{
		m_TreeLine = MAX((double)world.TreeLineMSL(), 1.);
		m_Radius = world.GlobeRadius();
		m_Key = ((quint64)world.Id().GetID() << 32) | (quint64)seed;
		s_DepositLock.lock();
		m_Data = s_DepositWorlds.value(m_Key, 0);
		s_DepositLock.unlock();
		if(m_Data)
			return;
		AuDepositWorld* data = new AuDepositWorld;
		m_Data = data;
		AuDeposits::MakeRanks(*this, data->ranks);
		int zones = world.ResourceZones();
		data->abundance.resize(zones);
		data->rate.resize(zones);
		data->exotic.reserve(zones);
		for(int z=0; z<zones; z++)
		{
			AuZoneResource res;
			world.QueryNaturalResources(res, z);
			QVector<double>& ab = data->abundance[z];
			ab.resize(AuDeposits::MIN_Count);
			ab[AuDeposits::MIN_Ore] = res.m_Ore;
			ab[AuDeposits::MIN_Minerals] = res.m_Minerals;
			ab[AuDeposits::MIN_Coal] = res.m_Coal;
			ab[AuDeposits::MIN_CrudeOil] = res.m_CrudeOil;
			ab[AuDeposits::MIN_GoldOre] = res.m_GoldOre;
			ab[AuDeposits::MIN_Gems] = res.m_Gems;
			ab[AuDeposits::MIN_Crystals] = res.m_Crystals;
			ab[AuDeposits::MIN_Radioactives] = res.m_Radioactives;
			double all = res.m_Bolite + res.m_Coal + res.m_CrudeOil + res.m_Crystals + res.m_Eludium*40. + res.m_Gems
					+ res.m_Lumenite + res.m_Minerals + res.m_Ore + res.m_Phlogiston + res.m_Polytaride + res.m_Radioactives
					+ res.m_Stone*40. + res.m_Vulcanite + res.m_Adamantite + res.m_Viathol + res.m_GoldOre;
			data->rate[z] = AuDeposits::Rate(ab.constData(), all);
			QVector<QPair<int, double> > ex;
			if(res.m_Bolite > 0)
				ex.append(qMakePair((int)CID_Bolite, (double)(res.m_Bolite)));
			if(res.m_Eludium*40. > 0)
				ex.append(qMakePair((int)CID_Eludium, (double)(res.m_Eludium*40.)));
			if(res.m_Lumenite > 0)
				ex.append(qMakePair((int)CID_Lumenite, (double)(res.m_Lumenite)));
			if(res.m_Phlogiston > 0)
				ex.append(qMakePair((int)CID_Phlogiston, (double)(res.m_Phlogiston)));
			if(res.m_Polytaride > 0)
				ex.append(qMakePair((int)CID_Polytaride, (double)(res.m_Polytaride)));
			if(res.m_Vulcanite > 0)
				ex.append(qMakePair((int)CID_Vulcanite, (double)(res.m_Vulcanite)));
			if(res.m_Adamantite > 0)
				ex.append(qMakePair((int)CID_Adamantite, (double)(res.m_Adamantite)));
			if(res.m_Viathol > 0)
				ex.append(qMakePair((int)CID_Viathol, (double)(res.m_Viathol)));
			if(res.m_Xenocarbide > 0)
				ex.append(qMakePair((int)CID_Xenocarbide, (double)(res.m_Xenocarbide)));
			if(res.m_Zerotrium > 0)
				ex.append(qMakePair((int)CID_Zerotrium, (double)(res.m_Zerotrium)));
			if(res.m_Kryomethane > 0)
				ex.append(qMakePair((int)CID_Kryomethane, (double)(res.m_Kryomethane)));
			if(res.m_Nebulex > 0)
				ex.append(qMakePair((int)CID_Nebulex, (double)(res.m_Nebulex)));
			if(res.m_Neutronium > 0)
				ex.append(qMakePair((int)CID_Neutronium, (double)(res.m_Neutronium)));
			if(res.m_TachyonPrecipitate > 0)
				ex.append(qMakePair((int)CID_TachyonPrecipitate, (double)(res.m_TachyonPrecipitate)));
			data->exotic.append(ex);
			data->rockTotal.append((double)(res.m_Bolite) + (double)(res.m_Eludium*40.) + (double)(res.m_Lumenite)
					+ (double)(res.m_Phlogiston) + (double)(res.m_Polytaride) + (double)(res.m_Vulcanite)
					+ (double)(res.m_Adamantite) + (double)(res.m_Viathol) + (double)(res.m_Xenocarbide)
					+ (double)(res.m_Zerotrium) + (double)(res.m_Kryomethane) + (double)(res.m_Nebulex)
					+ (double)(res.m_Neutronium) + (double)(res.m_TachyonPrecipitate) + (double)res.m_Stone*40.);
		}
		if(g_Au.IsSceneWorker() && !world.FindParentStarInEnv())
		{
			m_Owned = true;
			AuNoteEarlyWorldQuery("AuGlobeDeposits", &world);
			return;
		}
		s_DepositLock.lock();
		AuDepositWorld* existing = s_DepositWorlds.value(m_Key, 0);
		if(existing)
		{
			delete data;
			m_Data = existing;
		}
		else
			s_DepositWorlds.insert(m_Key, data);
		s_DepositLock.unlock();
	}

	~AuGlobeDeposits()
	{
		if(m_Owned)
			delete m_Data;
	}

	quint32 Seed() const
	{
		return m_Seed;
	}

	AuDeposits::Site RawGeology(double lon, double lat) const
	{
		double step = 400.;
		lat = MAX(MIN(PI/2, lat), -PI/2);
		const AuGlobeLL ll(lon, lat);
		double alt = ((const DaWorldLL&)m_World).UndevelopedVirginTerrainAltitudeMSL(ll);
		double altE = ((const DaWorldLL&)m_World).UndevelopedVirginTerrainAltitudeMSL(
				AuGlobeLL(remainder(lon + step/(m_Radius*MAX(cos(lat), .05)), PI*2), lat));
		double altN = ((const DaWorldLL&)m_World).UndevelopedVirginTerrainAltitudeMSL(AuGlobeLL(lon, MIN(PI/2,
				lat + step/m_Radius)));
		AuDeposits::Site s;
		s.altFactor = alt/m_TreeLine;
		s.slope = sqrt((altE - alt)*(altE - alt) + (altN - alt)*(altN - alt))/step;
		s.land = !(m_ByWater && alt < 0);
		m_World.DepositClimateAt(ll, alt, s.land, s.wet, s.snow);
		s.altRank = 0;
		s.slopeRank = 0;
		for(int k=0; k<AuDeposits::MIN_Count; k++)
			s.province[k] = 1;
		return s;
	}

	AuDeposits::Site Geology(double lon, double lat) const
	{
		AuDeposits::Site s = RawGeology(lon, lat);
		AuDeposits::Finish(m_Data->ranks, m_Seed, m_Radius, lon, lat, s);
		return s;
	}

	int Zone(double lon) const
	{
		return m_World.ResourceZone(lon);
	}

	void Abundance(int zone, double out[AuDeposits::MIN_Count]) const
	{
		for(int k=0; k<AuDeposits::MIN_Count; k++)
			out[k] = m_Data->abundance[zone][k];
	}

	double Rate(int zone) const
	{
		return m_Data->rate[zone];
	}

	const std::vector<AuDeposits::Cell>& ForcedCells() const
	{
		return m_Data->forced;
	}

	int PixelMineral(int x, int y) const
	{
		int key = y*c_DepositMapW + x;
		s_DepositLock.lock();
		QHash<int, qint8>::const_iterator it = m_Data->mapPix.constFind(key);
		bool found = it != m_Data->mapPix.cend();
		int v = found ? *it : 0;
		s_DepositLock.unlock();
		if(found)
			return v;
		double lat = PI/2 - PI*(y + .5)/c_DepositMapH;
		double lon = PI*2*(x + .5)/c_DepositMapW - PI;
		int k = AuDeposits::Likely(*this, lon, lat);
		s_DepositLock.lock();
		if(m_Data->mapPix.size() > 600000)
			m_Data->mapPix.clear();
		m_Data->mapPix.insert(key, (qint8)k);
		s_DepositLock.unlock();
		return k;
	}

	static void MapPixel(double lon, double lat, int& x, int& y)
	{
		x = MAX(MIN(c_DepositMapW - 1, (int)((remainder(lon, PI*2) + PI)/(PI*2)*c_DepositMapW)), 0);
		y = MAX(MIN(c_DepositMapH - 1, (int)((PI/2 - lat)/PI*c_DepositMapH)), 0);
	}

	int ExoticPixel(int x, int y) const
	{
		int key = y*c_DepositMapW + x;
		s_DepositLock.lock();
		QHash<int, int>::const_iterator it = m_Data->exoPix.constFind(key);
		bool found = it != m_Data->exoPix.cend();
		int v = found ? *it : (int)CID_Invalid;
		s_DepositLock.unlock();
		if(found)
			return v;
		int cid = CID_Invalid;
		if(PixelMineral(x, y) == AuDeposits::MIN_None)
		{
			double lat = PI/2 - PI*(y + .5)/c_DepositMapH;
			double lon = PI*2*(x + .5)/c_DepositMapW - PI;
			int zone = Zone(lon);
			if(zone >= 0 && zone < m_Data->exotic.size() && m_Data->rockTotal[zone] > 0)
			{
				const QVector<QPair<int, double> >& ex = m_Data->exotic[zone];
				double f = c_DepositMapW/(PI*2)/4.;
				double cl = cos(lat);
				double u = AuDeposits::Rand(m_Seed, y, x, 51);
				for(int i=0; i<ex.size(); i++)
				{
					double n = AuDeposits::ValueNoise(m_Seed, 300 + (uint32_t)ex[i].first, cl*cos(lon)*f, cl*sin(lon)*f, sin(lat)*f);
					double p = MIN(1., ex[i].second/m_Data->rockTotal[zone]/.8*2*n);
					if(u < p)
					{
						cid = ex[i].first;
						break;
					}
					u -= p;
				}
			}
		}
		s_DepositLock.lock();
		if(m_Data->exoPix.size() > 600000)
			m_Data->exoPix.clear();
		m_Data->exoPix.insert(key, cid);
		s_DepositLock.unlock();
		return cid;
	}

	double ExoticDensity(int x, int y) const
	{
		return .6 + .4*AuDeposits::Rand(m_Seed, y, x, 53);
	}

	double ClumpContrast(double lon, double lat) const
	{
		int x, y;
		MapPixel(lon, lat, x, y);
		return AuDeposits::Rand(m_Seed, y, x, 40);
	}

	int AnchorMineral(const AuDeposits::Grid& g, int j, int i) const
	{
		double lat0 = -PI/2 + j*g.dLat, lat1 = lat0 + g.dLat;
		int cols = g.Cols(j);
		double lon0 = i*PI*2/cols, lon1 = (i + 1)*PI*2/cols;
		int y0 = MAX((int)ceil((PI/2 - lat1)/PI*c_DepositMapH - .5), 0);
		int y1 = MIN(c_DepositMapH - 1, (int)floor((PI/2 - lat0)/PI*c_DepositMapH - .5));
		for(int y=y0; y<=y1; y++)
		{
			double pl = PI/2 - PI*(y + .5)/c_DepositMapH;
			if(pl < lat0 || pl >= lat1)
				continue;
			int x0 = (int)ceil((lon0 + PI)/(PI*2)*c_DepositMapW - .5);
			int x1 = (int)floor((lon1 + PI)/(PI*2)*c_DepositMapW - .5 - .000000001);
			for(int xx=x0; xx<=x1; xx++)
			{
				int x = ((xx % c_DepositMapW) + c_DepositMapW) % c_DepositMapW;
				double pc = PI*2*(x + .5)/c_DepositMapW - PI;
				if(pc < 0)
					pc += PI*2;
				if(pc < lon0 || pc >= lon1)
					continue;
				int k = PixelMineral(x, y);
				if(k != AuDeposits::MIN_None)
					return k;
			}
		}
		return AuDeposits::MIN_None;
	}

	int MapMineral(double lon, double lat, double& dens) const
	{
		int x, y;
		MapPixel(lon, lat, x, y);
		double u = AuDeposits::Rand(m_Seed, y, x, 41);
		dens = .12 + .58*u*u*u;
		int k = PixelMineral(x, y);
		if(k != AuDeposits::MIN_None)
			return k;
		if(ExoticPixel(x, y) != CID_Invalid)
			return AuDeposits::MIN_None;
		int r = c_DepositMapSpread;
		int bestY = -1, bestX = -1;
		for(int dy=-r; dy<=r; dy++)
			for(int dx=-r; dx<=r; dx++)
			{
				int sy = y + dy;
				if(dx*dx + dy*dy > r*r || sy < 0 || sy >= c_DepositMapH)
					continue;
				int sx = ((x + dx) % c_DepositMapW + c_DepositMapW) % c_DepositMapW;
				if(sy < bestY || (sy == bestY && sx < bestX))
					continue;
				int s = PixelMineral(sx, sy);
				if(s != AuDeposits::MIN_None)
				{
					bestY = sy;
					bestX = sx;
					k = s;
				}
			}
		return k;
	}

	int MineralAt(const AuDeposits::Grid& g, const AuDeposits::Cell& cell) const
	{
		int sj = cell.j/4, si = g.Super(cell.j, cell.i);
		qint64 key = ((qint64)sj << 32) | (qint64)(quint32)si;
		s_DepositLock.lock();
		QHash<qint64, QVector<AuDeposits::Cell> >::const_iterator pi = m_Data->plans.constFind(key);
		bool found = pi != m_Data->plans.cend();
		QVector<AuDeposits::Cell> plan;
		if(found)
			plan = *pi;
		s_DepositLock.unlock();
		if(!found)
		{
			std::vector<AuDeposits::Cell> cells;
			AuDeposits::Plan(*this, g, sj, si, cells);
			for(size_t c=0; c<cells.size(); c++)
				plan.append(cells[c]);
			s_DepositLock.lock();
			if(m_Data->plans.size() > 50000)
				m_Data->plans.clear();
			m_Data->plans.insert(key, plan);
			s_DepositLock.unlock();
		}
		for(int c=0; c<plan.size(); c++)
			if(plan[c].j == cell.j && plan[c].i == cell.i)
				return plan[c].mineral;
		return AuDeposits::MIN_None;
	}
};
}

COMMODITYID DaWorldGlobe::DepositAt(const AuGlobeLL& ll, quint32 worldGenSeed) const
{
	const AuDeposits::Grid g(GlobeRadius());
	AuDeposits::Cell hits[9];
	int n = AuDeposits::Hits(g, worldGenSeed, ll.Longitude(), ll.Latitude(), hits);
	if(!n)
		return CID_Invalid;
	AuGlobeDeposits deposits(*this, worldGenSeed, m_byWater != 0);
	for(int h=0; h<n; h++)
	{
		int mineral = deposits.MineralAt(g, hits[h]);
		if(mineral != AuDeposits::MIN_None)
			return c_DepositCIDs[mineral];
	}
	return CID_Invalid;
}

COMMODITYID DaWorldGlobe::LikelyDepositAt(const AuGlobeLL& ll) const
{
	AuGlobeDeposits deposits(*this, GenSeed(), m_byWater != 0);
	int x, y;
	AuGlobeDeposits::MapPixel(ll.Longitude(), ll.Latitude(), x, y);
	int mineral = deposits.PixelMineral(x, y);
	if(mineral != AuDeposits::MIN_None)
		return c_DepositCIDs[mineral];
	int ex = deposits.ExoticPixel(x, y);
	return ex != CID_Invalid ? (COMMODITYID)ex : CID_Stone;
}

void DaWorldGlobe::DepositClimateAt(const AuGlobeLL& ll, double altMSL, bool land, double& wet, double& snow) const
{
	snow = SnowCoverage((float)altMSL, (float)ll.Latitude(), 0);
	wet = 0;
	if(!land)
		return;
	m_GlobeLock.lockForRead();
	const AuTerrainGen::Params& gen = m_TerrainGenCache.Get(m_TerrainXOff, m_TerrainYOff, m_TerrainFrequency,
			m_TerrainPersistence, m_Radius100km, m_byWater);
	m_GlobeLock.unlock();
	double treeLine = TreeLineMSL();
	double altFactor = treeLine > 0 && altMSL > 0 ? altMSL/treeLine : 0.;
	wet = AuTerrainGen::VegetationRank(gen, AuTerrainGen::Moisture(gen, ll.Latitude(), ll.Longitude(), altFactor));
}

COMMODITYID DaWorldGlobe::RockAt(const AuGlobeLL& rockLL, quint32 worldGenSeed, int resourceZone) const
{
	const COMMODITYID deposit = DepositAt(rockLL, worldGenSeed);
	if(deposit != CID_Invalid)
		return deposit;

	int inEnclosure = InEnclosure(rockLL, 0);
	if(inEnclosure < 0)
		inEnclosure = 0;
	float snowCoverage = SnowCoverage(TerrainAltitudeMSL(rockLL), rockLL.Latitude(), inEnclosure);

	// Generate a coherent noise factor for a clumpy specie distribution. Range is -1 to 1.
	float nfreq = SeaLevelEquatorDivisions() * 6;						// Smaller creates larger squarish patches of each type.
	unsigned int randF = worldGenSeed % 12;						// Select the random number algorithm for noise.
	float nx = ceilf(rockLL.Longitude()/(PI*2)*nfreq);
	float ny = ceilf(rockLL.Latitude()/PI*nfreq);
	m_GlobeLock.lockForRead();
	float typeN = AuNoiseF::CoherentNoise(randF, m_TerrainXOff + nx, m_TerrainYOff + ny);
	m_GlobeLock.unlock();

	// Get information about natural resources present at the rock location.
	AuZoneResource res;
	QueryNaturalResources(res, resourceZone, worldGenSeed);
	res.m_Ore = 0;
	res.m_Minerals = 0;
	res.m_Coal = 0;
	res.m_CrudeOil = 0;
	res.m_GoldOre = 0;
	res.m_Gems = 0;
	res.m_Crystals = 0;
	res.m_Radioactives = 0;

	// Ice chunks appear on snow capped peaks and in polar regions.
	// Ice is present among the rocks in the environment of cold worlds.
	int iceFactor;
	if(snowCoverage >= .3f)
		iceFactor = (int)(snowCoverage * 100.f);	// lots of ice on snow capped peaks and poles
	else if(OrbitZone() == OZONE_Outer)
		iceFactor = 1;	// cold worlds have ice lying about
	else if((OrbitZone() == OZONE_Frigid || OrbitZone() == OZONE_Penumbral))
		iceFactor = 2;	// frozen worlds have a bit more ice lying about
	else
		iceFactor = 0;	// Warmer worlds don't have ice lying about.

	// Return the commodity type that is there.
	COMMODITYID rock = res.GenerateRockResource(typeN, iceFactor);
	if(rock != CID_Stone && rock != CID_Ice && rock != CID_Invalid)
		rock = CID_Stone;
	if(rock == CID_Stone)
	{
		AuGlobeDeposits deposits(*this, worldGenSeed, m_byWater != 0);
		int x, y;
		AuGlobeDeposits::MapPixel(rockLL.Longitude(), rockLL.Latitude(), x, y);
		int ex = deposits.ExoticPixel(x, y);
		if(ex != CID_Invalid && AuDeposits::Rand(worldGenSeed, (int)floor(rockLL.Latitude()*2000000.),
				(int)floor(rockLL.Longitude()*2000000.), 52)
				< deposits.ExoticDensity(x, y))
			rock = (COMMODITYID)ex;
	}
	return rock;
}

COMMODITYID DaWorldGlobe::ShrubAt(const AuGlobeLL& plantLL, quint32 worldGenSeed) const
{
	// Generate a coherent noise factor for a clumpy specie distribution. Range is -1 to 1.
	float nfreq = SeaLevelEquatorDivisions() * 20;						// Smaller creates larger squarish patches of each specie.
	unsigned int randF = worldGenSeed % 12;						// Select the random number algorithm for noise.
	float nx = ceilf(plantLL.Longitude()/(PI*2)*nfreq);
	float ny = ceilf(plantLL.Latitude()/PI*nfreq);
	m_GlobeLock.lockForRead();
	float specieN = AuNoiseF::CoherentNoise(randF, m_TerrainXOff + nx, m_TerrainYOff + ny);
	m_GlobeLock.unlock();

	// Get information about natural resources present at the plant location.
	AuZoneResource res;
	QueryNaturalResources(res, ResourceZone(plantLL.Longitude()), worldGenSeed);

	// Return the commodity type that is there.
	return res.GenerateShrubResource(specieN);
}

COMMODITYID DaWorldGlobe::TreeAt(const AuGlobeLL& plantLL, quint32 worldGenSeed) const
{
	// Generate a coherent noise factor for a clumpy specie distribution. Range is -1 to 1.
	float nfreq = SeaLevelEquatorDivisions() * 5;						// Smaller creates larger squarish patches of each specie.
	unsigned int randF = worldGenSeed % 12;						// Select the random number algorithm for noise.
	float nx = ceilf(plantLL.Longitude()/(PI*2)*nfreq);
	float ny = ceilf(plantLL.Latitude()/PI*nfreq);
	m_GlobeLock.lockForRead();
	float specieN = AuNoiseF::CoherentNoise(randF, m_TerrainXOff + nx, m_TerrainYOff + ny);
	m_GlobeLock.unlock();

	// Get information about natural resources present at the plant location.
	AuZoneResource res;
	QueryNaturalResources(res, ResourceZone(plantLL.Longitude()), worldGenSeed);

	// Return the commodity type that is there.
	return res.GenerateTreeResource(specieN);
}

// Create the near model.
/*
void DaWorldGlobe::CreateAtGlobeVAO(float& maxAltMSL, float& minAltMSL, const AuPoint& viewerPos)
{
	qDebug() << "DaWorldGlobe::CreateAtGlobeVAO" << Id() << Name();
	QList<AuGlobeTriAltVeg> tris;								// Triangles that make up this model.
	CreateAtGlobeSurfaceTriangles(viewerPos, tris, maxAltMSL, minAltMSL);

	// Store count of triangles in the far globe vertex array object.
	m_AtGlobeVerts = tris.count()*3;

	// Copy surface triangles into gl array buffers.
	GLfloat* globePos = new GLfloat[m_AtGlobeVerts*3];			// vertices for triangles that make up the model.
	GLfloat* globeTex = new GLfloat[m_AtGlobeVerts*4];			// texture coords, veg, altitude for each of the vertices
	float fMinHeight = Radius() + minAltMSL;
	float altRange = maxAltMSL - minAltMSL;						// Altitude range of all land, for altitude factor calculation.

	unsigned int globePosIdx = 0;
	unsigned int globeTexIdx = 0;
	for(QList<AuGlobeTriAltVeg>::const_iterator vi = tris.cbegin(); vi != tris.cend(); vi++)
	{
		globePos[globePosIdx++] = (float)(*vi).m_Vert0.m_Loc.x;
		globePos[globePosIdx++] = (float)(*vi).m_Vert0.m_Loc.y;
		globePos[globePosIdx++] = (float)(*vi).m_Vert0.m_Loc.z;

		globeTex[globeTexIdx++] = (*vi).m_Vert0.m_TexCoord.x();
		globeTex[globeTexIdx++] = (*vi).m_Vert0.m_TexCoord.y();
		globeTex[globeTexIdx++] = ((*vi).m_Vert0.m_Altitude - fMinHeight) / altRange;			// Altitude in range of 0..1.
		globeTex[globeTexIdx++] = (float)(*vi).m_Vert0.m_Vegetation/100.f;

		globePos[globePosIdx++] = (float)(*vi).m_Vert1.m_Loc.x;
		globePos[globePosIdx++] = (float)(*vi).m_Vert1.m_Loc.y;
		globePos[globePosIdx++] = (float)(*vi).m_Vert1.m_Loc.z;

		globeTex[globeTexIdx++] = (*vi).m_Vert1.m_TexCoord.x();
		globeTex[globeTexIdx++] = (*vi).m_Vert1.m_TexCoord.y();
		globeTex[globeTexIdx++] = ((*vi).m_Vert1.m_Altitude - fMinHeight) / altRange;			// Altitude in range of 0..1.
		globeTex[globeTexIdx++] = (float)(*vi).m_Vert1.m_Vegetation/100.f;

		globePos[globePosIdx++] = (float)(*vi).m_Vert2.m_Loc.x;
		globePos[globePosIdx++] = (float)(*vi).m_Vert2.m_Loc.y;
		globePos[globePosIdx++] = (float)(*vi).m_Vert2.m_Loc.z;

		globeTex[globeTexIdx++] = (*vi).m_Vert2.m_TexCoord.x();
		globeTex[globeTexIdx++] = (*vi).m_Vert2.m_TexCoord.y();
		globeTex[globeTexIdx++] = ((*vi).m_Vert2.m_Altitude - fMinHeight) / altRange;			// Altitude in range of 0..1.
		globeTex[globeTexIdx++] = (float)(*vi).m_Vert2.m_Vegetation/100.f;
	}

	// Generate vertex array(s) for this object. We only need one.
	re.glGenVertexArrays(1, &m_AtGlobeVAO);

	// Select vertex array to construct.
	re.glBindVertexArray(m_AtGlobeVAO);

	// Generate two slots for vertex and texture coordinate buffers.
	GLuint buffers[2];
	re.glGenBuffers(2, buffers);

	// bind buffer for vertices and copy data into buffer.
	GLf.glBindBuffer(GL_ARRAY_BUFFER, buffers[0]);
	GLf.glBufferData(GL_ARRAY_BUFFER, globePosIdx*sizeof(GLfloat), globePos, GL_STATIC_DRAW);
	GLf.glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);		// Describe the data in the buffer.

	// bind buffer for colors and copy data into buffer.
	GLf.glBindBuffer(GL_ARRAY_BUFFER, buffers[1]);
	GLf.glBufferData(GL_ARRAY_BUFFER, globeTexIdx*sizeof(GLfloat), globeTex, GL_STATIC_DRAW);
	GLf.glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 0, 0);		// Describe the data in the buffer.

	GLf.glBindBuffer(GL_ARRAY_BUFFER, 0);

	// Disable the vertex array object.
	re.glBindVertexArray(0);

	delete [] globePos;
	delete [] globeTex;
	qDebug() << "DaWorldGlobe::CreateAtGlobeVAO" << Id() << Name() << "done" << tris.count() << "tris";
}
*/

// Returns the commodity id of significant rock outcroppings at 'll'.
// This is used for spotting and foraging. 'll' is rounded to the nearest actual rock grid location and that is the rock that
// is returned, using RockAt.
// Returns CID_Invalid if no significant rocks are present.
COMMODITYID DaWorldGlobe::SpotRockAt(const AuGlobeLL& ll, quint32 worldGenSeed) const
{
	// Calculate eqDivs exactly the way QueryNaturalResources does so.
	const double radius = GlobeRadius();
	int eqDivs = (int)(radius*2*PI);							// Circumference of globe in whole feet.
	eqDivs /= 20;												// 20' spacing for rocks at highest density.

	// Calculate ground location in a way that is consistent for everyone, regardless of where they are standing.
	// This also prevents bunching at the poles that results from using longitude latitude incremented grids.
	AuGlobeLL rockLL = RoundedGlobeLoc(ll, eqDivs);	// As if tessellated to 20' increments at equator.

	// Check guaranteed rock locations.
	int rz = ResourceZone(rockLL.Longitude());
	COMMODITYID cid = GuaranteedRockAt(rockLL.ToLLF(), rz);
	if(cid != CID_Invalid)
		return cid;

	// Test plant density at rockLL.
	// Flora density bands can be seen in the grass texture on the ground, which has 8 intensities.
	// 0 = Desert
	// 1 = Grasslands
	// 2 = Shrublands
	// 3 = Light forest and shrubs
	// 4-7 = Increasing forest, decreasing shrubs.
	const float rockAltMSL = TerrainAltitudeMSL(rockLL);
	int inEnclosure = InEnclosure(rockLL, rockAltMSL);
	if(inEnclosure < 0)
		inEnclosure = 0;
	float vegPercent = VegetationAt(rockLL, rockAltMSL, inEnclosure, IsIrrigated(rockLL))/100.f;	// 0..1
	float rockPercent = (1.f - vegPercent)/3.f;

	// Generate a coherent noise factor for a clumpy distribution density. Range is -1 to 1.
	unsigned int randF = worldGenSeed % 12;						// Select the random number algorithm for noise.
	float densityN = AuNoiseF::CoherentNoise(randF, ceilf(rockLL.Longitude()*1500), ceilf(rockLL.Latitude()*1500));
	if(fabs(densityN) > rockPercent)
	{
		if(fabs(densityN) > .2f)
			return CID_Invalid;
		return DepositAt(rockLL, worldGenSeed);
	}

	return RockAt(rockLL, worldGenSeed, rz);
}

// Returns the commodity id of significant shrubs at 'll'.
// This is used for spotting and foraging. 'll' is rounded to the nearest actual shrub grid location and that is the shrub that
// is returned, using ShrubAt.
// Returns CID_Invalid if no significant shrubs are present.
COMMODITYID DaWorldGlobe::SpotShrubAt(const AuGlobeLL& ll, quint32 worldGenSeed, bool& aquaticPlant) const
{
	// Try to keep a minimal amount of shrubs so players can still find a shrub after turning off the grass.
	const float userDensity = .2f;

	const double radius = GlobeRadius();
	int eqDivs = (int)(radius*2*PI);							// Circumference of globe in whole feet.
	eqDivs /= 12;												// 12' spacing for shrubs at highest density.

	// Calculate ground location in a way that is consistent for everyone, regardless of where they are standing.
	// This also prevents bunching at the poles that results from using longitude latitude incremented grids.
	AuGlobeLL plantLL = RoundedGlobeLoc(ll, eqDivs);			// As if tessellated to 12' increments at equator.

	// Test plant density at plantLL.
	// Flora density bands can be seen in the grass texture on the ground, which has 8 intensities.
	// 0 = Desert
	// 1 = Grasslands
	// 2 = Shrublands
	// 3 = Light forest and shrubs
	// 4-7 = Increasing forest, decreasing shrubs.
	float vegPercent;	// veg density present in the range of 0 to 1
	double plantAltMSL = TerrainAltitudeMSL(plantLL);
	int irrigated = IsIrrigated(plantLL);
	if(HasEnclosure())
	{
		int inEnclosure = InEnclosure(plantLL, plantAltMSL);
		if(inEnclosure < 0)
			inEnclosure = 0;
		if(plantAltMSL < 0 && inEnclosure != 2)
			aquaticPlant = true;	// Undersea enclosures have no water.
		else
			aquaticPlant = false;
		vegPercent = VegetationAt(plantLL, plantAltMSL, inEnclosure, irrigated)/100.f;
	}
	else
	{
		if(plantAltMSL < 0)
			aquaticPlant = true;
		else
			aquaticPlant = false;
		vegPercent = VegetationAt(plantLL, plantAltMSL, false, irrigated)/100.f;
	}

	if(vegPercent < 2.f/8.f)
		return CID_Invalid;							// First two flora density bands have no shrubs.

	float shrubPercent;
	if(aquaticPlant)
	{
		// No trees under water so use the veg percentage for shrubs.
		shrubPercent = vegPercent;
	}
	else
	{
		// On land, shrubs are most abundant where there is no vegetation and least abundant in the midst of heavy vegetation.
		if(vegPercent >= 7.5f/8.f)
			return CID_Invalid;						// Highest flora density band has no shrubs at all.
		shrubPercent = 1.f - (vegPercent - .1f);
	}
 	shrubPercent *= userDensity;					// Modulate with user density setting.

	// Generate a coherent noise factor for a clumpy distribution density. Range is -1 to 1.
	unsigned int randF = worldGenSeed % 12;						// Select the random number algorithm for noise.
	float densityN = AuNoiseF::CoherentNoise(randF, ceilf(plantLL.Longitude()*2000), ceilf(plantLL.Latitude()*2000));
	if(fabs(densityN) >= shrubPercent)
		return CID_Invalid;

	return ShrubAt(plantLL, worldGenSeed);
}

// Returns the commodity id of significant trees outcroppings at 'll'.
// This is used for spotting and foraging. 'll' is rounded to the nearest actual tree grid location and that is the tree that
// is returned, using TreeAt.
// Returns CID_Invalid if no significant trees are present.
COMMODITYID DaWorldGlobe::SpotTreeAt(const AuGlobeLL& ll, quint32 worldGenSeed) const
{
	const double radius = GlobeRadius();
	int eqDivs = (int)(radius*2*PI);							// Circumference of globe in whole feet.
	eqDivs /= 24;												// 24' spacing for trees at highest density.

	// Calculate ground location in a way that is consistent for everyone, regardless of where they are standing.
	// This also prevents bunching at the poles that results from using longitude latitude incremented grids.
	AuGlobeLL plantLL = RoundedGlobeLoc(ll, eqDivs);			// As if tessellated to 24' increments at equator.

	// Test plant density at plantLL.
	// Flora density bands can be seen in the grass texture on the ground, which has 8 intensities.
	// 0 = Desert
	// 1 = Grasslands
	// 2 = Shrublands
	// 3 = Light forest and shrubs
	// 4-7 = Increasing forest, decreasing shrubs.
	float vegPercent;	// veg density present in the range of 0 to 1
	double plantAltMSL = TerrainAltitudeMSL(plantLL);
	int irrigated = IsIrrigated(plantLL);
	if(HasEnclosure())
	{
		int inEnclosure = InEnclosure(plantLL, plantAltMSL);
		if(inEnclosure < 0)
			inEnclosure = 0;
		// Don't grow trees underwater unless in an undersea enclosure.
		if(plantAltMSL < 0 && inEnclosure != 2)
			vegPercent = 0;	// Underwater and not in an undersea enclosure.
		else
			vegPercent = VegetationAt(plantLL, plantAltMSL, inEnclosure, irrigated)/100.f;
	}
	else
	{
		// Don't grow trees underwater outside of an undersea enclosure.
		if(plantAltMSL < 0)
			vegPercent = 0;
		else
			vegPercent = VegetationAt(plantLL, plantAltMSL, false, irrigated)/100.f;
	}
	if(vegPercent < 3.f/8.f)
		return CID_Invalid;										// No trees in desert, grassland, or shrublands.
	vegPercent /= 1.2f;

	// Generate a coherent noise factor for a clumpy distribution density. Range is -1 to 1.
	unsigned int randF = worldGenSeed % 12;						// Select the random number algorithm for noise.
	float densityN = AuNoiseF::CoherentNoise(randF, ceilf(plantLL.Longitude()*1000), ceilf(plantLL.Latitude()*1000));
	if(fabs(densityN) > vegPercent)
		return CID_Invalid;
	if(!TreeSpaced(plantLL, vegPercent, worldGenSeed, eqDivs))
		return CID_Invalid;

	return TreeAt(plantLL, worldGenSeed);
}

static float TreeSpacingNoise(unsigned int randH, const AuGlobeLL& ll)
{
	return AuNoiseF::IntegerNoise(randH, (int)ceilf(ll.Longitude()*10000), (int)ceilf(ll.Latitude()*10000));
}

bool DaWorldGlobe::TreeSpaced(const AuGlobeLL& plantLL, float vegPercent, quint32 worldGenSeed, int eqDivs) const
{
	const unsigned int randF = worldGenSeed % 12;
	const unsigned int randH = (worldGenSeed / 12 + 5) % 12;
	float mine = TreeSpacingNoise(randH, plantLL);
	double latDivAng = (PI/2) / (eqDivs/4);
	for(int dr=-1; dr<=1; dr++)
	{
		AuGlobeLL row = RoundedGlobeLoc(AuGlobeLL(plantLL.Longitude(), MAX(MIN(PI/2, plantLL.Latitude() + dr*latDivAng), -PI/2)), eqDivs);
		int londivs = (int)ceil(cos(row.Latitude()) * eqDivs);
		if(londivs < 1)
			londivs = 1;
		double lonDivAng = (PI*2) / londivs;
		for(int dc=-1; dc<=1; dc++)
		{
			if(!dr && !dc)
				continue;
			double longitude = row.Longitude() + dc*lonDivAng;
			if(longitude > PI)
				longitude -= PI*2;
			else if(longitude < -PI)
				longitude += PI*2;
			AuGlobeLL other(longitude, row.Latitude());
			if(fabs(other.Longitude() - plantLL.Longitude()) < .000000001 && fabs(other.Latitude() - plantLL.Latitude()) < .000000001)
				continue;
			float otherN = AuNoiseF::CoherentNoise(randF, ceilf(other.Longitude()*1000), ceilf(other.Latitude()*1000));
			if(fabs(otherN) > vegPercent)
				continue;
			if(TreeSpacingNoise(randH, other) >= mine)
				return false;
		}
	}
	return true;
}

void DaWorldGlobe::ResourceDistributionAt(const AuMatrix4x4& mBld, const AuPoint& siteCen, const AuPoint& siteBoxRadius,
		unsigned int& rocks, unsigned int& shrubs, unsigned int& trees, float& waterCoverage, unsigned int maxICareAbout) const
{
	// Init return values.
	rocks = 0;
	shrubs = 0;
	trees = 0;
	waterCoverage = 0;

	quint32 worldGenSeed = GenSeed();
	AuPoint vx = mBld.ProjectVector(AuPoint(1,0));
	AuPoint vy = mBld.ProjectVector(AuPoint(0,1));

	const double radius = GlobeRadius();

	// Rocks (cobbled from CreateRocks) and water coverage
	{
		int eqDivs = (int)(radius*2*PI);						// Circumference of globe in whole feet.
		eqDivs /= 20;											// 20' spacing for rocks at highest density.

		int waterFound = 0;
		int waterCheck = 0;
		QMap<AuGlobeLL, bool> alreadyChecked;
		for(int ix=-siteBoxRadius.x; ix<siteBoxRadius.x; ix+=10)
		{
			AuPoint vxv = vx*ix;
			for(int iy=-siteBoxRadius.y; iy<siteBoxRadius.y; iy+=10)
			{
				// Calculate ground location in a way that is consistent for everyone, regardless of where they are standing.
				// This also prevents bunching at the poles that results from using longitude latitude incremented grids.
				AuPoint rockLoc = siteCen + vxv + vy*iy;
				AuGlobeLL rockLL;
				LLOfLoc(rockLL, rockLoc);
				rockLL = RoundedGlobeLoc(rockLL, eqDivs);	// As if tessellated to 20' increments at equator.
				if(alreadyChecked.contains(rockLL))
					continue;
				alreadyChecked.insert(rockLL, true);

				// Calculate altitude MSL to determine if the location falls within a development site that hides rocks.
				bool hideRocks, hideShrubs, hideTrees;
				int hideGrass;
				WORLDTEX_TYPE pavementType;
				COMMODITYID farmShrub, orchardTree;
				double farmShrubMSL, orchardTreeMSL;
				double altMSL = TerrainAltitudeMSLPave(rockLL, hideRocks, hideGrass, hideShrubs, hideTrees, pavementType, farmShrub,
						farmShrubMSL, orchardTree, orchardTreeMSL);
				if(m_byWater && altMSL < 0)
					waterFound++;		// Count hits in the water for overall water coverage.
				waterCheck++;
				if(hideRocks && maxICareAbout != 4)
					continue;

				// Stop counting rocks when we have the max we care about. Must continue the loop for water coverage.
				if(rocks == maxICareAbout)
					continue;

				// Check to see if there is a rock at that grid location.
				COMMODITYID cid = SpotRockAt(rockLL, worldGenSeed);
				if(cid == CID_Invalid)
					continue;

				rocks++;
			}
		}

		if(waterCheck)
			waterCoverage = (float)waterFound/(float)waterCheck;
		else
			waterCoverage = 0;
		//qDebug() << "waterFound" << waterFound << "/ waterCheck" << waterCheck << "= waterCoverage" << waterCoverage;
	}

	// Trees and shrubs can be found inside an enclosure.
	if(!maxICareAbout || (!CanHaveFlora() && !HasEnclosure()))
		return;

	// Shrubs (cobbled from CreateShrubs)
	{
		int eqDivs = (int)(radius*2*PI);							// Circumference of globe in whole feet.
		eqDivs /= 12;												// 12' spacing for shrubs at highest density.

		QMap<AuGlobeLL, bool> alreadyChecked;
		for(int ix=-siteBoxRadius.x; ix<siteBoxRadius.x && shrubs < maxICareAbout; ix+=6)
		{
			AuPoint vxv = vx*ix;
			for(int iy=-siteBoxRadius.y; iy<siteBoxRadius.y; iy+=6)
			{
				// Calculate ground location in a way that is consistent for everyone, regardless of where they are standing.
				// This also prevents bunching at the poles that results from using longitude latitude incremented grids.
				AuPoint plantLoc = siteCen + vxv + vy*iy;
				AuGlobeLL plantLL;
				LLOfLoc(plantLL, plantLoc);
				plantLL = RoundedGlobeLoc(plantLL, eqDivs);	// As if tessellated to 12' incs at equator.
				if(alreadyChecked.contains(plantLL))
					continue;
				alreadyChecked.insert(plantLL, true);

				// Check to see if there is a natural growing shrub at that grid location.
				bool aquaticPlant;
				COMMODITYID cid = SpotShrubAt(plantLL, worldGenSeed, aquaticPlant);
				if(cid == CID_Invalid)
					continue;

				// Calculate altitude MSL to determine if the location falls within a development site that hides shrubs.
				bool hideRocks, hideShrubs, hideTrees;
				int hideGrass;
				WORLDTEX_TYPE pavementType;
				COMMODITYID farmShrub, orchardTree;
				double farmShrubMSL, orchardTreeMSL;
				TerrainAltitudeMSLPave(plantLL, hideRocks, hideGrass, hideShrubs, hideTrees, pavementType, farmShrub, farmShrubMSL,
						orchardTree, orchardTreeMSL);
				if(hideShrubs && maxICareAbout != 4)
					continue;

				shrubs++;
				if(shrubs == maxICareAbout)
					break;
			}
		}
	}

	// Trees (cobbled from CreateTrees)
	{
		int eqDivs = (int)(radius*2*PI);							// Circumference of globe in whole feet.
		eqDivs /= 24;												// 24' spacing for trees at highest density.

		QMap<AuGlobeLL, bool> alreadyChecked;
		for(int ix=-siteBoxRadius.x; ix<siteBoxRadius.x && trees < maxICareAbout; ix+=12)
		{
			AuPoint vxv = vx*ix;
			for(int iy=-siteBoxRadius.y; iy<siteBoxRadius.y; iy+=12)
			{
				// Calculate ground location in a way that is consistent for everyone, regardless of where they are standing.
				// This also prevents bunching at the poles that results from using longitude latitude incremented grids.
				AuPoint plantLoc = siteCen + vxv + vy*iy;
				AuGlobeLL plantLL;
				LLOfLoc(plantLL, plantLoc);
				plantLL = RoundedGlobeLoc(plantLL, eqDivs);	// As if tessellated to 24' incs at equator.
				if(alreadyChecked.contains(plantLL))
					continue;
				alreadyChecked.insert(plantLL, true);

				// Check to see if there is a natural growing tree at that grid location.
				COMMODITYID cid = SpotTreeAt(plantLL, worldGenSeed);
				if(cid == CID_Invalid)
					continue;

				// Calculate altitude MSL to determine if the location falls within a development site that hides trees.
				bool hideRocks, hideShrubs, hideTrees;
				int hideGrass;
				WORLDTEX_TYPE pavementType;
				COMMODITYID farmShrub, orchardTree;
				double farmShrubMSL, orchardTreeMSL;
				TerrainAltitudeMSLPave(plantLL, hideRocks, hideGrass, hideShrubs, hideTrees, pavementType, farmShrub, farmShrubMSL,
						orchardTree, orchardTreeMSL);
				if(hideTrees && maxICareAbout != 4)
					continue;

				trees++;
				if(trees == maxICareAbout)
					break;
			}
		}
	}
}

void DaWorldGlobe::EnumControlPanels(AuQuadArray &aControlPanels, const AuMatrix4x4 &tModel, QVector<qint16>& idPanels,
		const DaAtom* sceneAtom) const
{
	// Natural resources can be foraged.
	AuQuad q0(AuPoint(-5,-5,.5), AuPoint(-5,5,.5), AuPoint(5,5,.5), AuPoint(5,-5,.5));
	AuQuad q1(AuPoint(-5,-5,2), AuPoint(-5,5,2), AuPoint(5,5,2), AuPoint(5,-5,2));
	AuQuad q2(AuPoint(-5,-5,4), AuPoint(-5,5,4), AuPoint(5,5,4), AuPoint(5,-5,4));
	AuQuad qV0(AuPoint(-5,-5,.5), AuPoint(-5,-5,8), AuPoint(5,5,8), AuPoint(5,5,.5));
	AuQuad qV1(AuPoint(-5,5,.5), AuPoint(-5,5,8), AuPoint(5,-5,8), AuPoint(5,-5,.5));

	//double maxReach2 = 10*FeetPerMeter() * 10*FeetPerMeter();
	double maxReach2 = 10*10;

	// Rocks
	for(QMap<AuResKey, AuGlobeRock>::const_iterator ri = m_Rocks.cbegin(); ri != m_Rocks.cend(); ri++)
	{
		// Skip resources that are too far away to be reached.
		AuPoint loc = tModel.Project((*ri).Location());
		if(loc.Length2() > maxReach2)
			continue;					// Too far away to reach.

		// Create some quads at the resource location relative to the terrain.
		AuQuad qres0(q0);
		qres0.Transform((*ri).Transform());
		AuQuad qres1(q1);
		qres1.Transform((*ri).Transform());
		AuQuad qres2(q2);
		qres2.Transform((*ri).Transform());
		AuQuad qresV0(qV0);
		qresV0.Transform((*ri).Transform());
		AuQuad qresV1(qV1);
		qresV1.Transform((*ri).Transform());

		// Transform the resource quads to be relative to the viewer.
		qres0.Transform(tModel);
		aControlPanels.append(qres0);
		idPanels.append((*ri).CommodityId());	// Panel id is the commodity id.
		qres1.Transform(tModel);
		aControlPanels.append(qres1);
		idPanels.append((*ri).CommodityId());	// Panel id is the commodity id.
		qres2.Transform(tModel);
		aControlPanels.append(qres2);
		idPanels.append((*ri).CommodityId());	// Panel id is the commodity id.
		qresV0.Transform(tModel);
		aControlPanels.append(qresV0);
		idPanels.append((*ri).CommodityId());	// Panel id is the commodity id.
		qresV1.Transform(tModel);
		aControlPanels.append(qresV1);
		idPanels.append((*ri).CommodityId());	// Panel id is the commodity id.
	}

	// Shrubs
	for(QMap<AuResKey, AuGlobeFlora>::const_iterator ri = m_Shrubs.cbegin(); ri != m_Shrubs.cend(); ri++)
	{
		// Skip resources that are too far away to be reached.
		AuPoint loc = tModel.Project((*ri).Location());
		if(loc.Length2() > maxReach2)
			continue;					// Too far away to reach.

		// Create some quads at the resource location relative to the terrain.
		AuQuad qres0(q0);
		qres0.Transform((*ri).Transform());
		AuQuad qres1(q1);
		qres1.Transform((*ri).Transform());
		AuQuad qres2(q2);
		qres2.Transform((*ri).Transform());
		AuQuad qresV0(qV0);
		qresV0.Transform((*ri).Transform());
		AuQuad qresV1(qV1);
		qresV1.Transform((*ri).Transform());

		// Transform the resource quads to be relative to the viewer.
		qres0.Transform(tModel);
		aControlPanels.append(qres0);
		idPanels.append((*ri).CommodityId());	// Panel id is the commodity id.
		qres1.Transform(tModel);
		aControlPanels.append(qres1);
		idPanels.append((*ri).CommodityId());	// Panel id is the commodity id.
		qres2.Transform(tModel);
		aControlPanels.append(qres2);
		idPanels.append((*ri).CommodityId());	// Panel id is the commodity id.
		qresV0.Transform(tModel);
		aControlPanels.append(qresV0);
		idPanels.append((*ri).CommodityId());	// Panel id is the commodity id.
		qresV1.Transform(tModel);
		aControlPanels.append(qresV1);
		idPanels.append((*ri).CommodityId());	// Panel id is the commodity id.
	}

	// Aquatic Shrubs
	for(QMap<AuResKey, AuGlobeFlora>::const_iterator ri = m_AquaticShrubs.cbegin(); ri != m_AquaticShrubs.cend(); ri++)
	{
		// Skip resources that are too far away to be reached.
		AuPoint loc = tModel.Project((*ri).Location());
		if(loc.Length2() > maxReach2)
			continue;					// Too far away to reach.

		// Create some quads at the resource location relative to the terrain.
		AuQuad qres0(q0);
		qres0.Transform((*ri).Transform());
		AuQuad qres1(q1);
		qres1.Transform((*ri).Transform());
		AuQuad qres2(q2);
		qres2.Transform((*ri).Transform());
		AuQuad qresV0(qV0);
		qresV0.Transform((*ri).Transform());
		AuQuad qresV1(qV1);
		qresV1.Transform((*ri).Transform());

		// Transform the resource quads to be relative to the viewer.
		qres0.Transform(tModel);
		aControlPanels.append(qres0);
		idPanels.append(0x4000|CID_Hay);     // aquatic plants only produce vegetation
		qres1.Transform(tModel);
		aControlPanels.append(qres1);
		idPanels.append(0x4000|CID_Hay);     // aquatic plants only produce vegetation
		qres2.Transform(tModel);
		aControlPanels.append(qres2);
		idPanels.append(0x4000|CID_Hay);     // aquatic plants only produce vegetation
		qresV0.Transform(tModel);
		aControlPanels.append(qresV0);
		idPanels.append(0x4000|CID_Hay);     // aquatic plants only produce vegetation
		qresV1.Transform(tModel);
		aControlPanels.append(qresV1);
		idPanels.append(0x4000|CID_Hay);     // aquatic plants only produce vegetation
	}

	for(QMap<AuResKey, AuGlobeTree>::const_iterator ri = m_Trees.cbegin(); ri != m_Trees.cend(); ri++)
	{
		// Skip resources that are too far away to be reached.
		AuPoint loc = tModel.Project((*ri).Location());
		if(loc.Length2() > maxReach2)
			continue;					// Too far away to reach.

		// Make quads around the trunk of the tree.
		AuPoint preb;											// Previous base point.
		AuPoint pret;											// Previous top point.
		for(int side=0; side<=8; side++)
		{
			// Panel id is the commodity id, and a tree indicator bit.
			quint16 treePanelId = (*ri).CommodityId() | 0x8000;	// Top bit says it's a tree. We need this to get plant dna.

			float angle = PIf*2 * side / 8.f;					// Angle of this pass.
			AuPoint curb = AuPoint((*ri).TrunkRadius(), 0, 0).RotateZ(angle);
			AuPoint curt = AuPoint((*ri).TrunkRadius(), 0, (*ri).TrunkLength()).RotateZ(angle);
			if(side)
			{
				// Not the first loop iteration so we have preb and pret points to make a quad.
				// Create a quad at the resource location relative to the terrain.
				AuQuad trunkQ = AuQuad(preb, pret, curt, curb);
				trunkQ.Transform((*ri).Transform());

				// Transform the quad to be relative to the viewer.
				trunkQ.Transform(tModel);
				aControlPanels.append(trunkQ);
				idPanels.append(treePanelId);
			}
			preb = curb;
			pret = curt;
		}
	}

	// Grass
	for(QMap<AuResKey, AuGlobeFlora>::const_iterator ri = m_Grass.cbegin(); ri != m_Grass.cend(); ri++)
	{
		// Skip resources that are too far away to be reached.
		AuPoint loc = tModel.Project((*ri).Location());
		if(loc.Length2() > maxReach2)
			continue;					// Too far away to reach.

		// Create some quads at the resource location relative to the terrain.
		AuQuad qres0(q0);
		qres0.Transform((*ri).Transform());

		// Transform the resource quads to be relative to the viewer.
		qres0.Transform(tModel);
		aControlPanels.append(qres0);
		idPanels.append(CID_Seed);	// Panel id is the commodity id. Only seeds can be gathered from grass.
	}

	// Aquatic Grass does not produce seeds.

	// Water can be foraged if the world has water and the test location is in the water.
	if(sceneAtom->IsInWater() && HydrographicLiquid() == HYDRO_Water)
	{
		// Create a quad that is in the space of the scene atom.
		double cgHeight = sceneAtom->GroundHeightAboveCG();
		AuQuad waterQ(AuPoint(-8,-8,-cgHeight), AuPoint(-8,8,-cgHeight), AuPoint(8,8,-cgHeight), AuPoint(8,-8,-cgHeight));
		aControlPanels.append(waterQ);
		idPanels.append(CID_Water);			// Panel id is the commodity id.
	}
}

void DaWorldGlobe::EnumViewPanelControls(qint16 panelId, QList<AuControlButton>& controls, AuAtomRenderInfo& ari) const
{
	bool isTree = panelId & 0x8000;
	bool isAquatic = panelId & 0x4000;
	COMMODITYID cid = (COMMODITYID)(panelId & 0x3fff);
	GLuint texCID = ari.CommodityTextureN(cid);
	GLuint texSeed = ari.CommodityTextureN(CID_Seed);

	if(cid != CID_Seed)
		controls.append(AuControlButton(tr("Forage"), Id(), panelId, CI_ForageCID, texCID));

	// Aquatic plants do not give up seeds.
	if(!isAquatic)
	{
		if(isTree)
			controls.append(AuControlButton(tr("Seed"), Id(), panelId, CI_ForageSeed, texSeed));
		else if(DbCommodity::IsShrubResource(cid))
			controls.append(AuControlButton(tr("Seed"), Id(), panelId, CI_ForageSeed, texSeed));
		else if(cid == CID_Seed)
			controls.append(AuControlButton(tr("Seed"), Id(), panelId, CI_ForageSeed, texSeed));
	}
}

// This is how mouse control inputs activate controls in the control input array.
// Controls in aActiveControls are activated accordingly.
void DaWorldGlobe::SampleControlPanelInput(qint16 idPanel, const AuPoint& /*fPanelLoc*/,
		DiControlInputArray& aActiveControls, bool /*bContinuous*/)
{
	aActiveControls.append(DiControlInput(idPanel, CI_Forage));
}

// This is how all control inputs are passed to an atom.
// Only control inputs that have been returned by EnumControlInputs will be passed.
// Only control inputs that have been activated will be passed.
void DaWorldGlobe::ProcessControlInput(const DiControlInputArray &aActiveControls, DaPerson *pSceneAtom, const AuGearPos& pos,
		qint8 /*chSelValue*/, CONTROL_CONTEXT cc, int msElapsed)
{
	Q_UNUSED(pos);
	Q_UNUSED(msElapsed);
	// When simulating local motion, we don't change atoms in the environment.
	// Just return and wait for the server to do the work.
	if(cc == CONTROL_Client)
		return;

	for(int ic=0; ic<aActiveControls.count(); ic++)
	{
		const DiControlInput &ci = aActiveControls[ic];
		switch(ci.GetId())
		{
		case CI_Forage:
			// Determine what has been foraged from the environment.
			{
				// Forage a commodity from the environment.
				COMMODITYID cid = (COMMODITYID)(ci.PanelId() & 0x3fff);
				pSceneAtom->Forage(this, cid, ci.PanelId() & 0x8000, 0);	// Forage one or more commodities from the environment.
			}
			break;
		case CI_ForageCID:
			// Determine what has been foraged from the environment.
			{
				// Forage a commodity from the environment.
				COMMODITYID cid = (COMMODITYID)(ci.PanelId() & 0x3fff);
				pSceneAtom->Forage(this, cid, ci.PanelId() & 0x8000, 1);	// Forage a commodity from the environment.
			}
			break;
		case CI_ForageSeed:
			// Determine what has been foraged from the environment.
			{
				// Forage a commodity from the environment.
				COMMODITYID cid = (COMMODITYID)(ci.PanelId() & 0x3fff);
				pSceneAtom->Forage(this, cid, ci.PanelId() & 0x8000, 2);	// Forage a seed from the environment.
			}
			break;
		}
	}
}

// 'fromLoc' and 'toLoc' are relative to this terrain patch. Both locations are expected to be IN this terrain patch.
// Returns next location in direction of path that will avoid obstructions to get to 'toLoc' from 'fromLoc'.
// Returns 'toLoc' if the path is not obstructed.
// Returns 0,0 if no path could be found.
AuPoint DaWorldGlobe::NextPathLocation(const AuPoint& /*fromLoc*/, const AuPoint& toLoc) const
{
	//DHH DaWorldGlobe::NextPathLocation
	return toLoc;
}

bool DaWorldGlobe::ConstrainCamera(const DaAtom* subatom, AuMatrix4x4& camera) const
{
	// Create a matrix to calculate camera locations in my space.
	AuMatrix4x4 m = subatom->Transform() * camera;

	// Prevent looking below the ground.
	AuPoint lookLoc = m.Project(0,0,-1.5);										// Look at a point 1.5' from the camera.
	double lookAlt = AltitudeMSL(lookLoc);
	AuGlobeLL lookLL;
	LLOfLoc(lookLL, lookLoc);
	double lookTerAlt = SurfaceAltitudeMSL(lookLL);
	if(lookAlt < lookTerAlt)
	{
		// Look point is below the ground.
		// Move camera backward by the amount it is looking below the ground.
		camera.Translate(0, 0, lookTerAlt - lookAlt);
		return true;
	}
	return false;
}

void DaWorldGlobe::AdjustNavLocation(const AuPoint& shipLoc, AuPoint& navLoc) const
{
	AuPoint sysLoc = EnvLocation();
	double navDist = navLoc.Distance(sysLoc);
	double safeDist = AtmosphereRadius() + ParkAltAboveSun();		// Navigators never plan to go closer than parking orbit.
	if(navDist < safeDist)
	{
		// Nav location is too close to this planet. Move away.
		if(shipLoc.FuzzyEquals(sysLoc))
		{
			// Ship location is at the center of this planet.
			// Move navLoc straight away from the planet to a safe distance.
			AuPoint navVec = navLoc - sysLoc;
			navVec.Unit(safeDist);
			navLoc = sysLoc + navVec;
		}
		else
		{
			// Nav point is too close to the planet.
			// Move the nav point toward the shipLoc to a safe distance.
			AuPoint navVec = shipLoc - sysLoc;
			navVec.Unit(safeDist);
			navLoc = sysLoc + navVec;
		}
	}

	DaAtom::AdjustNavLocation(shipLoc, navLoc);
}

void DaWorldGlobe::QueryMineResources(const DaBd* mine, QList<COMMODITYID>& rockCIDs) const
{
	// List all mining commodities.
	QList<COMMODITYID> mineCIDs;
	const DgData& gd = g_Au.LockDataForRead();
	for(DbManufacturingProcessArray::const_iterator mpi = gd.m_bManufacturingProcessArray.cbegin();
			mpi != gd.m_bManufacturingProcessArray.cend(); mpi++)
	{
		if((*mpi).m_idi != mine->IndustryId())
			continue;
		if(DbCommodity::IsPatent((COMMODITYID)(*mpi).m_idc))
			continue;
		mineCIDs.append((COMMODITYID)(*mpi).m_idc);
	}
	g_Au.UnlockData();

	// Test each possible mining commodity to see if it is present at the mine.
	AuMatrix4x4 mBld = mine->Transform();
	AuPoint siteCen = mBld.Project(mine->SiteCenter());
	for(QList<COMMODITYID>::iterator it = mineCIDs.begin(); it != mineCIDs.end(); it++)
		if(TestRockResource(mBld, siteCen, mine->SiteBoxRadius(), *it))
			rockCIDs.append(*it);

	// Rocks are always available where any other mine resources exist.
	if(!rockCIDs.empty() && !rockCIDs.contains(CID_Stone))
		rockCIDs.append(CID_Stone);
}

void DaWorldGlobe::QueryWellResources(const DaBd* well, QList<COMMODITYID>& wellCIDs) const
{
	// Water is always available as a choice if the environment has it.
	if(HydrographicLiquid() == HYDRO_Water)
		wellCIDs.append(CID_Water);

	// List all well commodities.
	QList<COMMODITYID> drillableCIDs;
	const DgData& gd = g_Au.LockDataForRead();
	for(DbManufacturingProcessArray::const_iterator mpi = gd.m_bManufacturingProcessArray.cbegin();
			mpi != gd.m_bManufacturingProcessArray.cend(); mpi++)
	{
		if((*mpi).m_idi != well->IndustryId())
			continue;
		if(DbCommodity::IsPatent((COMMODITYID)(*mpi).m_idc))
			continue;
		if((*mpi).m_idc == CID_Water)
			continue;
		drillableCIDs.append((COMMODITYID)(*mpi).m_idc);
	}
	g_Au.UnlockData();

	// Test each possible well commodity to see if it is present at the well.
	AuMatrix4x4 mBld = well->Transform();
	AuPoint siteCen = mBld.Project(well->SiteCenter());
	for(QList<COMMODITYID>::iterator it = drillableCIDs.begin(); it != drillableCIDs.end(); it++)
		if(TestRockResource(mBld, siteCen, well->SiteBoxRadius(), *it))
			wellCIDs.append(*it);
}

// Returns true if a compass can provide directional guidance on this world at 'loc', which is relative to this world.
// Sets 'north' and 'east' to unit vectors from loc that point to the north and east respectively, parallel with the surface.
// Sets 'up' to a unit vector pointing up from loc with respect to gravity.
bool DaWorldGlobe::CompassVectors(const AuPoint& loc, AuPoint& north, AuPoint& east, AuPoint& up) const
{
	// Determine north direction vector.
	if(loc.y > 0)
	{
		// loc is north of the equator.
		AuPoint vn = AuPoint(0,0,SeaLevelRadius()) - loc;					// Vector to north pole from loc.
		double rdn = vn.Length();									// Distance to north pole.
		if(rdn != 0.0)
			north = vn/rdn;
		else
			north = AuPoint(0,0,1);
	}
	else
	{
		// loc is south of the equator.
		AuPoint vn = loc - AuPoint(0,0,-SeaLevelRadius());					// Vector from south pole to loc.
		double rdn = vn.Length();									// Distance to south pole.
		if(rdn != 0.0)
			north = vn/rdn;
		else
			north = AuPoint(0,0,1);
	}

	// Calculate the east and north vectors to be parallel to the globe at loc.
	up = -GravityDir(loc);
	east = north.Cross(up);
	east.Unit();
	north = up.Cross(east);
	north.Unit();
	return true;
}

void DaWorldGlobe::CreateGeologicalFeatures(const AuDice& Cdice)
{
	AuDice dice(Cdice);

	AuGeologicalFeatures& geof = LockGeologicalFeaturesForWrite();
	Q_ASSERT(geof.isEmpty());

	//-----
	// Tables of data for creating geological features on different types of planets.

	// Moons (size 1 and 2)
	quint8 moonGeoTypes[] =
	{
		AuGeoChasm::GeoType(),
		AuGeoCrater::GeoType(),
		AuGeoCrater::GeoType(),
		AuGeoCrater::GeoType(),
		AuGeoCrater::GeoType(),
		AuGeoCrater::GeoType(),
		AuGeoValley::GeoType(),
		AuGeoFissure::GeoType(),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_CraterChain),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_CraterChain),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Basin),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Rille),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Scarp),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_RayCrater),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_RayCrater),
	};
	int moonGeoTypeCount = sizeof(moonGeoTypes) / sizeof(quint8);

	// Inferno world except moons.
	quint8 infernoGeoTypes[] =
	{
		AuGeoChasm::GeoType(),
		AuGeoChasm::GeoType(),
		AuGeoCrater::GeoType(),
		AuGeoCrater::GeoType(),
		AuGeoMesa::GeoType(),
		AuGeoValley::GeoType(),
		AuGeoValley::GeoType(),
		AuGeoVolcano::GeoType(),
		AuGeoVolcano::GeoType(),
		AuGeoVolcano::GeoType(),
		AuGeoVolcano::GeoType(),
		AuGeoVolcano::GeoType(),
		AuGeoFissure::GeoType(),
		AuGeoFissure::GeoType(),
		AuGeoVent::GeoType(),
		AuGeoVent::GeoType(),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_CalderaLake),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_CalderaLake),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_ShieldVolcano),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_LavaChannel),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_LavaChannel),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_CollapsePits),
	};
	int infernoGeoTypeCount = sizeof(infernoGeoTypes) / sizeof(quint8);

	// Inner world except moons, no significant water.
	quint8 innerDryGeoTypes[] =
	{
		AuGeoChasm::GeoType(),
		AuGeoChasm::GeoType(),
		AuGeoCrater::GeoType(),
		AuGeoCrater::GeoType(),
		AuGeoMesa::GeoType(),
		AuGeoValley::GeoType(),
		AuGeoValley::GeoType(),
		AuGeoVolcano::GeoType(),
		AuGeoVolcano::GeoType(),
		AuGeoVolcano::GeoType(),
		AuGeoVolcano::GeoType(),
		AuGeoFissure::GeoType(),
		AuGeoVent::GeoType(),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_DuneField),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_SaltFlat),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Buttes),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_DryCanyon),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Escarpment),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_ShieldVolcano),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_CollapsePits),
	};
	int innerDryGeoTypeCount = sizeof(innerDryGeoTypes) / sizeof(quint8);

	// Inner world except moons, with significant water.
	quint8 innerWetGeoTypes[] =
	{
		AuGeoChasm::GeoType(),
		AuGeoChasm::GeoType(),
		AuGeoCrater::GeoType(),
		AuGeoCrater::GeoType(),
		AuGeoMesa::GeoType(),
		AuGeoRiverPath::GeoType(),
		AuGeoRiverPath::GeoType(),
		AuGeoRiverPath::GeoType(),
		AuGeoRiverPath::GeoType(),
		AuGeoRiverPath::GeoType(),
		AuGeoValley::GeoType(),
		AuGeoValley::GeoType(),
		AuGeoVolcano::GeoType(),
		AuGeoVolcano::GeoType(),
		AuGeoVolcano::GeoType(),
		AuGeoVolcano::GeoType(),
		AuGeoVent::GeoType(),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Lake),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Atoll),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Delta),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Sinkholes),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Escarpment),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_CalderaLake),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Buttes),
	};
	int innerWetGeoTypeCount = sizeof(innerWetGeoTypes) / sizeof(quint8);

	// Habitable world except moons, no significant water.
	quint8 habitableDryGeoTypes[] =
	{
		AuGeoChasm::GeoType(),
		AuGeoChasm::GeoType(),
		AuGeoCrater::GeoType(),
		AuGeoMesa::GeoType(),
		AuGeoMesa::GeoType(),
		AuGeoValley::GeoType(),
		AuGeoValley::GeoType(),
		AuGeoVolcano::GeoType(),
		AuGeoVolcano::GeoType(),
		AuGeoVolcano::GeoType(),
		AuGeoFissure::GeoType(),
		AuGeoVent::GeoType(),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_DuneField),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_DuneField),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_SaltFlat),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Buttes),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_DryCanyon),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Escarpment),
	};
	int habitableDryGeoTypeCount = sizeof(habitableDryGeoTypes) / sizeof(quint8);

	// Habitable world except moons, with significant water.
	quint8 habitableWetGeoTypes[] =
	{
		AuGeoChasm::GeoType(),
		AuGeoChasm::GeoType(),
		AuGeoCrater::GeoType(),
		AuGeoMesa::GeoType(),
		AuGeoMesa::GeoType(),
		AuGeoRiverPath::GeoType(),
		AuGeoRiverPath::GeoType(),
		AuGeoRiverPath::GeoType(),
		AuGeoRiverPath::GeoType(),
		AuGeoRiverPath::GeoType(),
		AuGeoRiverPath::GeoType(),
		AuGeoValley::GeoType(),
		AuGeoValley::GeoType(),
		AuGeoVolcano::GeoType(),
		AuGeoVolcano::GeoType(),
		AuGeoVolcano::GeoType(),
		AuGeoVent::GeoType(),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Lake),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Lake),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Atoll),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Fjord),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Delta),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Sinkholes),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Escarpment),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_CalderaLake),
	};
	int habitableWetGeoTypeCount = sizeof(habitableWetGeoTypes) / sizeof(quint8);

	// Outer world except moons, no significant water.
	quint8 outerDryGeoTypes[] =
	{
		AuGeoChasm::GeoType(),
		AuGeoChasm::GeoType(),
		AuGeoChasm::GeoType(),
		AuGeoCrater::GeoType(),
		AuGeoMesa::GeoType(),
		AuGeoMesa::GeoType(),
		AuGeoValley::GeoType(),
		AuGeoVolcano::GeoType(),
		AuGeoVolcano::GeoType(),
		AuGeoFissure::GeoType(),
		AuGeoVent::GeoType(),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_DuneField),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_SaltFlat),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Buttes),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_DryCanyon),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_GlacialValley),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_CrevasseField),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Escarpment),
	};
	int outerDryGeoTypeCount = sizeof(outerDryGeoTypes) / sizeof(quint8);

	// Outer world except moons, no significant water.
	quint8 outerWetGeoTypes[] =
	{
		AuGeoChasm::GeoType(),
		AuGeoChasm::GeoType(),
		AuGeoChasm::GeoType(),
		AuGeoCrater::GeoType(),
		AuGeoMesa::GeoType(),
		AuGeoMesa::GeoType(),
		AuGeoRiverPath::GeoType(),
		AuGeoRiverPath::GeoType(),
		AuGeoRiverPath::GeoType(),
		AuGeoRiverPath::GeoType(),
		AuGeoRiverPath::GeoType(),
		AuGeoValley::GeoType(),
		AuGeoVolcano::GeoType(),
		AuGeoVolcano::GeoType(),
		AuGeoVent::GeoType(),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Lake),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Fjord),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Fjord),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Delta),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Sinkholes),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_GlacialValley),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Escarpment),
	};
	int outerWetGeoTypeCount = sizeof(outerWetGeoTypes) / sizeof(quint8);

	// Frigid world except moons.
	quint8 frigidGeoTypes[] =
	{
		AuGeoChasm::GeoType(),
		AuGeoChasm::GeoType(),
		AuGeoChasm::GeoType(),
		AuGeoChasm::GeoType(),
		AuGeoChasm::GeoType(),
		AuGeoCrater::GeoType(),
		AuGeoCrater::GeoType(),
		AuGeoMesa::GeoType(),
		AuGeoMesa::GeoType(),
		AuGeoMesa::GeoType(),
		AuGeoValley::GeoType(),
		AuGeoValley::GeoType(),
		AuGeoVolcano::GeoType(),
		AuGeoFissure::GeoType(),
		AuGeoVent::GeoType(),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_GlacialValley),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_GlacialValley),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_IceSheet),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_IceSheet),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Cryovolcano),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Cryovolcano),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_CrevasseField),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_CrevasseField),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Scarp),
	};
	int frigidGeoTypeCount = sizeof(frigidGeoTypes) / sizeof(quint8);

	quint8 penumbralGeoTypes[] =
	{
		AuGeoChasm::GeoType(),
		AuGeoChasm::GeoType(),
		AuGeoCrater::GeoType(),
		AuGeoCrater::GeoType(),
		AuGeoCrater::GeoType(),
		AuGeoMesa::GeoType(),
		AuGeoFissure::GeoType(),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_CraterChain),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Basin),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_IceSheet),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_IceSheet),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_CrevasseField),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Scarp),
	};
	int penumbralGeoTypeCount = sizeof(penumbralGeoTypes) / sizeof(quint8);

	quint8 penumbralDryGeoTypes[] =
	{
		AuGeoCrater::GeoType(),
		AuGeoCrater::GeoType(),
		AuGeoCrater::GeoType(),
		AuGeoCrater::GeoType(),
		AuGeoChasm::GeoType(),
		AuGeoFissure::GeoType(),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_RayCrater),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_RayCrater),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_CraterChain),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Basin),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Scarp),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Scarp),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Rille),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_CollapsePits),
	};
	int penumbralDryGeoTypeCount = sizeof(penumbralDryGeoTypes) / sizeof(quint8);

	quint8 penumbralWetGeoTypes[] =
	{
		AuGeoCrater::GeoType(),
		AuGeoFissure::GeoType(),
		AuGeoFissure::GeoType(),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_IceSheet),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_IceSheet),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_IceSheet),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_CrevasseField),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_CrevasseField),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_CrevasseField),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Cryovolcano),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Cryovolcano),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Rille),
		AuGeoLandform::GeoType(AuGeoLandform::KIND_Scarp),
	};
	int penumbralWetGeoTypeCount = sizeof(penumbralWetGeoTypes) / sizeof(quint8);

	//-----

	// Select the appropriate table of geological feature types.
	int features;
	quint8* geoTypes;
	int geoTypeCount;
	if(OrbitZone() == OZONE_Penumbral)
	{
		features = dice.Roll(2, 4, 0);
		if(Hydrographics() < 15)
		{
			geoTypes = penumbralDryGeoTypes;
			geoTypeCount = penumbralDryGeoTypeCount;
		}
		else if(Hydrographics() > 55)
		{
			geoTypes = penumbralWetGeoTypes;
			geoTypeCount = penumbralWetGeoTypeCount;
		}
		else
		{
			geoTypes = penumbralGeoTypes;
			geoTypeCount = penumbralGeoTypeCount;
		}
	}
	else if(!CanHaveAtmosphere())
	{
		// Moons are small and have no atmosphere so give them lots of features.
		features = dice.Roll(3, 6, 4);
		geoTypes = moonGeoTypes;
		geoTypeCount = moonGeoTypeCount;
	}
	else
	{
		// Larger worlds have more geological features.
		// Less geological features are visible when the atmosphere density is higher. They erode more quickly.
		// Less geological features are visible when the world is more covered with water.
		// radius/3 is 1..4 (<=2 already handled)
		// atmDensity/20 is 0..5
		// hydro/20 is 0..5
		int mod = m_Radius100km/30 - m_byAtmDensity/20 - Hydrographics()/20 + 3;// mod range is -6 to 7 (2 - 2 - 3 + 3 = 0 at Earth)
		mod /= 3;																// mod range is -2 to 2 (0 at Earth)
		features = dice.Roll(3, 4, mod);
		switch(OrbitZone())
		{
		case OZONE_Inferno:
			geoTypes = infernoGeoTypes;
			geoTypeCount = infernoGeoTypeCount;
			break;
		case OZONE_Inner:
			if(Hydrographics() >= 20 && Hydrographics() <= 80)
			{
				// Wet only includes rivers at the moment. They should not be present when there is too little or too much water.
				geoTypes = innerWetGeoTypes;
				geoTypeCount = innerWetGeoTypeCount;
			}
			else
			{
				geoTypes = innerDryGeoTypes;
				geoTypeCount = innerDryGeoTypeCount;
			}
			break;
		case OZONE_Habitable:
			if(Hydrographics() >= 20 && Hydrographics() <= 80)
			{
				// Wet only includes rivers at the moment. They should not be present when there is too little or too much water.
				geoTypes = habitableWetGeoTypes;
				geoTypeCount = habitableWetGeoTypeCount;
			}
			else
			{
				geoTypes = habitableDryGeoTypes;
				geoTypeCount = habitableDryGeoTypeCount;
			}
			break;
		case OZONE_Outer:
			if(Hydrographics() >= 20 && Hydrographics() <= 80)
			{
				// Wet only includes rivers at the moment. They should not be present when there is too little or too much water.
				geoTypes = outerWetGeoTypes;
				geoTypeCount = outerWetGeoTypeCount;
			}
			else
			{
				geoTypes = outerDryGeoTypes;
				geoTypeCount = outerDryGeoTypeCount;
			}
			break;
		case OZONE_Frigid:
			geoTypes = frigidGeoTypes;
			geoTypeCount = frigidGeoTypeCount;
			break;
		default:
			Q_ASSERT(false);			// Bogus orbit zone?
			UnlockGeologicalFeatures();
			return;
		}
	}

	// Create the geological features.
	while(features--)
	{
		quint8 geoType = dice.Roll(1, geoTypeCount, -1);
		AuGeologicalFeature* geo = AuGeologicalFeature::Create(geoTypes[geoType]);
		if(!geo)
			continue;	// Shouldn't happen.
		geo->RandomInit(*this, dice, geof);
		dice.Random();
		geof.append(geo);
	}

	if(dice.Roll(1, 15, 0) == 1)
	{
		static const int moonWonders[] =
		{
			AuGeoLandform::KIND_GreatCrater, AuGeoLandform::KIND_ImpactTrain, AuGeoLandform::KIND_TheScar,
			AuGeoLandform::KIND_StarfallField, AuGeoLandform::KIND_ChasmPit, AuGeoLandform::KIND_RingMountains,
		};
		static const int infernoWonders[] =
		{
			AuGeoLandform::KIND_TitanCaldera, AuGeoLandform::KIND_BlackGlassPlain, AuGeoLandform::KIND_CinderConeField,
			AuGeoLandform::KIND_ChasmPit, AuGeoLandform::KIND_TheScar, AuGeoLandform::KIND_WorldRift,
		};
		static const int frigidWonders[] =
		{
			AuGeoLandform::KIND_GlacierThrone, AuGeoLandform::KIND_IceLabyrinth, AuGeoLandform::KIND_WorldRift,
			AuGeoLandform::KIND_ChasmPit, AuGeoLandform::KIND_RingMountains, AuGeoLandform::KIND_ShatteredPlateau,
		};
		static const int dryWonders[] =
		{
			AuGeoLandform::KIND_DuneSea, AuGeoLandform::KIND_ShatteredPlateau, AuGeoLandform::KIND_SpiralMesa,
			AuGeoLandform::KIND_BullseyeDome, AuGeoLandform::KIND_CraterGarden, AuGeoLandform::KIND_PetrifiedGrove,
			AuGeoLandform::KIND_RingMountains, AuGeoLandform::KIND_CanyonDelta, AuGeoLandform::KIND_MountainWall,
			AuGeoLandform::KIND_InlandSea, AuGeoLandform::KIND_StoneForest, AuGeoLandform::KIND_SkySteps,
			AuGeoLandform::KIND_TitanCaldera, AuGeoLandform::KIND_GreatCrater, AuGeoLandform::KIND_WorldRift,
		};
		static const int wetWonders[] =
		{
			AuGeoLandform::KIND_WorldRift, AuGeoLandform::KIND_StoneForest, AuGeoLandform::KIND_ThousandLakes,
			AuGeoLandform::KIND_Fjordland, AuGeoLandform::KIND_ArchipelagoCrown, AuGeoLandform::KIND_SkySteps,
			AuGeoLandform::KIND_TwinPeaks, AuGeoLandform::KIND_SunkenForest, AuGeoLandform::KIND_ChasmPit,
			AuGeoLandform::KIND_StairFallsGorge, AuGeoLandform::KIND_MountainWall, AuGeoLandform::KIND_InlandSea,
			AuGeoLandform::KIND_CraterGarden, AuGeoLandform::KIND_GreatCrater, AuGeoLandform::KIND_TitanCaldera,
		};
		static const int penumbralWonders[] =
		{
			AuGeoLandform::KIND_StarfallField, AuGeoLandform::KIND_BullseyeDome, AuGeoLandform::KIND_ImpactTrain,
			AuGeoLandform::KIND_GlacierThrone, AuGeoLandform::KIND_IceLabyrinth, AuGeoLandform::KIND_WorldRift,
		};
		static const int penumbralDryWonders[] =
		{
			AuGeoLandform::KIND_StarfallField, AuGeoLandform::KIND_BullseyeDome, AuGeoLandform::KIND_ImpactTrain,
			AuGeoLandform::KIND_BlackGlassPlain, AuGeoLandform::KIND_WorldRift, AuGeoLandform::KIND_ChasmPit,
		};
		const int* wonders;
		int wonderCount;
		if(OrbitZone() == OZONE_Penumbral && Hydrographics() < 15)
		{
			wonders = penumbralDryWonders;
			wonderCount = sizeof(penumbralDryWonders) / sizeof(int);
		}
		else if(OrbitZone() == OZONE_Penumbral)
		{
			wonders = penumbralWonders;
			wonderCount = sizeof(penumbralWonders) / sizeof(int);
		}
		else if(!CanHaveAtmosphere())
		{
			wonders = moonWonders;
			wonderCount = sizeof(moonWonders) / sizeof(int);
		}
		else if(OrbitZone() == OZONE_Inferno)
		{
			wonders = infernoWonders;
			wonderCount = sizeof(infernoWonders) / sizeof(int);
		}
		else if(OrbitZone() == OZONE_Frigid)
		{
			wonders = frigidWonders;
			wonderCount = sizeof(frigidWonders) / sizeof(int);
		}
		else if(Hydrographics() >= 20)
		{
			wonders = wetWonders;
			wonderCount = sizeof(wetWonders) / sizeof(int);
		}
		else
		{
			wonders = dryWonders;
			wonderCount = sizeof(dryWonders) / sizeof(int);
		}
		AuGeologicalFeature* geo = AuGeologicalFeature::Create(AuGeoLandform::GeoType(wonders[dice.Roll(1, wonderCount, -1)]));
		if(geo)
		{
			geo->RandomInit(*this, dice, geof);
			geof.append(geo);
		}
	}

	UnlockGeologicalFeatures();
}

AuPoint DaWorldGlobe::ResourceZoneLandingSite(int zone) const
{
	// Grid search the area for a landing site. I can work hard at this because the result is cached.
	float lonarc = PIf / ResourceZones();						// Arc from center to longitude extent of resource zone.
	float latarc = PolarLatitude();								// Arc from equator to latitude extent of resource zone.
	float lonmid = (float)zone / (float)ResourceZones() * (PIf*2) - PIf + lonarc;	// Center longitude of resource zone.

	// Search from the center to the arc extents. We'll stop when we find a land location that is good enough.
	// 2 degree increments is tight enough.
	double bestAngle = PIf;
	AuPoint bestLoc;					// 0,0 means we didn't find one.
	for(float lat=DEG2RADf; lat < latarc; lat += DEG2RADf*2)
	{
		for(float lon=DEG2RADf; lon<lonarc; lon += DEG2RADf*2)
		{
			// Check four locations relative to the center.
			// +, +
			AuGlobeLL ckll(lonmid + lon, lat);
			double terAltMSL = SurfaceAltitudeMSL(ckll);
			if(terAltMSL >= 1)
			{
				// Found land. Test for presense of geological features by comparing terrain altitude without them.
				double geoAltMSL = GeologicalTerrainAltitudeMSL(ckll);
				if(fabs(geoAltMSL - terAltMSL) < FeetPerMeter())
				{
					// Test steepness of terrain.
					AuPoint ckloc(LocOfLL(ckll));
					ElevateLocMSL(ckloc, terAltMSL);
					AuPoint terN = TerrainNormal(ckloc, 20*FeetPerMeter());
					AuPoint terG = -GravityDir(ckloc);
					double angle = terN.AngleTo(terG);
					if(angle < DEG2RAD*5)
						return ckloc;								// Location is within 5 degrees of level. Good enough.
					else if(angle < bestAngle)
					{
						bestAngle = angle;
						bestLoc = ckloc;
					}
				}
			}

			// +, -
			ckll = AuGlobeLL(lonmid + lon, -lat);
			terAltMSL = SurfaceAltitudeMSL(ckll);
			if(terAltMSL >= 1)
			{
				// Found land. Test for presense of geological features by comparing terrain altitude without them.
				double geoAltMSL = GeologicalTerrainAltitudeMSL(ckll);
				if(fabs(geoAltMSL - terAltMSL) < FeetPerMeter())
				{
					// Test steepness of terrain.
					AuPoint ckloc(LocOfLL(ckll));
					ElevateLocMSL(ckloc, terAltMSL);
					AuPoint terN = TerrainNormal(ckloc, 20*FeetPerMeter());
					AuPoint terG = -GravityDir(ckloc);
					double angle = terN.AngleTo(terG);
					if(angle < DEG2RAD*5)
						return ckloc;								// Location is within 5 degrees of level. Good enough.
					else if(angle < bestAngle)
					{
						bestAngle = angle;
						bestLoc = ckloc;
					}
				}
			}

			// -, +
			ckll = AuGlobeLL(lonmid - lon, lat);
			terAltMSL = SurfaceAltitudeMSL(ckll);
			if(terAltMSL >= 1)
			{
				// Found land. Test for presense of geological features by comparing terrain altitude without them.
				double geoAltMSL = GeologicalTerrainAltitudeMSL(ckll);
				if(fabs(geoAltMSL - terAltMSL) < FeetPerMeter())
				{
					// Test steepness of terrain.
					AuPoint ckloc(LocOfLL(ckll));
					ElevateLocMSL(ckloc, terAltMSL);
					AuPoint terN = TerrainNormal(ckloc, 20*FeetPerMeter());
					AuPoint terG = -GravityDir(ckloc);
					double angle = terN.AngleTo(terG);
					if(angle < DEG2RAD*5)
						return ckloc;								// Location is within 5 degrees of level. Good enough.
					else if(angle < bestAngle)
					{
						bestAngle = angle;
						bestLoc = ckloc;
					}
				}
			}

			// -, -
			ckll = AuGlobeLL(lonmid - lon, -lat);
			terAltMSL = SurfaceAltitudeMSL(ckll);
			if(terAltMSL >= 1)
			{
				// Found land. Test for presense of geological features by comparing terrain altitude without them.
				double geoAltMSL = GeologicalTerrainAltitudeMSL(ckll);
				if(fabs(geoAltMSL - terAltMSL) < FeetPerMeter())
				{
					// Found land. Test steepness of terrain.
					AuPoint ckloc(LocOfLL(ckll));
					ElevateLocMSL(ckloc, terAltMSL);
					AuPoint terN = TerrainNormal(ckloc, 20*FeetPerMeter());
					AuPoint terG = -GravityDir(ckloc);
					double angle = terN.AngleTo(terG);
					if(angle < DEG2RAD*5)
						return ckloc;								// Location is within 5 degrees of level. Good enough.
					else if(angle < bestAngle)
					{
						bestAngle = angle;
						bestLoc = ckloc;
					}
				}
			}
		}
	}

	return bestLoc;
}

void DaWorldGlobe::PrepareForScan()
{
	DaWorldSphere::PrepareForScan();
	InitSystemPosition();
}

QString DaWorldGlobe::SystemScanReport(int scanEx) const
{
	// Biosphere exists where it is possible. It is shown as 'potential' where it can be grown at a colony. Blank where
	// no biosphere can exist, such as gas giants and rocky rings.
	QString sBio;
	if(CanHaveFauna() || CanHaveFlora())
		sBio = tr("Biosphere");									// Animals or plants exist there.
	else
		sBio = tr("Biosphere Potential");						// No animals or plants exist there but a colony could make them.

	QString sOrbitZone;
	switch(OrbitZone())
	{
	case OZONE_Inferno:
		sOrbitZone = QObject::tr("Inferno Zone");
		break;
	case OZONE_Inner:
		sOrbitZone = QObject::tr("Inner Zone");
		break;
	case OZONE_Habitable:
		sOrbitZone = QObject::tr("Habitable Zone");
		break;
	case OZONE_Outer:
		sOrbitZone = QObject::tr("Outer Zone");
		break;
	case OZONE_Frigid:
		sOrbitZone = QObject::tr("Frigid Zone");
		break;
	case OZONE_Penumbral:
		sOrbitZone = QObject::tr("Penumbral Zone");
		break;
	case OZONE_DeepSpace:
		sOrbitZone = QObject::tr("Deep Space");
		break;
	}

	QString sLiquid;
	switch(HydrographicLiquid())
	{
	case HYDRO_Lava:
		sLiquid = QObject::tr("Lava");
		break;
	case HYDRO_Water:
		sLiquid = QObject::tr("Water");
		break;
	case HYDRO_None:
	case HYDRO_SupercooledLiquid:
		sLiquid = QObject::tr("Liquid");
		break;
	}

	QString sBodyType = BodyTypeName();

	double rdia = SeaLevelAltitude() * 2.;	// Diameter in feet.
	rdia /= FeetPerMeter();			// Convert to meters.
	rdia = round(rdia/100) * 100;	// Round to nearest 100 meters.
	QString sSize = QObject::tr("%L1m Diameter").arg(rdia);
	QString sGrav = QObject::tr("%1m/s%2 Sea Level Gravity")
		.arg(Gravity(SeaLevelAltitude())/FeetPerMeter(), 0,'f',2)
		.arg(AuGlobal::SquaredSymbol());

	QString sAtm;
	if(HasBreathableAtmosphere())
		sAtm = QObject::tr("%2, %1% Density, Breathable")
			.arg(MSLAtmosphereDensity()*100)
			.arg(AtmoTypeName(AtmosphereType()));
	else if(MSLAtmosphereDensity() > 0)
		sAtm = QObject::tr("%2, %1% Density, Toxic")
			.arg(MSLAtmosphereDensity()*100)
			.arg(AtmoTypeName(AtmosphereType()));
	else
		sAtm = QObject::tr("No Atmosphere");

	QString sWater;
	if(Hydrographics() > 0)
		sWater = QObject::tr("%1% Surface %2").arg(Hydrographics()).arg(sLiquid);
	else
		sWater = QObject::tr("No Surface %1").arg(sLiquid);

	// Make a list of the natural resources the scanner can detect.
	QMap<QString, AuWorldRes_> atmlist;			// Atmosphere resources.
	QMap<QString, AuWorldRes_> biolist;			// Biosphere resources.
	QMap<QString, AuWorldRes_> geolist;			// Geosphere resources.
	QMap<QString, AuWorldRes_> hydlist;			// Geosphere resources.
	if(scanEx == 2)
	{
		// Must scan every resource zone.
		unordered_map<COMMODITYID, int, COMMODITYID_Hash> atmcount;	// Count of total between all zones. We will remove the zero ones at the end.
		unordered_map<COMMODITYID, int, COMMODITYID_Hash> biocount;	// Count of total between all zones. We will remove the zero ones at the end.
		unordered_map<COMMODITYID, int, COMMODITYID_Hash> geocount;	// Count of total between all zones. We will remove the zero ones at the end.
		unordered_map<COMMODITYID, int, COMMODITYID_Hash> hydcount;	// Count of total between all zones. We will remove the zero ones at the end.
		for(int rz=0; rz<ResourceZones(); rz++)
		{
			QString cname;
			AuZoneResource res;
			QueryNaturalResources(res, rz);

			if(rz == 0)
			{
				// These resources exist in only a single planet-wide zone.
				// There is no need to repeat the information in multiple zones.

				// Atmosphere
				COMMODITYID atmres[] =
				{
					CID_Air,
					CID_AntifluxParticles,
					CID_BorexinoPrecipitate,
					CID_Cryozine,
					CID_Hydrogen,
					CID_Ioplasma,
				};
				int atmrescount = sizeof(atmres)/sizeof(COMMODITYID);
				ReportZoneFetchResources(rz, res, atmres, atmrescount, atmcount, atmlist);

				// Hydrosphere
				COMMODITYID hydres[] =
				{
					CID_Hydrographics,
					CID_Magmex,
					CID_Myrathane,
					CID_Flomentum,
					CID_ThermoclineBrine,
					CID_MetallicHydrogen,
				};
				int hydrescount = sizeof(hydres)/sizeof(COMMODITYID);
				ReportZoneFetchResources(rz, res, hydres, hydrescount, hydcount, hydlist);
			}

			// Remaining resources can exist in multiple zones.
			// If they are in any zone, we need to report all the zones so the scanner shows which zone contains each Q.
			// To do this, we'll report all of them and keep count of the total probability.
			// At the end, we'll remove the ones that ended up with zero total probability.

			// Biosphere
			{
				COMMODITYID biores[] =
				{
					CID_Animal,
					CID_Beans,
					CID_Cheese,
					CID_Eggs,
					CID_Fertilizer,
					CID_Fiber,
					CID_Fish,
					CID_Fruit,
					CID_Grain,
					CID_Grapes,
					CID_Herbs,
					CID_Hops,
					CID_Milk,
					CID_Nuts,
					CID_Spices,
					CID_Vegetable,
					CID_Vegetation,
					CID_Wood,
				};
				int biorescount = sizeof(biores)/sizeof(COMMODITYID);
				ReportZoneBioResources(rz, res, biores, biorescount, biocount, biolist);
			}

			// Geosphere
			COMMODITYID geores[] =
			{
				CID_Bolite,
				CID_Coal,
				CID_CrudeOil,
				CID_Crystals,
				CID_Eludium,
				CID_Gems,
				CID_GoldOre,
				CID_Ice,
				CID_Lumenite,
				CID_Minerals,
				CID_NaturalGas,
				CID_Ore,
				CID_Phlogiston,
				CID_Polytaride,
				CID_Radioactives,
				CID_Stone,
				CID_Vulcanite,
				CID_Adamantite,
				CID_Viathol,
				CID_Xenocarbide,
				CID_Zerotrium,
				CID_Kryomethane,
				CID_Nebulex,
				CID_Neutronium,
				CID_TachyonPrecipitate,
			};
			int georescount = sizeof(geores)/sizeof(COMMODITYID);
			ReportZoneFetchResources(rz, res, geores, georescount, geocount, geolist);
		}

		// Remove the ones that ended up with zero total probability.
		for(unordered_map<COMMODITYID, int, COMMODITYID_Hash>::const_iterator bci = atmcount.begin(); bci != atmcount.end(); bci++)
			if(!(*bci).second)
				atmlist.remove(g_Au.CommodityName((*bci).first));
		for(unordered_map<COMMODITYID, int, COMMODITYID_Hash>::const_iterator bci = biocount.begin(); bci != biocount.end(); bci++)
			if(!(*bci).second)
				biolist.remove(g_Au.CommodityName((*bci).first));
		for(unordered_map<COMMODITYID, int, COMMODITYID_Hash>::const_iterator bci = geocount.begin(); bci != geocount.end(); bci++)
			if(!(*bci).second)
				geolist.remove(g_Au.CommodityName((*bci).first));
		for(unordered_map<COMMODITYID, int, COMMODITYID_Hash>::const_iterator bci = hydcount.begin(); bci != hydcount.end(); bci++)
			if(!(*bci).second)
				hydlist.remove(g_Au.CommodityName((*bci).first));
	}

	// Orbital position.
	QString sOrbiting;
	{
		double orbitAngle = PI/2 - Location().ArcTangent_2D();
		while(orbitAngle < 0)
			orbitAngle += PI*2;
		orbitAngle = round(orbitAngle*RAD2DEG);

		sOrbiting = QObject::tr("Orbiting %1 at %2 %3%4")
			.arg(Parent()->Name())
			.arg(AuSensorBlip::FormatBigNumber(Location().Length()))
			.arg(orbitAngle).arg(g_Au.DegreeSymbol());
	}

	// Put it all together.
	QString rpt = QString("<html><big><b>%1</b></big><p>").arg(Name());

	// Show page of general info about the planet.
	rpt += sOrbiting + "<br>";
	rpt += sOrbitZone;

	// Geosphere
	rpt += QObject::tr("<hr><b>Geosphere</b><br>");
	rpt += sBodyType + ", " + sSize;
	rpt += "<br>" + sGrav;
	{
		QString cycle = AuDayNightCycleText(this);
		if(!cycle.isEmpty())
			rpt += "<br>" + cycle;
	}
	if(!geolist.isEmpty())
	{
		rpt += "<br><table border=\"0\" cellpadding=\"2\" cellspacing=\"0\" style=\"background-color: rgb(3, 18, 48);\">";
		rpt += "<tbody>";
		if(ResourceZones() == 1)
		{
			rpt += "<tr><td colspan=\"2\"><b>Resource</b></td><td><b>Quality and Abundance</b></td></tr>";
			for(QMap<QString,AuWorldRes_>::const_iterator ri = geolist.begin(); ri != geolist.end(); ri++)
			{
				QString r0;
				if((*ri).prob[0])
					r0 = QString("Q%1 %2%").arg((*ri).qual[0]).arg((*ri).prob[0]);
				else
					r0 = QString("None");
				rpt += QString("<tr><td><img height=\"16\" src=\"qrc%1\"></td><td>%2</td><td>%3</td></tr>")
					.arg(g_Au.CommodityBitmapName((*ri).cid))
					.arg(g_Au.CommodityName((*ri).cid))
					.arg(r0);
			}
		}
		else if(ResourceZones() == 2)
		{
			rpt += "<tr><td></td><td></td><td colspan=\"3\"><b>Quality and Abundance</b></td></tr>";
			rpt += "<tr><td colspan=\"2\"><b>Resource</b></td><td><b>Zone 1</b></td><td><b>Zone 2</b></td></tr>";
			for(QMap<QString,AuWorldRes_>::const_iterator ri = geolist.begin(); ri != geolist.end(); ri++)
			{
				QString r0, r1;
				if((*ri).prob[0])
					r0 = QString("Q%1 %2%").arg((*ri).qual[0]).arg((*ri).prob[0]);
				else
					r0 = QString("None");
				if((*ri).prob[1])
					r1 = QString("Q%1 %2%").arg((*ri).qual[1]).arg((*ri).prob[1]);
				else
					r1 = QString("None");
				rpt += QString("<tr><td><img height=\"16\" src=\"qrc%1\"></td><td>%2</td><td>%3</td><td>%4</td></tr>")
					.arg(g_Au.CommodityBitmapName((*ri).cid))
					.arg(g_Au.CommodityName((*ri).cid))
					.arg(r0)
					.arg(r1);
			}
		}
		else if(ResourceZones() == 3)
		{
			rpt += "<tr><td></td><td></td><td colspan=\"3\"><b>Quality and Abundance</b></td></tr>";
			rpt += "<tr><td colspan=\"2\"><b>Resource</b></td><td><b>Zone 1</b></td><td><b>Zone 2</b></td><td><b>Zone 3</b></td></tr>";
			for(QMap<QString,AuWorldRes_>::const_iterator ri = geolist.begin(); ri != geolist.end(); ri++)
			{
				QString r0, r1, r2;
				if((*ri).prob[0])
					r0 = QString("Q%1 %2%").arg((*ri).qual[0]).arg((*ri).prob[0]);
				else
					r0 = QString("None");
				if((*ri).prob[1])
					r1 = QString("Q%1 %2%").arg((*ri).qual[1]).arg((*ri).prob[1]);
				else
					r1 = QString("None");
				if((*ri).prob[2])
					r2 = QString("Q%1 %2%").arg((*ri).qual[2]).arg((*ri).prob[2]);
				else
					r2 = QString("None");
				rpt += QString("<tr><td><img height=\"16\" src=\"qrc%1\"></td><td>%2</td><td>%3</td><td>%4</td><td>%5</td></tr>")
					.arg(g_Au.CommodityBitmapName((*ri).cid))
					.arg(g_Au.CommodityName((*ri).cid))
					.arg(r0)
					.arg(r1)
					.arg(r2);
			}
		}
		else
		{
			rpt += "<tr><td></td><td></td><td colspan=\"3\"><b>Quality and Abundance</b></td></tr>";
			rpt += "<tr><td colspan=\"2\"><b>Resource</b></td><td><b>Zone 1</b></td><td><b>Zone 2</b></td><td><b>Zone 3</b></td><td><b>Zone 4</b></td></tr>";
			for(QMap<QString,AuWorldRes_>::const_iterator ri = geolist.begin(); ri != geolist.end(); ri++)
			{
				QString r0, r1, r2, r3;
				if((*ri).prob[0])
					r0 = QString("Q%1 %2%").arg((*ri).qual[0]).arg((*ri).prob[0]);
				else
					r0 = QString("None");
				if((*ri).prob[1])
					r1 = QString("Q%1 %2%").arg((*ri).qual[1]).arg((*ri).prob[1]);
				else
					r1 = QString("None");
				if((*ri).prob[2])
					r2 = QString("Q%1 %2%").arg((*ri).qual[2]).arg((*ri).prob[2]);
				else
					r2 = QString("None");
				if((*ri).prob[3])
					r3 = QString("Q%1 %2%").arg((*ri).qual[3]).arg((*ri).prob[3]);
				else
					r3 = QString("None");
				rpt += QString("<tr><td><img height=\"16\" src=\"qrc%1\"></td><td>%2</td><td>%3</td><td>%4</td><td>%5</td><td>%6</td></tr>")
					.arg(g_Au.CommodityBitmapName((*ri).cid))
					.arg(g_Au.CommodityName((*ri).cid))
					.arg(r0)
					.arg(r1)
					.arg(r2)
					.arg(r3);
			}
		}
		rpt += "</tbody></table>";
	}

	// Hydrosphere
	{
		rpt += QObject::tr("<p><hr><b>Hydrosphere</b><br>");
		rpt += sWater;
		if(!hydlist.isEmpty())
		{
			rpt += "<br><table border=\"0\" cellpadding=\"2\" cellspacing=\"0\" style=\"background-color: rgb(3, 18, 48);\">";
			rpt += "<tbody>";
			rpt += "<tr><td colspan=\"2\"><b>Resource</b></td><td><b>Quality and Abundance</b></td></tr>";
			for(QMap<QString,AuWorldRes_>::const_iterator ri = hydlist.begin(); ri != hydlist.end(); ri++)
				rpt += QString("<tr><td><img height=\"16\" src=\"qrc%1\"></td><td>%2</td><td>Q%3 %4%</td></tr>")
					.arg(g_Au.CommodityBitmapName((*ri).cid))
					.arg(g_Au.CommodityName((*ri).cid))
					.arg((*ri).qual[0])
					.arg((*ri).prob[0]);
			rpt += "</tbody></table>";
		}
	}

	// Atmosphere
	{
		rpt += QObject::tr("<p><hr><b>Atmosphere</b>");
		rpt += "<br>" + sAtm;
		if(!atmlist.isEmpty())
		{
			rpt += "<br><table border=\"0\" cellpadding=\"2\" cellspacing=\"0\" style=\"background-color: rgb(3, 18, 48);\">";
			rpt += "<tbody>";
			rpt += "<tr><td colspan=\"2\"><b>Resource</b></td><td><b>Quality and Abundance</b></td></tr>";
			for(QMap<QString,AuWorldRes_>::const_iterator ri = atmlist.begin(); ri != atmlist.end(); ri++)
				rpt += QString("<tr><td><img height=\"16\" src=\"qrc%1\"></td><td>%2</td><td>Q%3 %4%</td></tr>")
					.arg(g_Au.CommodityBitmapName((*ri).cid))
					.arg(g_Au.CommodityName((*ri).cid))
					.arg((*ri).qual[0])
					.arg((*ri).prob[0]);
			rpt += "</tbody></table>";
		}
	}

	// Biosphere
	if(!biolist.isEmpty())
	{
		rpt += "<p><hr><b>" + sBio + "</b><br>";
		if(CanHaveFauna())
			rpt += "Native animals present.<br>";
		else
			rpt += "No native animals. Potential for agricultural production.<br>";
		if(CanHaveFlora())
			rpt += "Native plants present.<br>";
		else
			rpt += "No native plants. Potential for agricultural production.<br>";
		rpt += "<table border=\"0\" cellpadding=\"2\" cellspacing=\"0\" style=\"background-color: rgb(3, 18, 48);\">";
		rpt += "<tbody>";
		if(ResourceZones() == 1)
		{
			rpt += "<tr><td colspan=\"2\"><b>Resource</b></td><td><b>Quality</b></td></tr>";
			for(QMap<QString,AuWorldRes_>::const_iterator ri = biolist.begin(); ri != biolist.end(); ri++)
				rpt += QString("<tr><td><img height=\"16\" src=\"qrc%1\"></td><td>%2</td><td>Q%3</td></tr>")
					.arg(g_Au.CommodityBitmapName((*ri).cid))
					.arg(g_Au.CommodityName((*ri).cid))
					.arg((*ri).qual[0]);
			rpt += "</tbody></table>";
		}
		else if(ResourceZones() == 2)
		{
			rpt += "<tr><td></td><td></td><td colspan=\"3\"><b>Quality</b></td></tr>";
			rpt += "<tr><td colspan=\"2\"><b>Resource</b></td><td><b>Zone 1</b></td><td><b>Zone 2</b></td></tr>";
			for(QMap<QString,AuWorldRes_>::const_iterator ri = biolist.begin(); ri != biolist.end(); ri++)
			{
				QString r0, r1;
				if((*ri).prob[0])
					r0 = QString("Q%1").arg((*ri).qual[0]);
				else
					r0 = QString("None");
				if((*ri).prob[1])
					r1 = QString("Q%1").arg((*ri).qual[1]);
				else
					r1 = QString("None");
				rpt += QString("<tr><td><img height=\"16\" src=\"qrc%1\"></td><td>%2</td><td>%3</td><td>%4</td></tr>")
					.arg(g_Au.CommodityBitmapName((*ri).cid))
					.arg(g_Au.CommodityName((*ri).cid))
					.arg(r0)
					.arg(r1);
			}
		}
		else if(ResourceZones() == 3)
		{
			rpt += "<tr><td></td><td></td><td colspan=\"3\"><b>Quality</b></td></tr>";
			rpt += "<tr><td colspan=\"2\"><b>Resource</b></td><td><b>Zone 1</b></td><td><b>Zone 2</b></td><td><b>Zone 3</b></td></tr>";
			for(QMap<QString,AuWorldRes_>::const_iterator ri = biolist.begin(); ri != biolist.end(); ri++)
			{
				QString r0, r1, r2;
				if((*ri).prob[0])
					r0 = QString("Q%1").arg((*ri).qual[0]);
				else
					r0 = QString("None");
				if((*ri).prob[1])
					r1 = QString("Q%1").arg((*ri).qual[1]);
				else
					r1 = QString("None");
				if((*ri).prob[2])
					r2 = QString("Q%1").arg((*ri).qual[2]);
				else
					r2 = QString("None");
				rpt += QString("<tr><td><img height=\"16\" src=\"qrc%1\"></td><td>%2</td><td>%3</td><td>%4</td><td>%5</td></tr>")
					.arg(g_Au.CommodityBitmapName((*ri).cid))
					.arg(g_Au.CommodityName((*ri).cid))
					.arg(r0)
					.arg(r1)
					.arg(r2);
			}
		}
		else
		{
			rpt += "<tr><td></td><td></td><td colspan=\"3\"><b>Quality</b></td></tr>";
			rpt += "<tr><td colspan=\"2\"><b>Resource</b></td><td><b>Zone 1</b></td><td><b>Zone 2</b></td><td><b>Zone 3</b></td><td><b>Zone 4</b></td></tr>";
			for(QMap<QString,AuWorldRes_>::const_iterator ri = biolist.begin(); ri != biolist.end(); ri++)
			{
				QString r0, r1, r2, r3;
				if((*ri).prob[0])
					r0 = QString("Q%1").arg((*ri).qual[0]);
				else
					r0 = QString("None");
				if((*ri).prob[1])
					r1 = QString("Q%1").arg((*ri).qual[1]);
				else
					r1 = QString("None");
				if((*ri).prob[2])
					r2 = QString("Q%1").arg((*ri).qual[2]);
				else
					r2 = QString("None");
				if((*ri).prob[3])
					r3 = QString("Q%1").arg((*ri).qual[3]);
				else
					r3 = QString("None");
				rpt += QString("<tr><td><img height=\"16\" src=\"qrc%1\"></td><td>%2</td><td>%3</td><td>%4</td><td>%5</td><td>%6</td></tr>")
					.arg(g_Au.CommodityBitmapName((*ri).cid))
					.arg(g_Au.CommodityName((*ri).cid))
					.arg(r0)
					.arg(r1)
					.arg(r2)
					.arg(r3);
			}
		}
	}

	rpt += "</html>";
	return rpt;
}

void DaWorldGlobe::SystemScanReportXML(QXmlStreamWriter& stream, int scanEx) const
{
	QString sOrbitZone;
	switch(OrbitZone())
	{
	case OZONE_Inferno:
		sOrbitZone = QObject::tr("Inferno Zone");
		break;
	case OZONE_Inner:
		sOrbitZone = QObject::tr("Inner Zone");
		break;
	case OZONE_Habitable:
		sOrbitZone = QObject::tr("Habitable Zone");
		break;
	case OZONE_Outer:
		sOrbitZone = QObject::tr("Outer Zone");
		break;
	case OZONE_Frigid:
		sOrbitZone = QObject::tr("Frigid Zone");
		break;
	case OZONE_Penumbral:
		sOrbitZone = QObject::tr("Penumbral Zone");
		break;
	case OZONE_DeepSpace:
		sOrbitZone = QObject::tr("Deep Space");
		break;
	}

	QString sLiquid;
	switch(HydrographicLiquid())
	{
	case HYDRO_Lava:
		sLiquid = QObject::tr("Lava");
		break;
	case HYDRO_Water:
		sLiquid = QObject::tr("Water");
		break;
	case HYDRO_None:
	case HYDRO_SupercooledLiquid:
		sLiquid = QObject::tr("Liquid");
		break;
	}

	QString sBodyType = BodyTypeName();

	double rdia = SeaLevelAltitude() * 2.;	// Diameter in feet.
	rdia /= FeetPerMeter();			// Convert to meters.
	rdia = round(rdia/100) * 100;	// Round to nearest 100 meters.
	QString sSize = QObject::tr("%L1m Diameter").arg(rdia);
	QString sGrav = QObject::tr("%1m/s%2 Sea Level Gravity")
		.arg(Gravity(SeaLevelAltitude())/FeetPerMeter(), 0,'f',2)
		.arg(AuGlobal::SquaredSymbol());

	QString sAtm;
	if(MSLAtmosphereDensity() > 0)
		sAtm = QObject::tr("%2, %1% Density")
			.arg(MSLAtmosphereDensity()*100)
			.arg(AtmoTypeName(AtmosphereType()));
	else
		sAtm = QObject::tr("No Atmosphere");

	QString sWater;
	if(Hydrographics() > 0)
		sWater = QObject::tr("%1% Surface %2").arg(Hydrographics()).arg(sLiquid);
	else
		sWater = QObject::tr("No Surface %1").arg(sLiquid);

	// Make a list of the natural resources the scanner can detect.
	QMap<QString, AuWorldRes_> atmlist;			// Atmosphere resources.
	QMap<QString, AuWorldRes_> biolist;			// Biosphere resources.
	QMap<QString, AuWorldRes_> geolist;			// Geosphere resources.
	QMap<QString, AuWorldRes_> hydlist;			// Geosphere resources.
	if(scanEx == 2)
	{
		// Must scan every resource zone.
		unordered_map<COMMODITYID, int, COMMODITYID_Hash> atmcount;	// Count of total between all zones. We will remove the zero ones at the end.
		unordered_map<COMMODITYID, int, COMMODITYID_Hash> biocount;	// Count of total between all zones. We will remove the zero ones at the end.
		unordered_map<COMMODITYID, int, COMMODITYID_Hash> geocount;	// Count of total between all zones. We will remove the zero ones at the end.
		unordered_map<COMMODITYID, int, COMMODITYID_Hash> hydcount;	// Count of total between all zones. We will remove the zero ones at the end.
		for(int rz=0; rz<ResourceZones(); rz++)
		{
			QString cname;
			AuZoneResource res;
			QueryNaturalResources(res, rz);

			if(rz == 0)
			{
				// These resources exist in only a single planet-wide zone.
				// There is no need to repeat the information in multiple zones.

				// Atmosphere
				COMMODITYID atmres[] =
				{
					CID_Air,
					CID_AntifluxParticles,
					CID_BorexinoPrecipitate,
					CID_Cryozine,
					CID_Hydrogen,
					CID_Ioplasma,
				};
				int atmrescount = sizeof(atmres)/sizeof(COMMODITYID);
				ReportZoneFetchResources(rz, res, atmres, atmrescount, atmcount, atmlist);

				// Hydrosphere
				COMMODITYID hydres[] =
				{
					CID_Hydrographics,
					CID_Magmex,
					CID_Myrathane,
					CID_Flomentum,
					CID_ThermoclineBrine,
					CID_MetallicHydrogen,
				};
				int hydrescount = sizeof(hydres)/sizeof(COMMODITYID);
				ReportZoneFetchResources(rz, res, hydres, hydrescount, hydcount, hydlist);
			}

			// Remaining resources can exist in multiple zones.
			// If they are in any zone, we need to report all the zones so the scanner shows which zone contains each Q.
			// To do this, we'll report all of them and keep count of the total probability.
			// At the end, we'll remove the ones that ended up with zero total probability.

			// Biosphere
			{
				COMMODITYID biores[] =
				{
					CID_Animal,
					CID_Beans,
					CID_Cheese,
					CID_Eggs,
					CID_Fertilizer,
					CID_Fiber,
					CID_Fish,
					CID_Fruit,
					CID_Grain,
					CID_Grapes,
					CID_Herbs,
					CID_Hops,
					CID_Milk,
					CID_Nuts,
					CID_Spices,
					CID_Vegetable,
					CID_Vegetation,
					CID_Wood,
				};
				int biorescount = sizeof(biores)/sizeof(COMMODITYID);
				ReportZoneBioResources(rz, res, biores, biorescount, biocount, biolist);
			}

			// Geosphere
			COMMODITYID geores[] =
			{
				CID_Bolite,
				CID_Coal,
				CID_CrudeOil,
				CID_Crystals,
				CID_Eludium,
				CID_Gems,
				CID_GoldOre,
				CID_Ice,
				CID_Lumenite,
				CID_Minerals,
				CID_NaturalGas,
				CID_Ore,
				CID_Phlogiston,
				CID_Polytaride,
				CID_Radioactives,
				CID_Stone,
				CID_Vulcanite,
				CID_Adamantite,
				CID_Viathol,
				CID_Xenocarbide,
				CID_Zerotrium,
				CID_Kryomethane,
				CID_Nebulex,
				CID_Neutronium,
				CID_TachyonPrecipitate,
			};
			int georescount = sizeof(geores)/sizeof(COMMODITYID);
			ReportZoneFetchResources(rz, res, geores, georescount, geocount, geolist);
		}

		// Remove the ones that ended up with zero total probability.
		for(unordered_map<COMMODITYID, int, COMMODITYID_Hash>::const_iterator bci = atmcount.begin(); bci != atmcount.end(); bci++)
			if(!(*bci).second)
				atmlist.remove(g_Au.CommodityName((*bci).first));
		for(unordered_map<COMMODITYID, int, COMMODITYID_Hash>::const_iterator bci = biocount.begin(); bci != biocount.end(); bci++)
			if(!(*bci).second)
				biolist.remove(g_Au.CommodityName((*bci).first));
		for(unordered_map<COMMODITYID, int, COMMODITYID_Hash>::const_iterator bci = geocount.begin(); bci != geocount.end(); bci++)
			if(!(*bci).second)
				geolist.remove(g_Au.CommodityName((*bci).first));
		for(unordered_map<COMMODITYID, int, COMMODITYID_Hash>::const_iterator bci = hydcount.begin(); bci != hydcount.end(); bci++)
			if(!(*bci).second)
				hydlist.remove(g_Au.CommodityName((*bci).first));
	}

	// Orbital position.
	QString sOrbiting;
	{
		double orbitAngle = PI/2 - Location().ArcTangent_2D();
		while(orbitAngle < 0)
			orbitAngle += PI*2;
		orbitAngle = round(orbitAngle*RAD2DEG);

		sOrbiting = QObject::tr("Orbiting %1 at %2 %3%4")
			.arg(Parent()->Name())
			.arg(AuSensorBlip::FormatBigNumber(Location().Length()))
			.arg(orbitAngle).arg(g_Au.DegreeSymbol());
	}

	// Put it all together.
	stream.writeStartElement("planet");
	stream.writeAttribute("planetId", Id().StringId());
	stream.writeAttribute("name", Name());
	stream.writeAttribute("bodyType", sBodyType);

	// Show page of general info about the planet.
	stream.writeAttribute("orbit", sOrbiting);
	stream.writeAttribute("zone", sOrbitZone);

	// Geosphere
	stream.writeStartElement("geosphere");
	stream.writeAttribute("diameter", sSize);
	stream.writeAttribute("gravity", sGrav);
	stream.writeAttribute("resourceZones", QString("%1").arg(ResourceZones()));
	if(!geolist.isEmpty())
	{
		if(ResourceZones() == 1)
		{
			for(QMap<QString,AuWorldRes_>::const_iterator ri = geolist.begin(); ri != geolist.end(); ri++)
			{
				stream.writeStartElement("resource");
				stream.writeAttribute("name", g_Au.CommodityName((*ri).cid));
				stream.writeAttribute("qualityZone1", QString("%1").arg((*ri).qual[0]));
				stream.writeAttribute("abundanceZone1", QString("%1").arg((*ri).prob[0]));
				stream.writeEndElement();
			}
		}
		else if(ResourceZones() == 2)
		{
			for(QMap<QString,AuWorldRes_>::const_iterator ri = geolist.begin(); ri != geolist.end(); ri++)
			{
				stream.writeStartElement("resource");
				stream.writeAttribute("name", g_Au.CommodityName((*ri).cid));
				stream.writeAttribute("qualityZone1", QString("%1").arg((*ri).qual[0]));
				stream.writeAttribute("abundanceZone1", QString("%1").arg((*ri).prob[0]));
				stream.writeAttribute("qualityZone2", QString("%1").arg((*ri).qual[1]));
				stream.writeAttribute("abundanceZone2", QString("%1").arg((*ri).prob[1]));
				stream.writeEndElement();
			}
		}
		else if(ResourceZones() == 3)
		{
			for(QMap<QString,AuWorldRes_>::const_iterator ri = geolist.begin(); ri != geolist.end(); ri++)
			{
				stream.writeStartElement("resource");
				stream.writeAttribute("name", g_Au.CommodityName((*ri).cid));
				stream.writeAttribute("qualityZone1", QString("%1").arg((*ri).qual[0]));
				stream.writeAttribute("abundanceZone1", QString("%1").arg((*ri).prob[0]));
				stream.writeAttribute("qualityZone2", QString("%1").arg((*ri).qual[1]));
				stream.writeAttribute("abundanceZone2", QString("%1").arg((*ri).prob[1]));
				stream.writeAttribute("qualityZone3", QString("%1").arg((*ri).qual[2]));
				stream.writeAttribute("abundanceZone3", QString("%1").arg((*ri).prob[2]));
				stream.writeEndElement();
			}
		}
		else
		{
			for(QMap<QString,AuWorldRes_>::const_iterator ri = geolist.begin(); ri != geolist.end(); ri++)
			{
				stream.writeStartElement("resource");
				stream.writeAttribute("name", g_Au.CommodityName((*ri).cid));
				stream.writeAttribute("qualityZone1", QString("%1").arg((*ri).qual[0]));
				stream.writeAttribute("abundanceZone1", QString("%1").arg((*ri).prob[0]));
				stream.writeAttribute("qualityZone2", QString("%1").arg((*ri).qual[1]));
				stream.writeAttribute("abundanceZone2", QString("%1").arg((*ri).prob[1]));
				stream.writeAttribute("qualityZone3", QString("%1").arg((*ri).qual[2]));
				stream.writeAttribute("abundanceZone3", QString("%1").arg((*ri).prob[2]));
				stream.writeAttribute("qualityZone4", QString("%1").arg((*ri).qual[3]));
				stream.writeAttribute("abundanceZone4", QString("%1").arg((*ri).prob[3]));
				stream.writeEndElement();
			}
		}
	}
	stream.writeEndElement();

	// Hydrosphere
	{
		stream.writeStartElement("hydrosphere");
		stream.writeAttribute("surfaceLiquid", sWater);
		if(!hydlist.isEmpty())
		{
			for(QMap<QString,AuWorldRes_>::const_iterator ri = hydlist.begin(); ri != hydlist.end(); ri++)
			{
				stream.writeStartElement("resource");
				stream.writeAttribute("name", g_Au.CommodityName((*ri).cid));
				stream.writeAttribute("qualityZone1", QString("%1").arg((*ri).qual[0]));
				stream.writeAttribute("abundanceZone1", QString("%1").arg((*ri).prob[0]));
				stream.writeEndElement();
			}
		}
		stream.writeEndElement();
	}

	// Atmosphere
	{
		stream.writeStartElement("atmosphere");
		stream.writeAttribute("composition", sAtm);
		if(!atmlist.isEmpty())
		{
			for(QMap<QString,AuWorldRes_>::const_iterator ri = atmlist.begin(); ri != atmlist.end(); ri++)
			{
				stream.writeStartElement("resource");
				stream.writeAttribute("name", g_Au.CommodityName((*ri).cid));
				stream.writeAttribute("qualityZone1", QString("%1").arg((*ri).qual[0]));
				stream.writeAttribute("abundanceZone1", QString("%1").arg((*ri).prob[0]));
				stream.writeEndElement();
			}
		}
		stream.writeEndElement();
	}

	// Biosphere
	if(!biolist.isEmpty())
	{
		stream.writeStartElement("biosphere");
		if(CanHaveFauna())
			stream.writeAttribute("fauna", "yes");
		else
			stream.writeAttribute("fauna", "no");
		if(CanHaveFlora())
			stream.writeAttribute("flora", "yes");
		else
			stream.writeAttribute("flora", "no");

		if(ResourceZones() == 1)
		{
			for(QMap<QString,AuWorldRes_>::const_iterator ri = biolist.begin(); ri != biolist.end(); ri++)
			{
				stream.writeStartElement("resource");
				stream.writeAttribute("name", g_Au.CommodityName((*ri).cid));
				stream.writeAttribute("qualityZone1", QString("%1").arg((*ri).qual[0]));
				stream.writeAttribute("abundanceZone1", QString("%1").arg((*ri).prob[0]));
				stream.writeEndElement();
			}
		}
		else if(ResourceZones() == 2)
		{
			for(QMap<QString,AuWorldRes_>::const_iterator ri = biolist.begin(); ri != biolist.end(); ri++)
			{
				stream.writeStartElement("resource");
				stream.writeAttribute("name", g_Au.CommodityName((*ri).cid));
				stream.writeAttribute("qualityZone1", QString("%1").arg((*ri).qual[0]));
				stream.writeAttribute("abundanceZone1", QString("%1").arg((*ri).prob[0]));
				stream.writeAttribute("qualityZone2", QString("%1").arg((*ri).qual[1]));
				stream.writeAttribute("abundanceZone2", QString("%1").arg((*ri).prob[1]));
				stream.writeEndElement();
			}
		}
		else if(ResourceZones() == 3)
		{
			for(QMap<QString,AuWorldRes_>::const_iterator ri = biolist.begin(); ri != biolist.end(); ri++)
			{
				stream.writeStartElement("resource");
				stream.writeAttribute("name", g_Au.CommodityName((*ri).cid));
				stream.writeAttribute("qualityZone1", QString("%1").arg((*ri).qual[0]));
				stream.writeAttribute("abundanceZone1", QString("%1").arg((*ri).prob[0]));
				stream.writeAttribute("qualityZone2", QString("%1").arg((*ri).qual[1]));
				stream.writeAttribute("abundanceZone2", QString("%1").arg((*ri).prob[1]));
				stream.writeAttribute("qualityZone3", QString("%1").arg((*ri).qual[2]));
				stream.writeAttribute("abundanceZone3", QString("%1").arg((*ri).prob[2]));
				stream.writeEndElement();
			}
		}
		else
		{
			for(QMap<QString,AuWorldRes_>::const_iterator ri = biolist.begin(); ri != biolist.end(); ri++)
			{
				stream.writeStartElement("resource");
				stream.writeAttribute("name", g_Au.CommodityName((*ri).cid));
				stream.writeAttribute("qualityZone1", QString("%1").arg((*ri).qual[0]));
				stream.writeAttribute("abundanceZone1", QString("%1").arg((*ri).prob[0]));
				stream.writeAttribute("qualityZone2", QString("%1").arg((*ri).qual[1]));
				stream.writeAttribute("abundanceZone2", QString("%1").arg((*ri).prob[1]));
				stream.writeAttribute("qualityZone3", QString("%1").arg((*ri).qual[2]));
				stream.writeAttribute("abundanceZone3", QString("%1").arg((*ri).prob[2]));
				stream.writeAttribute("qualityZone4", QString("%1").arg((*ri).qual[3]));
				stream.writeAttribute("abundanceZone4", QString("%1").arg((*ri).prob[3]));
				stream.writeEndElement();
			}
		}
		stream.writeEndElement();
	}

	stream.writeEndElement();
}

void DaWorldGlobe::FindClosestHarvesterTargetRecursive(COMMODITYID harvesterModule, const AuPoint& shipSysLoc, float gunRange,
		const DaAtom*& targetAtom, double& targetRange) const
{
	// Check moons.
	DaWorldSphere::FindClosestHarvesterTargetRecursive(harvesterModule, shipSysLoc, gunRange, targetAtom, targetRange);

	if(!CanBeHarvested(harvesterModule))
		return;

	// Perform range test.
	AuPoint targetVec = WeaponLockLocation(shipSysLoc, harvesterModule) - shipSysLoc;	// Vector to target from ship's location.
	double range = targetVec.Length();
	if(range > gunRange)
		return;

	if(targetAtom && range > targetRange)
		return;		// I am not closer than the current target.

	//DHH Check for obstructions between the gun and me?

	// I am the closest target.
	targetAtom = this;
	targetRange = range;
}

AuPoint DaWorldGlobe::WeaponLockLocation(const AuPoint& shipSysLoc, COMMODITYID harvesterModule) const
{
	// Scale vector to the weapon lock location.
	AuPoint vecToWeapon = shipSysLoc - EnvLocation();		// Vec to ship from planet, relative to the system.
	if(harvesterModule == CID_AtmosphereCondenserBayModule ||
			harvesterModule == CID_ParticleCollectorBayModule)
		vecToWeapon.Unit(AtmosphereRadius());					// Vec scaled to planet atmosphere.
	else if(harvesterModule == CID_SiphonBayModule)
		vecToWeapon.Unit(SeaLevelRadius());								// Vec scaled to sea surface.
	else
	{
		// Planet must calculate closest point on terrain from ship.
		AuPoint shipLoc = EnvTransform().UnProject(shipSysLoc);				// Ship loc rel to planet.
		AuGlobeLL ll;
		LLOfLoc(ll, shipLoc);
		vecToWeapon.Unit(SeaLevelRadius() + SurfaceAltitudeMSL(ll));
	}
	return EnvLocation() + vecToWeapon;						// System relative target location.
}

int DaWorldGlobe::PopulationMax() const
{
	return m_Radius100km * 10;	// 200 to 1280
}

// Returns glow added to all flora on this world. (0..1)
int DaWorldGlobe::FloraGlow() const
{
	m_ResourcesLock.lockForRead();
	if(!m_Resources)
	{
		m_ResourcesLock.unlock();
		AuZoneResource res;
		QueryNaturalResources(res, 0);
		m_ResourcesLock.lockForRead();
	}

	// Radioactives must be at least 1/2 as abundant as stone or lumenite must be present, in every resource zone.
	int totalStr = 0;
	for(int rz=0; rz<ResourceZones(); rz++)
	{
		// Glow strength in this zone due to radioactives.
		int radStr = m_Resources[rz].m_Radioactives - m_Resources[rz].m_Stone/2;
		if(radStr < 0)
			radStr = 0;
		radStr = (radStr + 9)/10;

		// Glow strength in this zone due to lumenite.
		int lumStr = (m_Resources[rz].m_Lumenite + 3)/5;

		if(radStr == 0 && lumStr == 0)
		{
			// Nothing glows in this zone.
			m_ResourcesLock.unlock();
			return 0;
		}

		totalStr += (radStr + lumStr);
	}
	m_ResourcesLock.unlock();

	// This world has a flora glow.
	int glowStrength = totalStr / ResourceZones();
	if(glowStrength <= 0)
		return 1;						// We know there's a glow. Return a minimal glow intensity.
	else if(glowStrength >= 6)
		return 6;						// Max glow of 6 plus max flora glow of 4 = 10. That get's divided by 10 to become 1.f.
	return glowStrength;
}

bool DaWorldGlobe::IsHengeTeleportLocation(const AuPoint& loc, AuId& fromSysId, quint8& fromSun, quint8& fromArc,
		quint8& shadowPanels, AuId& destSysId, quint8& destSun, quint8& destArc) const
{
	// Base class looks for the active henge teleporter and gives us back the 'dest' values and the 'shadowPanels'.
	if(!DaWorldSphere::IsHengeTeleportLocation(loc, fromSysId, fromSun, fromArc, shadowPanels, destSysId, destSun, destArc))
		return false;

	// Provide my from information since there's an active henge teleporter there.
	const DaStar* star = FindParentStarInEnv();
	if(!star)
		return false;	// wut?
	const DaSolarSystem* system = star->FindParentSolarSystem();
	if(!system)
		return false;	// wut?

	fromSysId = system->Id();
	int sn = star->StarNumber();
	if(sn <= 0)
		fromSun = 0;	// My sun is the primary.
	else
		fromSun = sn;	// My sun is secondary or tertiary.
	fromArc = 0;

	return true;
}

void DaWorldGlobe::SystemScanResources(QMultiMap<quint8, COMMODITYID>& atmRes, QMultiMap<quint8, COMMODITYID>& hydRes,
		QMultiMap<quint8, COMMODITYID>& geoRes, QMultiMap<quint8, COMMODITYID>& bioRes) const
{
	// Make a list of the natural resources the scanner can detect.
	for(int rz=0; rz<ResourceZones(); rz++)
	{
		AuZoneResource res;
		QueryNaturalResources(res, rz);

		if(rz == 0)
		{
			// These resources exist in only a single planet-wide zone.
			// There is no need to repeat the information in multiple zones.

			// Atmosphere
			COMMODITYID atmres[] =
			{
				CID_Air,
				CID_AntifluxParticles,
				CID_BorexinoPrecipitate,
				CID_Cryozine,
				CID_Hydrogen,
				CID_Ioplasma,
			};
			int atmrescount = sizeof(atmres)/sizeof(COMMODITYID);
			ReportZoneFetchResources(res, atmres, atmrescount, atmRes);

			// Hydrosphere
			COMMODITYID hydres[] =
			{
				CID_Hydrographics,
				CID_Magmex,
				CID_Myrathane,
				CID_Flomentum,
				CID_ThermoclineBrine,
				CID_MetallicHydrogen,
			};
			int hydrescount = sizeof(hydres)/sizeof(COMMODITYID);
			ReportZoneFetchResources(res, hydres, hydrescount, hydRes);
		}

		// Remaining resources can exist in multiple zones.
		// If they are in any zone, we need to report all the zones so the scanner shows which zone contains each Q.
		// To do this, we'll report all of them and keep count of the total probability.
		// At the end, we'll remove the ones that ended up with zero total probability.

		// Biosphere
		{
			COMMODITYID biores[] =
			{
				CID_Animal,
				CID_Beans,
				CID_Cheese,
				CID_Eggs,
				CID_Fertilizer,
				CID_Fiber,
				CID_Fish,
				CID_Fruit,
				CID_Grain,
				CID_Grapes,
				CID_Herbs,
				CID_Hops,
				CID_Milk,
				CID_Nuts,
				CID_Spices,
				CID_Vegetable,
				CID_Vegetation,
				CID_Wood,
			};
			int biorescount = sizeof(biores)/sizeof(COMMODITYID);
			ReportZoneBioResources(res, biores, biorescount, bioRes);
		}

		// Geosphere
		COMMODITYID geores[] =
		{
			CID_Bolite,
			CID_Coal,
			CID_CrudeOil,
			CID_Crystals,
			CID_Eludium,
			CID_Gems,
			CID_GoldOre,
			CID_Ice,
			CID_Lumenite,
			CID_Minerals,
			CID_NaturalGas,
			CID_Ore,
			CID_Phlogiston,
			CID_Polytaride,
			CID_Radioactives,
			CID_Stone,
			CID_Vulcanite,
			CID_Adamantite,
			CID_Viathol,
			CID_Xenocarbide,
			CID_Zerotrium,
			CID_Kryomethane,
			CID_Nebulex,
			CID_Neutronium,
			CID_TachyonPrecipitate,
		};
		int georescount = sizeof(geores)/sizeof(COMMODITYID);
		ReportZoneFetchResources(res, geores, georescount, geoRes);
	}
}

quint8 DaWorldGlobe::NaturalResourceQuality(COMMODITYID cid, int resourceZone) const
{
	quint8 q = 0;
	m_ResourcesLock.lockForRead();
	if(m_Resources)
		q = m_Resources[resourceZone].Quality(cid);
	m_ResourcesLock.unlock();
	if(q)
		return q;

	AuZoneResource res;
	QueryNaturalResources(res, resourceZone);
	return res.Quality(cid);
}

int DaWorldGlobe::GenMoonCount(const AuDice& Cdice) const
{
	AuDice dice(Cdice);
	int moons = dice.Roll(2, 3, m_Radius100km/100 - 3);	// Planets have 0-4 moons.
	if(moons < 0)
		return 0;
	return moons;
}

void DaWorldGlobe::BuildingChanged(const AuMatrix4x4& bldM, double radius, AuGLModelMaker& mm)
{
	DaWorldLL::BuildingChanged(bldM, radius, mm);
	//qDebug() << "DaWorldGlobe::BuildingChanged" << Id() << Name() << "iid" << bld->IndustryId()
		//<< "at" << bld->DevLL() << "radius" << bld->BuildRadius();
	// Delete the surface map. It will be recreated when requested.
	if(m_Surface && m_Surface != (QImage*)-1)
	{
		delete m_Surface;
		m_Surface = 0;
	}

	InvalidateNearGlobeTexture();

	// Calculate some useful information about the building.
	AuPoint bldLoc = bldM.Translation();
	AuPoint vx = bldM.ProjectVector(AuPoint(1,0));
	AuPoint vy = bldM.ProjectVector(AuPoint(0,1));
	AuGlobeLL bldLL;
	LLOfLoc(bldLL, bldLoc);

	// Invalidate the high tessellation surface triangles that are affected by the building.
	unordered_map<int, AuGLTriVAO, AuTriHash>::iterator tvi = m_AtGlobe.m_TriVAOs.begin();
	while(tvi != m_AtGlobe.m_TriVAOs.end())
	{
		// Locate the corresponding low tessellation globe surface triangle, for overall triangle coordinates.
		const AuGlobeTerrainTriCen& tri = m_AtGlobe.m_TerrainTris[(*tvi).first];

		// Test the building center to see if it intersects the low tessellation globe surface triangle.
		bool bldInTri = false;
		if(bldLL.InTriangleClockwise(tri.m_LL0, tri.m_LL1, tri.m_LL2, LL_Globe))
			bldInTri = true;			// Building center is in the globe surface triangle.
		else
		{
			// The center of the building is not in the globe surface triangle.
			// Do more work to check the radius of the building, plus the blend margin.
			int radits = (radius / (20*FeetPerMeter())) + 1;	// Number of 20m radii increments to test.
			double radinc = radius / radits;				// Radius per increment.
			for(int rad=1; rad<=radits; rad++)
			{
				double radtest = radinc * rad;				// Calculate radius at rad increment.
				AuPoint bldX = vx * radtest;
				AuPoint bldY = vy * radtest;
				double C = radtest*2 * PI;					// Circumference. C = PI * D
				int tests = (int)(C / (20*FeetPerMeter()));	// Increments to test around the radius, at 20m intervals.
				if(tests < 4)
					tests = 4;
				for(int test=0; test<tests; test++)
				{
					float ang = test * (PIf*2) / tests;
					float ca = cosf(ang);
					float sa = sinf(ang);

					AuPoint testLoc = bldLoc + bldX*ca + bldY*sa;
					AuGlobeLL testLL;
					if(LLOfLoc(testLL, testLoc) && testLL.InTriangleClockwise(tri.m_LL0, tri.m_LL1, tri.m_LL2, LL_Globe))
					{
						bldInTri = true;
						break;
					}
				}
				if(bldInTri)
					break;
			}
		}

		if(bldInTri)
		{
			// The building intersects the globe surface triangle.
			// Invalidate the high tessellation model of the surface triangle.
			// This does not delete it so it can still be used until the nu one is requested and becomes ready.
			m_AtGlobe.InvalidateGlobeTriVAO(Id(), (*tvi).first, mm);
		}

		tvi++;
	}

	// Trigger regen of rocks and plants.
	m_FloraViewer = AuPoint(0,0);
	m_FloraGen++;
	m_RockViewer = AuPoint(0,0);
	InvalidateTerrainInfoSprites();
}

void DaWorldGlobe::GeologicalFeatureChanged(const AuGeologicalFeature* feat, AuGLModelMaker& mm)
{
	// Delete the surface map. It will be recreated when requested.
	if(m_Surface && m_Surface != (QImage*)-1)
	{
		delete m_Surface;
		m_Surface = 0;
	}

	InvalidateNearGlobeTexture();

	double roadRadius = feat->Radius();

	// Calculate road end locations.
	AuPoint roadStart = LocOfLL(feat->LL2(), feat->LL2MSL());
	AuPoint roadEnd = LocOfLL(feat->LL(), feat->LLMSL());

	// Calculate center of road segment.
	AuPoint roadLoc = (roadStart + roadEnd)/2;
	AuGlobeLL roadLL;
	LLOfLoc(roadLL, roadLoc);

	// We will search the radius of half the road length plus the terrain transition zone.
	double roadHalfLen = roadLoc.Distance(roadStart);
	double searchRadius = roadHalfLen + roadRadius + (FeetPerMeter()*10);		// Road sections are rounded at the ends.

	// Calculate some useful information about the road location.
	AuPoint vup = -GravityDir(roadLoc);
	AuPoint vx;
	vup.ArbitraryAxis(vx);										// Sets vx to a unit vector.
	AuPoint vy = vup.Cross(vx);
	vy.Unit();

	// Invalidate the high tessellation surface triangles that are affected by the road.
	// As they get invalidated, they get removed from the TriVAOs list. That saves us from checking them over again once they
	// have been invalidated.
	unordered_map<int, AuGLTriVAO, AuTriHash>::iterator tvi = m_AtGlobe.m_TriVAOs.begin();
	while(tvi != m_AtGlobe.m_TriVAOs.end())
	{
		// Locate the corresponding low tessellation globe surface triangle, for overall triangle coordinates.
		const AuGlobeTerrainTriCen& tri = m_AtGlobe.m_TerrainTris[(*tvi).first];

		// Test the road center to see if it intersects the low tessellation globe surface triangle.
		bool roadInTri = false;
		if(roadLL.InTriangleClockwise(tri.m_LL0, tri.m_LL1, tri.m_LL2, LL_Globe))
			roadInTri = true;			// Road center is in the globe surface triangle.
		else
		{
			// The center of the road is not in the globe surface triangle.
			// Do more work to check the searchRadius of the road.
			for(int test=0; test<4; test++)
			{
				// We can call cosf and sinf less if we make heavy use of their valuable results to calculate four perpendicular
				// vectors in each loop iteration, instead of calculating our way all the way around the circle. This is why the
				// angle is only calculated from 0 to 90 degrees.
				float ang = test * (PIf/2) / 4;					// Calculate angle in the range of 0 to 90.
				// Loop will test at searchRadius and and 1/2 searchRadius.
				for(int rad=1; rad<=2; rad++)
				{
					double srad = searchRadius * rad / 2;
					double rx = srad * cosf(ang);
					double ry = srad * sinf(ang);

					// Calculate a vector in the plane of the circle.
					{
						AuPoint testVec = vx*rx + vy*ry;

						// Test positive side of circle.
						AuPoint testLoc0 = roadLoc + testVec;
						AuGlobeLL testLL0;
						LLOfLoc(testLL0, testLoc0);
						if(testLL0.InTriangleClockwise(tri.m_LL0, tri.m_LL1, tri.m_LL2, LL_Globe))
						{
							roadInTri = true;
							break;
						}

						// Test negative side of circle.
						AuPoint testLoc1 = roadLoc - testVec;
						AuGlobeLL testLL1;
						LLOfLoc(testLL1, testLoc1);
						if(testLL1.InTriangleClockwise(tri.m_LL0, tri.m_LL1, tri.m_LL2, LL_Globe))
						{
							roadInTri = true;
							break;
						}
					}

					{
						AuPoint testVec = vx*ry - vy*rx;

						// Test positive side of circle.
						AuPoint testLoc0 = roadLoc + testVec;
						AuGlobeLL testLL0;
						LLOfLoc(testLL0, testLoc0);
						if(testLL0.InTriangleClockwise(tri.m_LL0, tri.m_LL1, tri.m_LL2, LL_Globe))
						{
							roadInTri = true;
							break;
						}

						// Test negative side of circle.
						AuPoint testLoc1 = roadLoc - testVec;
						AuGlobeLL testLL1;
						LLOfLoc(testLL1, testLoc1);
						if(testLL1.InTriangleClockwise(tri.m_LL0, tri.m_LL1, tri.m_LL2, LL_Globe))
						{
							roadInTri = true;
							break;
						}
					}
				}
			}
		}

		if(roadInTri)
		{
			// The road intersects the globe surface triangle.
			// Invalidate the high tessellation model of the surface triangle.
			// This does not delete it so it can still be used until the nu one is requested and becomes ready.
			m_AtGlobe.InvalidateGlobeTriVAO(Id(), (*tvi).first, mm);
		}

		tvi++;
	}

	// Trigger regen of rocks and plants.
	m_FloraViewer = AuPoint(0,0);
	m_FloraGen++;
	m_RockViewer = AuPoint(0,0);
	InvalidateTerrainInfoSprites();
}

// Create the nearby model surface. Called by the model maker thread.
void DaWorldGlobe::CreateNearGlobeSurfaceTriangles(QList<AuGlobeTriTexNShineSnow>& tris) const
{
	//qDebug() << "DaWorldGlobe::CreateNearGlobeSurfaceTriangles" << Id() << Name() << "started...";
	// Tessellate surface for far model. This tessellation does not include any altitude information, though it does return the
	// altitude minimum and maximums MSL so each vertex only gets that calculation once. The min and max are used when creating
	// the terrain lookup table for the shader.
	AuGlobeLLTriList terrainTris;
	float maxAltMSL, minAltMSL;
	CreateSurfaceTriangles(terrainTris, SeaLevelEquatorDivisions()*7/2, maxAltMSL, minAltMSL);

	// Create the triangles that make up the model. These will have vertices at the appropriate altitude and texture coordinates
	// that accomodate the surface map.
	QMap<AuGlobeLL, AuGlobeTerrainAltInfo> terAltInfo;	// Info that gets cached along the way.
	tris.clear();
	for(AuGlobeLLTriList::const_iterator ti = terrainTris.cbegin(); ti != terrainTris.cend(); ti++)
		CreateNearGlobeSurfaceTriangle(tris, (*ti).m_LL0, (*ti).m_LL1, (*ti).m_LL2, terAltInfo);
	//qDebug() << "DaWorldGlobe::CreateNearGlobeSurfaceTriangles" << Id() << Name() << "tris" << tris.count();
}

void DaWorldGlobe::CreateNearGlobeSurfaceTriangle(QList<AuGlobeTriTexNShineSnow>& tris, const AuGlobeLL& ll0, const AuGlobeLL& ll1,
		const AuGlobeLL& ll2, QMap<AuGlobeLL, AuGlobeTerrainAltInfo>& terAltInfo) const
{
	// Wrap texture properly at the seam.
	float ll0long = ll0.Longitude();
	if(FuzzyEquals((float)ll0.Longitude(), -PIf) && (ll1.Longitude() > 0 || ll2.Longitude() > 0))
		ll0long = PIf;
	float ll1long = ll1.Longitude();
	if(FuzzyEquals((float)ll1.Longitude(), -PIf) && (ll0.Longitude() > 0 || ll2.Longitude() > 0))
		ll1long = PIf;
	float ll2long = ll2.Longitude();
	if(FuzzyEquals((float)ll2.Longitude(), -PIf) && (ll0.Longitude() > 0 || ll1.Longitude() > 0))
		ll2long = PIf;

	QMap<AuGlobeLL, AuGlobeTerrainAltInfo>::iterator ti0 = terAltInfo.find(ll0);
	if(ti0 == terAltInfo.end())
	{
		AuGlobeTerrainAltInfo t;
		t.m_TerAltMSL = TerrainAltitudeMSL(ll0);
		t.m_TerCoord = GetNearGlobeSurfaceLocation(ll0, t.m_TerAltMSL, t.m_TerNormal);
		t.m_Shine = (!m_byWater || t.m_TerAltMSL > 0) ? 0 : s_seaHardness;
		t.m_Snow = SnowCoverage(t.m_TerAltMSL, ll0.Latitude(), 0);
		t.m_TerTex.setX(ll0long/(PIf*2) + .5f);
		t.m_TerTex.setY(ll0.Latitude()/PIf + .5f);
		ti0 = terAltInfo.insert(ll0, t);
	}
	else
	{
		(*ti0).m_TerTex.setX(ll0long/(PIf*2) + .5f);
	}

	QMap<AuGlobeLL, AuGlobeTerrainAltInfo>::iterator ti1 = terAltInfo.find(ll1);
	if(ti1 == terAltInfo.end())
	{
		AuGlobeTerrainAltInfo t;
		t.m_TerAltMSL = TerrainAltitudeMSL(ll1);
		t.m_TerCoord = GetNearGlobeSurfaceLocation(ll1, t.m_TerAltMSL, t.m_TerNormal);
		t.m_Shine = (!m_byWater || t.m_TerAltMSL > 0) ? 0 : s_seaHardness;
		t.m_Snow = SnowCoverage(t.m_TerAltMSL, ll1.Latitude(), 0);
		t.m_TerTex.setX(ll1long/(PIf*2) + .5f);
		t.m_TerTex.setY(ll1.Latitude()/PIf + .5f);
		ti1 = terAltInfo.insert(ll1, t);
	}
	else
	{
		(*ti1).m_TerTex.setX(ll1long/(PIf*2) + .5f);
	}

	QMap<AuGlobeLL, AuGlobeTerrainAltInfo>::iterator ti2 = terAltInfo.find(ll2);
	if(ti2 == terAltInfo.end())
	{
		AuGlobeTerrainAltInfo t;
		t.m_TerAltMSL = TerrainAltitudeMSL(ll2);
		t.m_TerCoord = GetNearGlobeSurfaceLocation(ll2, t.m_TerAltMSL, t.m_TerNormal);
		t.m_Shine = (!m_byWater || t.m_TerAltMSL > 0) ? 0 : s_seaHardness;
		t.m_Snow = SnowCoverage(t.m_TerAltMSL, ll2.Latitude(), 0);
		t.m_TerTex.setX(ll2long/(PIf*2) + .5f);
		t.m_TerTex.setY(ll2.Latitude()/PIf + .5f);
		ti2 = terAltInfo.insert(ll2, t);
	}
	else
	{
		(*ti2).m_TerTex.setX(ll2long/(PIf*2) + .5f);
	}

	// Construct a globe triangle.
	AuGlobeTriTexNShineSnow tri;
	tri.m_Vert0 = AuGlobeVertTexNShineSnow((*ti0).m_TerCoord, (*ti0).m_TerTex, (*ti0).m_TerNormal, (*ti0).m_Shine, (*ti0).m_Snow);
	tri.m_Vert1 = AuGlobeVertTexNShineSnow((*ti1).m_TerCoord, (*ti1).m_TerTex, (*ti1).m_TerNormal, (*ti1).m_Shine, (*ti1).m_Snow);
	tri.m_Vert2 = AuGlobeVertTexNShineSnow((*ti2).m_TerCoord, (*ti2).m_TerTex, (*ti2).m_TerNormal, (*ti2).m_Shine, (*ti2).m_Snow);

	// Append the globe triangle to the list.
	tris.append(tri);
}

void DaWorldGlobe::CreateRocks(QMap<AuResKey, AuGlobeRock>& rocks, const AuPoint& groundLoc, const AuPoint& vx,
		const AuPoint& vy, quint32 worldGenSeed, float range, bool visibleOnly) const
{
	const double radius = GlobeRadius();
	int eqDivs = (int)(radius*2*PI);							// Circumference of globe in whole feet.
	eqDivs /= 20;												// 20' spacing for rocks at highest density.

	const float rangeOct = range * 1.414f;

	AuGlobeRock rock;
	rock.m_FadeAlpha = 0.f;
	QMap<AuGlobeLL, bool> alreadyChecked;
	unsigned int randF = worldGenSeed % 12;						// Select the random number algorithm for noise.
	for(int ix=-range; ix<range; ix+=10)
	{
		AuPoint vxv = vx*ix;
		for(int iy=-range; iy<range; iy+=10)
		{
			if(abs(ix) + abs(iy) > rangeOct)
				continue;				// Octagon shaped area is close enough to a circle without the math.

			// Calculate ground location in a way that is consistent for everyone, regardless of where they are standing.
			// This also prevents bunching at the poles that results from using longitude latitude incremented grids.
			AuPoint rockLoc = groundLoc + vxv + vy*iy;
			AuGlobeLL rockLL;
			LLOfLoc(rockLL, rockLoc);
			rockLL = RoundedGlobeLoc(rockLL, eqDivs);	// As if tessellated to 20' increments at equator.
			if(alreadyChecked.contains(rockLL))
				continue;
			alreadyChecked.insert(rockLL, true);

			// Check to see if there is a rock at that grid location.
			rock.m_CID = SpotRockAt(rockLL, worldGenSeed);
			if(rock.m_CID == CID_Invalid)
				continue;

			// Calculate location at ground level. This also determines if the location falls within a development site that hides
			// certain resources.
			bool hideRocks, hideShrubs, hideTrees;
			int hideGrass;
			WORLDTEX_TYPE pavementType;
			COMMODITYID farmShrub, orchardTree;
			double farmShrubMSL, orchardTreeMSL;
			rockLoc = rockLL.GlobeLocation(radius + TerrainAltitudeMSLPave(rockLL, hideRocks, hideGrass, hideShrubs, hideTrees,
						pavementType, farmShrub, farmShrubMSL, orchardTree, orchardTreeMSL));
			if(hideRocks && visibleOnly)
				continue;

			// Generate random noise factors for rotation and scale. Range is -1 to 1
			float intNx = AuNoiseF::IntegerNoise(randF, ceilf(rockLL.Longitude()*10000), ceilf(rockLL.Latitude()*10000));
			float intNy = AuNoiseF::IntegerNoise(randF, ceilf(rockLL.Longitude()*10000+1000), ceilf(rockLL.Latitude()*10000+1000));
			float intNz = AuNoiseF::IntegerNoise(randF, ceilf(rockLL.Longitude()*10000+2000), ceilf(rockLL.Latitude()*10000+2000));
			float intNs = AuNoiseF::IntegerNoise(randF, ceilf(rockLL.Longitude()*10000+3000), ceilf(rockLL.Latitude()*10000+3000));
			float intNt = AuNoiseF::IntegerNoise(randF, ceilf(rockLL.Longitude()*10000+4000), ceilf(rockLL.Latitude()*10000+4000));
			float intNu = AuNoiseF::IntegerNoise(randF, ceilf(rockLL.Longitude()*10000+5000), ceilf(rockLL.Latitude()*10000+5000));

			// Some rocks glow.
			switch(rock.m_CID)
			{
			default:
				rock.m_GlowR = 0;
				rock.m_GlowG = 0;
				rock.m_GlowB = 0;
				break;
			case CID_Lumenite:
				rock.m_GlowR = .7f;
				rock.m_GlowG = .7f;
				rock.m_GlowB = 1;
				break;
			case CID_Phlogiston:
				rock.m_GlowR = .96f;
				rock.m_GlowG = .34f;
				rock.m_GlowB = 1;
				break;
			case CID_Radioactives:
				rock.m_GlowR = .05f;
				rock.m_GlowG = .3f;
				rock.m_GlowB = .05f;
				break;
			case CID_Adamantite:
				rock.m_GlowR = .5f;
				rock.m_GlowG = .05f;
				rock.m_GlowB = .05f;
				break;
			}

			// Determine city ambient light that falls on this thing.
			float cityAmbient = CityAmbientLight(rockLL.ToLLF(), pavementType);
			const QColor& c = AuGLLight::ColorSodiumVapor();
			rock.m_CityR = cityAmbient * c.redF() * (float)AuGLLight::AmbientLitCity();
			rock.m_CityG = cityAmbient * c.greenF() * (float)AuGLLight::AmbientLitCity();
			rock.m_CityB = cityAmbient * c.blueF() * (float)AuGLLight::AmbientLitCity();

			// Some rocks have scaling factors.
			float scaleX, scaleY, scaleZ;
			switch(rock.m_CID)
			{
			default:
				// 'Standard' rocks.
				scaleX = intNs * 8.f/2.f;
				if(scaleX < .5f)
					scaleX = .5f;
				scaleY = intNt * 8.f/2.f;
				if(scaleY < .5f)
					scaleY = .5f;
				scaleZ = intNu * 8.f/2.f;
				if(scaleZ < .5f)
					scaleZ = .5f;
				break;
			case CID_Crystals:
				// Crystals are symmetrically scaled.
				scaleX = fabs(intNs) * 8.f/3.f;
				if(scaleX < .3f)
					scaleX = .3f;
				scaleY = scaleX;
				scaleZ = scaleX;
				break;
			case CID_Eludium:
				// Eludium is symmetrically scaled shards.
				scaleX = fabs(intNs) * 8.f/3.f;
				if(scaleX < .3f)
					scaleX = .3f;
				scaleY = scaleX/8.f;
				scaleZ = scaleY;
				break;
			case CID_Gems:
				// Gems are symmetrically scaled very small.
				scaleX = fabs(intNs) * 8.f/20.f;
				if(scaleX < .05f)
					scaleX = .05f;
				scaleY = scaleX;
				scaleZ = scaleX;
				break;
			case CID_Lumenite:
				// Lumenite is larger than radioactives and smaller than standard rocks.
				scaleX = intNs * 8.f/3.f;
				if(scaleX < .3f)
					scaleX = .3f;
				scaleY = intNt * 8.f/3.f;
				if(scaleY < .3f)
					scaleY = .3f;
				scaleZ = intNu * 8.f/3.f;
				if(scaleZ < .3f)
					scaleZ = .3f;
				break;
			case CID_Radioactives:
				// Radioactives are smaller than standard rocks.
				scaleX = fabs(intNs) * 8.f/4.f;
				if(scaleX < .25f)
					scaleX = .25f;
				scaleY = fabs(intNt) * 8.f/4.f;
				if(scaleY < .25f)
					scaleY = .25f;
				scaleZ = fabs(intNu) * 8.f/4.f;
				if(scaleZ < .25f)
					scaleZ = .25f;
				break;
			}

			float rotX = intNx * PIf;
			float rotY = intNy * PIf;
			float rotZ = intNz * PIf;
			rock.SetPosition(rockLoc, rotX, rotY, rotZ, scaleX, scaleY, scaleZ);
			rock.m_VAOIndex = DpRock::TextureTileIndex((COMMODITYID)rock.m_CID);

			rocks.insert(AuResKey(rock.m_VAOIndex, 0, rockLL, AuFloraDNA::Temperate, 0), rock);
		}
	}
	//qDebug() << "DaWorldGlobe::CreateShrubs" << shrubs.count();
}

// Create all the data for the low tessellation 'at' globe VAOs that can be created in a background thread.
void DaWorldGlobe::CreateAtGlobeSurfaceTriangles(QList<AuGlobeTriAltVegN>& tris, float& maxAltMSL, float& minAltMSL) const
{
	//qDebug() << "DaWorldGlobe::CreateAtGlobeSurfaceTriangles" << Id() << Name() << "started";

	// Tessellate surface of globe for at-globe model. This tessellation only stores longitudes and latitudes. Terrain altitudes
	// are returned for efficiency but they are not stored in the terrainTris data.
	AuGlobeLLTriList terrainTris;
	CreateSurfaceTriangles(terrainTris, SeaLevelEquatorDivisions()*2, maxAltMSL, minAltMSL);
	//qDebug() << "DaWorldGlobe::CreateAtGlobeSurfaceTriangles" << Id() << Name() << "terrainTris" << terrainTris.count();

	// Create the triangles that make up the model.
	QMap<AuGlobeLL, AuGlobeTerrainAltInfo> terAltInfo;	// Info that gets cached along the way.
	AuGlobeTriAltVegN tri;
	tris.clear();
	for(AuGlobeLLTriList::const_iterator ti = terrainTris.cbegin(); ti != terrainTris.cend(); ti++)
	{
		CreateAtGlobeSurfaceTriangle(tri, (*ti).m_LL0, (*ti).m_LL1, (*ti).m_LL2, terAltInfo);
		tris.append(tri);
	}
	//qDebug() << "DaWorldGlobe::CreateAtGlobeSurfaceTriangles" << Id() << Name() << "done" << tris.count() << "triangles";
}

void DaWorldGlobe::CreateRocks(QMap<AuResKey, AuGlobeRock>& rocks, const AuPoint& groundLoc, quint32 worldGenSeed,
		float range, bool visibleOnly) const
{
	//qDebug() << "DaWorldGlobe::CreateRocks" << Id() << Name();
	AuPoint vup = -GravityDir(groundLoc);

	AuPoint vx;
	vup.ArbitraryAxis(vx);

	AuPoint vy = vup.Cross(vx);
	vy.Unit();

	CreateRocks(rocks, groundLoc, vx, vy, worldGenSeed, range, visibleOnly);
	//qDebug() << "DaWorldGlobe::CreateRocks" << Id() << Name() << "done";
}

void DaWorldGlobe::CreateFlora(QMap<AuResKey, AuGlobeFlora>& grass, QMap<AuResKey, AuGlobeFlora>& shrubs,
		QMap<AuResKey, AuGlobeTree>& trees, QMap<AuResKey, AuGlobeFlora>& aquaticgrass, QMap<AuResKey, AuGlobeFlora>& aquaticshrubs,
		const AuPoint& groundLoc, quint32 worldGenSeed, int floraGlow) const
{
	AuPoint vup = -GravityDir(groundLoc);

	AuPoint vx;
	vup.ArbitraryAxis(vx);

	AuPoint vy = vup.Cross(vx);
	vy.Unit();

	CreateGrass(grass, aquaticgrass, groundLoc, vx, vy, worldGenSeed, floraGlow);
	CreateShrubs(shrubs, aquaticshrubs, groundLoc, vx, vy, worldGenSeed, floraGlow);
	CreateTrees(trees, groundLoc, vx, vy, worldGenSeed, floraGlow);
}

void DaWorldGlobe::CreateAtGlobeSurfaceTriangle(AuGlobeTriAltVegN& tri, const AuGlobeLL& ll0, const AuGlobeLL& ll1,
		const AuGlobeLL& ll2, QMap<AuGlobeLL, AuGlobeTerrainAltInfo>& terAltInfo) const
{
	int texreps = SeaLevelEquatorDivisions() * TERRAIN_TEXTURE_REPS;

	// Wrap texture properly at the seam.
	float ll0long = ll0.Longitude();
	if(FuzzyEquals((float)ll0.Longitude(), -PIf) && (ll1.Longitude() > 0 || ll2.Longitude() > 0))
		ll0long = PIf;
	float ll1long = ll1.Longitude();
	if(FuzzyEquals((float)ll1.Longitude(), -PIf) && (ll0.Longitude() > 0 || ll2.Longitude() > 0))
		ll1long = PIf;
	float ll2long = ll2.Longitude();
	if(FuzzyEquals((float)ll2.Longitude(), -PIf) && (ll0.Longitude() > 0 || ll1.Longitude() > 0))
		ll2long = PIf;

	QMap<AuGlobeLL, AuGlobeTerrainAltInfo>::iterator ti0 = terAltInfo.find(ll0);
	if(ti0 == terAltInfo.end())
	{
		AuGlobeTerrainAltInfo t;
		t.m_TerAltMSL = TerrainAltitudeMSL(ll0);
		t.m_TerCoord = GetTerrainLocation(ll0);
		t.m_TerNormal = TerrainNormal(t.m_TerCoord);
		int inEnclosure = InEnclosure(ll0, t.m_TerAltMSL);
		if(inEnclosure < 0)
			inEnclosure = 0;
		int irrigated = IsIrrigated(ll0);
		t.m_Veg = VegetationAt(ll0, t.m_TerAltMSL, inEnclosure, irrigated);
		t.m_Snow = SnowCoverage(t.m_TerAltMSL, ll0.Latitude(), inEnclosure);
		t.m_TerTex.setX((ll0long)/(PIf*2) * texreps * cosf(ll0.Latitude()));
		t.m_TerTex.setY((ll0.Latitude() + PIf/2)/PIf * texreps);
		ti0 = terAltInfo.insert(ll0, t);
	}
	else
	{
		(*ti0).m_TerTex.setX((ll0long)/(PIf*2) * texreps * cosf(ll0.Latitude()));
	}

	QMap<AuGlobeLL, AuGlobeTerrainAltInfo>::iterator ti1 = terAltInfo.find(ll1);
	if(ti1 == terAltInfo.end())
	{
		AuGlobeTerrainAltInfo t;
		t.m_TerAltMSL = TerrainAltitudeMSL(ll1);
		t.m_TerCoord = GetTerrainLocation(ll1);
		t.m_TerNormal = TerrainNormal(t.m_TerCoord);
		int inEnclosure = InEnclosure(ll1, t.m_TerAltMSL);
		if(inEnclosure < 0)
			inEnclosure = 0;
		int irrigated = IsIrrigated(ll1);
		t.m_Veg = VegetationAt(ll1, t.m_TerAltMSL, inEnclosure, irrigated);
		t.m_Snow = SnowCoverage(t.m_TerAltMSL, ll1.Latitude(), inEnclosure);
		t.m_TerTex.setX((ll1long)/(PIf*2) * texreps * cosf(ll1.Latitude()));
		t.m_TerTex.setY((ll1.Latitude() + PIf/2)/PIf * texreps);
		ti1 = terAltInfo.insert(ll1, t);
	}
	else
	{
		(*ti1).m_TerTex.setX((ll1long)/(PIf*2) * texreps * cosf(ll1.Latitude()));
	}

	QMap<AuGlobeLL, AuGlobeTerrainAltInfo>::iterator ti2 = terAltInfo.find(ll2);
	if(ti2 == terAltInfo.end())
	{
		AuGlobeTerrainAltInfo t;
		t.m_TerAltMSL = TerrainAltitudeMSL(ll2);
		t.m_TerCoord = GetTerrainLocation(ll2);
		t.m_TerNormal = TerrainNormal(t.m_TerCoord);
		int inEnclosure = InEnclosure(ll2, t.m_TerAltMSL);
		if(inEnclosure < 0)
			inEnclosure = 0;
		int irrigated = IsIrrigated(ll2);
		t.m_Veg = VegetationAt(ll2, t.m_TerAltMSL, inEnclosure, irrigated);
		t.m_Snow = SnowCoverage(t.m_TerAltMSL, ll2.Latitude(), inEnclosure);
		t.m_TerTex.setX((ll2long)/(PIf*2) * texreps * cosf(ll2.Latitude()));
		t.m_TerTex.setY((ll2.Latitude() + PIf/2)/PIf * texreps);
		ti2 = terAltInfo.insert(ll2, t);
	}
	else
	{
		(*ti2).m_TerTex.setX((ll2long)/(PIf*2) * texreps * cosf(ll2.Latitude()));
	}

	// Construct a globe triangle.
	tri.m_Vert0 = AuGlobeVertAltVegN((*ti0).m_TerCoord, (*ti0).m_TerTex, SeaLevelRadius() + (*ti0).m_TerAltMSL, (*ti0).m_Snow,
			(*ti0).m_Veg, (*ti0).m_TerNormal);
	tri.m_Vert1 = AuGlobeVertAltVegN((*ti1).m_TerCoord, (*ti1).m_TerTex, SeaLevelRadius() + (*ti1).m_TerAltMSL, (*ti1).m_Snow,
			(*ti1).m_Veg, (*ti1).m_TerNormal);
	tri.m_Vert2 = AuGlobeVertAltVegN((*ti2).m_TerCoord, (*ti2).m_TerTex, SeaLevelRadius() + (*ti2).m_TerAltMSL, (*ti2).m_Snow,
			(*ti2).m_Veg, (*ti2).m_TerNormal);
}

static int MorphRowDivs(int row, int latdivshemi, int eqdivs, double latDivAng)
{
	if(row >= latdivshemi)
		return eqdivs;
	int londivs = (int)ceilf(cos(PI/2 - latDivAng*row) * eqdivs);
	return londivs < 3 ? 3 : londivs;
}

static AuPoint MorphNode(const DaWorldGlobe& world, QHash<qint64, AuPoint>& nodes, int hemi, int row, int i, int latdivshemi,
		int eqdivs, double latDivAng)
{
	if(row >= latdivshemi)
		hemi = 1;
	int londivs = row > 0 ? MorphRowDivs(row, latdivshemi, eqdivs, latDivAng) : 1;
	i %= londivs;
	if(i < 0)
		i += londivs;
	qint64 key = ((qint64)(hemi > 0) << 40) | ((qint64)row << 24) | (qint64)i;
	QHash<qint64, AuPoint>::const_iterator ni = nodes.constFind(key);
	if(ni != nodes.cend())
		return *ni;
	double latitude = row >= latdivshemi ? 0. : PI/2 - latDivAng*row;
	const AuGlobeLL ll(row > 0 ? (PI*2) / londivs * i - PI : 0., hemi*latitude);
	AuPoint loc = world.GetTerrainLocation(ll, -2./12.);
	nodes.insert(key, loc);
	return loc;
}

static AuPoint MorphRowPoint(const DaWorldGlobe& world, QHash<qint64, AuPoint>& nodes, int hemi, int row, double longitude,
		int latdivshemi, int eqdivs, double latDivAng)
{
	if(row <= 0)
		return MorphNode(world, nodes, hemi, 0, 0, latdivshemi, eqdivs, latDivAng);
	double x = (longitude + PI) / (PI*2) * MorphRowDivs(row, latdivshemi, eqdivs, latDivAng);
	int i = (int)floor(x);
	double f = x - i;
	return MorphNode(world, nodes, hemi, row, i, latdivshemi, eqdivs, latDivAng)*(1 - f) +
			MorphNode(world, nodes, hemi, row, i + 1, latdivshemi, eqdivs, latDivAng)*f;
}

static QVector<float> RockTint(COMMODITYID rock)
{
	QVector<float> t(4, 0.f);
	switch(rock)
	{
	case CID_Ore:			t[0] = .58f; t[1] = .30f; t[2] = .20f; t[3] = .30f; break;
	case CID_GoldOre:		t[0] = .66f; t[1] = .52f; t[2] = .24f; t[3] = .28f; break;
	case CID_Minerals:		t[0] = .74f; t[1] = .72f; t[2] = .64f; t[3] = .22f; break;
	case CID_Coal:			t[0] = .16f; t[1] = .15f; t[2] = .14f; t[3] = .30f; break;
	case CID_CrudeOil:		t[0] = .20f; t[1] = .15f; t[2] = .10f; t[3] = .26f; break;
	case CID_Crystals:		t[0] = .58f; t[1] = .72f; t[2] = .78f; t[3] = .22f; break;
	case CID_Gems:			t[0] = .56f; t[1] = .40f; t[2] = .66f; t[3] = .22f; break;
	case CID_Radioactives:	t[0] = .58f; t[1] = .66f; t[2] = .26f; t[3] = .24f; break;
	case CID_Vulcanite:		t[0] = .40f; t[1] = .16f; t[2] = .12f; t[3] = .28f; break;
	case CID_Bolite:		t[0] = .40f; t[1] = .46f; t[2] = .58f; t[3] = .22f; break;
	case CID_Eludium:		t[0] = .30f; t[1] = .62f; t[2] = .60f; t[3] = .24f; break;
	case CID_Lumenite:		t[0] = .70f; t[1] = .74f; t[2] = .42f; t[3] = .22f; break;
	case CID_Phlogiston:	t[0] = .72f; t[1] = .38f; t[2] = .18f; t[3] = .24f; break;
	case CID_Polytaride:	t[0] = .44f; t[1] = .56f; t[2] = .40f; t[3] = .20f; break;
	case CID_Adamantite:	t[0] = .46f; t[1] = .50f; t[2] = .56f; t[3] = .22f; break;
	case CID_Viathol:		t[0] = .52f; t[1] = .30f; t[2] = .46f; t[3] = .22f; break;
	case CID_Xenocarbide:	t[0] = .14f; t[1] = .12f; t[2] = .20f; t[3] = .30f; break;
	case CID_Zerotrium:		t[0] = .52f; t[1] = .58f; t[2] = .66f; t[3] = .24f; break;
	case CID_Kryomethane:	t[0] = .58f; t[1] = .82f; t[2] = .74f; t[3] = .22f; break;
	case CID_Nebulex:		t[0] = .78f; t[1] = .72f; t[2] = .92f; t[3] = .22f; break;
	case CID_Neutronium:	t[0] = .10f; t[1] = .12f; t[2] = .18f; t[3] = .32f; break;
	case CID_TachyonPrecipitate:	t[0] = .62f; t[1] = .40f; t[2] = .80f; t[3] = .22f; break;
	default:				break;
	}
	return t;
}

void DaWorldGlobe::MorphAndTintTerrain(QList<AuGlobeTriAltVegNPave>& tris, int first) const
{
	int eqdivs = SeaLevelEquatorDivisions()*2;
	int latdivshemi = eqdivs/4;
	if(latdivshemi < 2)
		return;
	double latDivAng = (PI/2) / latdivshemi;
	QHash<qint64, AuPoint> nodes;

	double nfreq = SeaLevelEquatorDivisions() * 6;
	quint32 seed = GenSeed();
	QHash<qint64, QVector<float> > cells;

	for(int ti=first; ti<tris.count(); ti++)
	{
		AuGlobeTriAltVegNPave& tri = tris[ti];
		AuGlobeVertAltVegNPave* verts[3] = { &tri.m_Vert0, &tri.m_Vert1, &tri.m_Vert2 };
		for(int k=0; k<3; k++)
		{
			AuGlobeVertAltVegNPave& v = *verts[k];
			AuGlobeLL ll;
			if(!LLOfLoc(ll, v.m_Loc))
				continue;
			double latitude = ll.Latitude();
			int hemi = latitude >= 0 ? 1 : -1;
			double r = (PI/2 - fabs(latitude)) / latDivAng;
			int row = MAX(MIN(latdivshemi - 1, (int)floor(r)), 0);
			double f = MAX(MIN(1., r - row), 0.);
			AuPoint coarse = MorphRowPoint(*this, nodes, hemi, row, ll.Longitude(), latdivshemi, eqdivs,
					latDivAng)*(1 - f) + MorphRowPoint(*this, nodes, hemi, row + 1, ll.Longitude(), latdivshemi, eqdivs,
					latDivAng)*f;
			v.m_Morph = coarse - v.m_Loc;

			if(m_byWater && v.m_Altitude < SeaLevelRadius())
				continue;
			double sx = ll.Longitude() / (PI*2) * nfreq + .5, sy = latitude / PI * nfreq + .5;
			int cx = (int)floor(sx), cy = (int)floor(sy);
			float wx = (float)(sx - cx), wy = (float)(sy - cy);
			float sum[4] = { 0, 0, 0, 0 };
			for(int j=0; j<2; j++)
				for(int i=0; i<2; i++)
				{
					qint64 key = ((qint64)(cx + i + 1000000) << 32) | (qint64)(quint32)(cy + j + 1000000);
					QHash<qint64, QVector<float> >::const_iterator ci = cells.constFind(key);
					QVector<float> t;
					if(ci != cells.cend())
						t = *ci;
					else
					{
						double cellLon = (cx + i - .5) / nfreq * (PI*2);
						double cellLat = MAX(MIN(PI/2, (cy + j - .5) / nfreq * PI), -PI/2);
						t = RockTint(RockAt(AuGlobeLL(cellLon, cellLat), seed, ResourceZone(cellLon)));
						cells.insert(key, t);
					}
					float w = (i ? wx : 1 - wx) * (j ? wy : 1 - wy) * t.at(3);
					sum[0] += t.at(0)*w;
					sum[1] += t.at(1)*w;
					sum[2] += t.at(2)*w;
					sum[3] += w;
				}
			if(sum[3] > 0)
			{
				v.m_Tint[0] = sum[0]/sum[3];
				v.m_Tint[1] = sum[1]/sum[3];
				v.m_Tint[2] = sum[2]/sum[3];
				v.m_Tint[3] = sum[3];
			}
		}
	}
}

void DaWorldGlobe::CreateAtTerrainTriangles(QList<AuGlobeTriAltVegNPave>& tris, const AuGlobeLLTri& terTri,
		const bool& killed) const
{
	//qDebug() << "DaWorldGlobe::CreateAtTerrainTriangles" << Id() << Name() << "tris" << tris.count();

	// Arranged in clockwise draw order.
	AuGlobeLL triBase0, triBase1, triApex;
	if(FuzzyEquals(terTri.m_LL0.Latitude(), terTri.m_LL1.Latitude()))
	{
		// First two vertices are the base and the third vertex is the apex.
		triApex = terTri.m_LL2;
		triBase0 = terTri.m_LL0;
		triBase1 = terTri.m_LL1;
	}
	else if(FuzzyEquals(terTri.m_LL0.Latitude(), terTri.m_LL2.Latitude()))
	{
		// Second vertex is the apex and the first and last vertices are the base.
		triApex = terTri.m_LL1;
		triBase0 = terTri.m_LL2;
		triBase1 = terTri.m_LL0;
	}
	else
	{
		// First vertex is the apex and the last two vertices are the base.
		triApex = terTri.m_LL0;
		triBase0 = terTri.m_LL1;
		triBase1 = terTri.m_LL2;
	}

	// Fix seam.
	if(FuzzyEquals(triBase0.Longitude(), -PI) && triBase1.Longitude() > 0)
	{
		triBase0.SetLongitude(PI);
		if(FuzzyEquals(triApex.Longitude(), -PI))
			triApex.SetLongitude(PI);
	}
	if(FuzzyEquals(triBase1.Longitude(), -PI) && triBase0.Longitude() > 0)
	{
		triBase1.SetLongitude(PI);
		if(FuzzyEquals(triApex.Longitude(), -PI))
			triApex.SetLongitude(PI);
	}

	int firstTri = tris.count();

	// Subdivide the terTri into small globe surface triangles. CreateSurfaceTriangles insures the first and last vertices of each
	// triangle are at different latitudes. The middle vertex is at the latitude of one of either the first or the last vertex.
	// The edge of the triangle that is parallel to the latitude lines is the base.
	// We will tessellate triangles from the base to the apex in parallel rows, to match the larger scale tessellation of the globe.
	int subdivisions = 150;
	double latrange = triApex.Latitude() - triBase0.Latitude();					// latitude range from base to apex
	double lonrange = triApex.Longitude() - triBase0.Longitude();				// longitude range from base to apex
	double latinc = latrange/subdivisions;										// latitude increment per subdivision
	double loninc = lonrange/subdivisions;										// longitude increment per subdivision

	QMap<AuGlobeLL, AuGlobeTerrainAltInfo> terAltInfo;							// Cache for optimization of terrain info lookups.

	// Tessellate rows of triangles from the base to the apex.
	AuGlobeLL rowStartLL(triBase0);
	AuGlobeLL rowEndLL(triBase1);
	int rowdivs = subdivisions;													// divisions in the base row
	double rowloninc = (rowEndLL.Longitude() - rowStartLL.Longitude())/rowdivs;
	double lonrange2 = triApex.Longitude() - triBase1.Longitude();				// longitude range from other base vertex to apex
	double loninc2 = lonrange2/subdivisions;									// longitude increment per subdivision
	for(int row=1; row<=subdivisions && !killed; row++)
	{
		// Draw triangles in the row.
		if(rowdivs > 1)
		{
			// This is not the apex row.
			// Calculate the next row start and end coordinates on a line from the base vertices to the apex.
			AuGlobeLL nextRowStartLL;
			nextRowStartLL.SetLatitude(triBase0.Latitude() + latinc*row);
			nextRowStartLL.SetLongitude(triBase0.Longitude() + loninc*row);
			AuGlobeLL nextRowEndLL;
			nextRowEndLL.SetLatitude(nextRowStartLL.Latitude());
			nextRowEndLL.SetLongitude(triBase1.Longitude() + loninc2*row);

			int nextrowdivs = rowdivs-1;						// number of vertex divisions in the next row
			double nextrowloninc = (nextRowEndLL.Longitude() - nextRowStartLL.Longitude())/nextrowdivs;

			// Create a row of triangles, starting exactly on the row start vertices.
			AuGlobeLL rowPrevLL(rowStartLL);
			AuGlobeLL nextRowPrevLL(nextRowStartLL);
			for(int rowtri=1; rowtri<rowdivs && !killed; rowtri++)
			{
				// Calculate the next triangle in the row.
				AuGlobeLL rowLL;
				rowLL.SetLatitude(rowStartLL.Latitude());
				rowLL.SetLongitude(rowStartLL.Longitude() + rowloninc*rowtri);

				AuGlobeLL nextRowLL;
				nextRowLL.SetLatitude(nextRowStartLL.Latitude());
				nextRowLL.SetLongitude(nextRowStartLL.Longitude() + nextrowloninc*rowtri);

				// Create two triangles.
				CreateAtTerrainSurfaceTriangle(tris, rowPrevLL, rowLL, nextRowPrevLL, terAltInfo);
				CreateAtTerrainSurfaceTriangle(tris, nextRowLL, nextRowPrevLL, rowLL, terAltInfo);

				// Set up for next pair of triangles in the row.
				rowPrevLL = rowLL;
				nextRowPrevLL = nextRowLL;
			}

			if(killed)
				break;

			// Create final row triangle, ending exactly on the row end vertices.
			CreateAtTerrainSurfaceTriangle(tris, rowPrevLL, rowEndLL, nextRowEndLL, terAltInfo);

			// Set up for the next row.
			rowdivs = nextrowdivs;
			rowloninc = nextrowloninc;
			rowStartLL = nextRowStartLL;
			rowEndLL = nextRowEndLL;
		}
		else
		{
			// This is the apex triangle, the only triangle in the final row. Insure it hits the apex exactly.
			CreateAtTerrainSurfaceTriangle(tris, rowStartLL, rowEndLL, triApex, terAltInfo);
		}
	}
	if(!killed)
		MorphAndTintTerrain(tris, firstTri);
	//if(killed)
		//qDebug() << "DaWorldGlobe::CreateAtTerrainTriangles" << Id() << Name() << "tris" << tris.count() << "stopped";
}

void DaWorldGlobe::RenderScWorld(const AuMatrix4x4& projection, const AuMatrix4x4& model, AuAtomRenderInfo& ari,
			const DaPerson* sceneAtom)
{
	if(ClaimedByEmpire())
		CreateClaimVAOs(*ari.re);	// Create now for flag texture id.

	// Get current ambient light and fog states.
	float ambientR, ambientG, ambientB, fogDensity, fogR, fogG, fogB;
	bool sunsBlocked;
	SceneRenderParameters(sceneAtom, ambientR, ambientG, ambientB, fogDensity, fogR, fogG, fogB, ari.IsViewTopDown(), sunsBlocked);

	// Globe over the horizon effect is desirable when at a globe.
	// Globe position in eye space is needed to calculate sun over-the-horizon effect.
	AuPoint globeP = model.Translation();		// Globe's position in eye space.
	AuGLSLScBase* shader;
	if(fogDensity > 0)
	{
		shader = &ari.re->GLSL().ScGlobeFogShader();
		shader->Select(projection, *ari.re);
		ari.re->GLSL().ScGlobeFogShader().SetFog(fogDensity, fogR, fogG, fogB);
		ari.re->GLSL().ScGlobeFogShader().SetGlobeLocation(globeP);
	}
	else
	{
		shader = &ari.re->GLSL().ScGlobeShader();
		shader->Select(projection, *ari.re);
		ari.re->GLSL().ScGlobeShader().SetGlobeLocation(globeP);
	}

	// Block suns.
	if(sunsBlocked)
		for(int sunIndex=0; sunIndex<MAX_SUNS; sunIndex++)
			shader->SetSunEnabled(sunIndex, false);

	AuTexturePalette texNames;
	texNames[0] = m_AsphaltTex;
	texNames[1] = m_ConcreteTex;
	texNames[2] = m_ClaimPoleTex;
	texNames[3] = m_ClaimFlagTex;

	shader->SetModelView(model);
	shader->SetSurfaceTextures(texNames);
	shader->SetGlowDiscard(0,0,0, .01f);
	shader->SetVertAlpha(1);

	RenderSc_Shader(shader, projection, model, ari, sceneAtom);

	// Restore suns.
	if(sunsBlocked)
		for(int sunIndex=0; sunIndex<MAX_SUNS; sunIndex++)
		{
			const AuGLSun& sun = ari.re->Sun(sunIndex);
			shader->SetSunEnabled(sunIndex, sun.m_Enabled);
		}

	shader->Deselect();
}

void DaWorldGlobe::RenderSc_Shader(AuGLSLScBase* shader, const AuMatrix4x4& projection, const AuMatrix4x4& model,
		AuAtomRenderInfo& ari, const DaPerson* sceneAtom)
{
	DaWorldSphere::RenderSc_Shader(shader, projection, model, ari, sceneAtom);
	if(ClaimedByEmpire() && m_ClaimPoleVAO.VAO())
	{
		// Get wind force and direction from planet's weather model or enclosure.
		QPointF wind = WindAt(sceneAtom->GlobeLL());
		float windDir = 0;
		float windForce = 1;
		if(wind.x() != 0.f || wind.y() != 0.f)
		{
			AuPoint w(wind.x(), wind.y());
			windDir = w.ArcTangent_2D();
			windForce = w.Length();	// miles per hour
			windForce = sqrtf(windForce / 100);
			if(windForce <= 0 || windForce > 1)
				windForce = 1;
		}

		// Calculate wind vector.
		AuPoint loc = GetSurfaceLocation(ClaimedAtLL());
		AuPoint vup = -GravityDir(loc);
		AuPoint vnorth(0,0,1);
		AuPoint veast = vnorth.Cross(vup);
		veast.Unit(windForce);			// Wind vec pointing east.
		AuMatrix4x4 tWind;
		if(windDir != 0)
			tWind.RotateAxis(windDir, vup);
		AuPoint vwind = tWind.Project(veast);
		vwind.Unit();
		AuPoint vcrosswind = vup.Cross(vwind);
		vcrosswind.Unit();
		AuMatrix4x4 poleM(loc, vwind, vcrosswind);
		poleM.RotateZ(PI/2);

		AuMatrix4x4 mpM = model * poleM;
		AuPoint ambientUp = mpM.ProjectVector(0,0,1);
		ambientUp.Unit();
		shader->SetAmbientLightUp(ambientUp);
		shader->SetModelView(mpM);

		m_ClaimPoleVAO.SelectGL();
		m_ClaimPoleVAO.DrawGL();
		m_ClaimPoleVAO.DeselectGL();
	}
}

int DaWorldGlobe::AirTravellerInterval(qint8 morale) const
{
	// Population does not increase when overpopulated.
	if(WorldPopulation() > WorldPopulationMax())
		return -1;							// Someone wants to leave immediately.
	// Nominal rate is four air travellers per day, at morale 1, one per city report cycle.
	int arrivalsPerDay;						// Morale affects willingness to travel to/from here.
	if(morale == 0)
		arrivalsPerDay = 1;
	else
		arrivalsPerDay = 4 * morale;
	int arrivalMins = (24*60) / UDaysPerRealDay() / arrivalsPerDay;
	if(arrivalMins == 0)
	{
		if(morale > 0)
			arrivalMins = 1;
		else if(morale < 0)
			arrivalMins = -1;
	}
	if(arrivalMins > 0 && WorldPopulation() == WorldPopulationMax())
		return 0;							// Population does not increase but it can decrease.
	return arrivalMins;						// Negative if people are moving away.
}

int DaWorldGlobe::IndigenousPopulationInterval(qint8 morale) const
{
	if(!IsHabitable(HABITABLE_System))
		return 0;
	if(!HasWorkerSpecies())
		return 0;
	// Population does not increase when overpopulated.
	if(WorldPopulation() > WorldPopulationMax())
		return 0;
	int indPerDay;
	if(morale == 0)
		indPerDay = 1;
	else
	{
		if(m_Radius100km < RadiusStandard100km() - 10)
			indPerDay = 3 * morale;			// Produce 3 migrants per day, at morale 1.
		else if(m_Radius100km > RadiusStandard100km() + 10)
			indPerDay = 5 * morale;			// Produce 5 migrants per day, at morale 1.
		else
			indPerDay = 4 * morale;			// Produce 4 migrants per day, at morale 1.
	}
	if(IsHabitable(HABITABLE_HomeWorld))
		indPerDay++;						// Slightly faster on home worlds.
	int indIntervalMins = (24*60) / UDaysPerRealDay() / indPerDay;
	if(indIntervalMins == 0)
	{
		if(morale > 0)
			indIntervalMins = 1;
		else if(morale < 0)
			indIntervalMins = -1;
	}
	if(indIntervalMins > 0 && WorldPopulation() == WorldPopulationMax())
		return 0;							// Population does not increase but it can decrease.
	return indIntervalMins;					// Negative if people are moving away.
}

quint64 DaWorldGlobe::MemoryUsage() const
{
	quint64 mem = DaWorldSphere::MemoryUsage();
	mem += sizeof(DaWorldGlobe) - sizeof(DaWorldSphere);
	mem += sizeof(DePlanetFauna) * ResourceZones();
	mem += sizeof(DePlanetFlora) * ResourceZones();
	mem += sizeof(AuZoneResource) * ResourceZones();
	return mem;
}

bool DaWorldGlobe::TestForLiquid(const AuMatrix4x4& mBld, const AuPoint& siteCen, const AuPoint& siteBoxRadius) const
{
	AuPoint vx = mBld.ProjectVector(AuPoint(1,0));
	AuPoint vy = mBld.ProjectVector(AuPoint(0,1));

	// The rest of this was cobbled from CreateRocks
	const double radius = GlobeRadius();
	int eqDivs = (int)(radius*2*PI);							// Circumference of globe in whole feet.
	eqDivs /= 20;												// 20' spacing for rocks at highest density.

	QMap<AuGlobeLL, bool> alreadyChecked;
	for(int ix=-siteBoxRadius.x; ix<siteBoxRadius.x; ix+=10)
	{
		AuPoint vxv = vx*ix;
		for(int iy=-siteBoxRadius.y; iy<siteBoxRadius.y; iy+=10)
		{
			// Calculate ground location in a way that is consistent for everyone, regardless of where they are standing.
			// This also prevents bunching at the poles that results from using longitude latitude incremented grids.
			AuPoint rockLoc = siteCen + vxv + vy*iy;
			AuGlobeLL rockLL;
			if(!LLOfLoc(rockLL, rockLoc))
				continue;
			rockLL = RoundedGlobeLoc(rockLL, eqDivs);	// As if tessellated to 20' increments at equator.
			if(alreadyChecked.contains(rockLL))
				continue;
			alreadyChecked.insert(rockLL, true);

			// Check the altitude of the terrain at that grid location.
			double surfaceMSL = SurfaceAltitudeMSL(rockLL);
			if(surfaceMSL < 1)
				return true;			// Stop as soon as we find a spot under water.
		}
	}
	return false;
}

bool DaWorldGlobe::UpdateEnclosureCache() const
{
	if(!DaWorldLL::UpdateEnclosureCache())
		return false;		// Number of Enclosures did not change.

	// Trigger regen of rocks and plants.
	m_FloraViewer = AuPoint(0,0);
	m_FloraGen++;
	m_RockViewer = AuPoint(0,0);
	InvalidateTerrainInfoSprites();
	InvalidateEnvironmentRecursive();
	return true;
}

DaAtom::ATOM_TYPE DaWorldGlobe::AtomType() const
{
	return ATOM_WorldGlobe;
}

void DaWorldGlobe::operator>>(QDataStream& out) const
{
	DaWorldSphere::operator>>(out);
	quint8 verAtm = 0x10 | m_AtmType;
	out << m_byAtmDensity;
	out << verAtm;
	out << m_byWater;
	out << m_OrbitIndex;
	out << m_Radius100km;
	out << m_WindDir;
	out << m_WindForce;

	m_GlobeLock.lockForRead();
	out << m_AtmColor;
	out << m_Population;
	if(m_pSentient)
	{
		out << (quint8)1;
		out << *m_pSentient;
	}
	else
		out << (quint8)0;
	out << m_RotationAngle;
	out << m_SpinAngle;
	out << m_SpinAxis;
	out << m_ZoneRadius;

	if(m_pFauna)
	{
		out << (quint8)1;
		out << (quint8)ResourceZones();
		for(int z=0; z<ResourceZones(); z++)
			out << m_pFauna[z];
	}
	else
		out << (quint8)0;
	if(m_pFlora)
	{
		out << (quint8)1;
		out << (quint8)ResourceZones();
		for(int z=0; z<ResourceZones(); z++)
			out << m_pFlora[z];
	}
	else
		out << (quint8)0;
	out << m_tmFloraChange;
	
	out << m_TerrainFrequency;
	out << m_TerrainPersFactor;
	out << m_TerrainPersistence;
	out << m_TerrainXOff;
	out << m_TerrainYOff;
	out << m_TerrainWaterFactor;

	// ver 0x10
	out << *m_FogOfWar;
	m_GlobeLock.unlock();
}

void DaWorldGlobe::operator<<(QDataStream& in)
{
	DaWorldSphere::operator<<(in);
	in >> m_byAtmDensity;
	quint8 verAtm;
	in >> verAtm;
	m_AtmType = (ATMTYPE)(verAtm & 0x0f);
	in >> m_byWater;
	in >> m_OrbitIndex;
	in >> m_Radius100km;
	in >> m_WindDir;
	in >> m_WindForce;

	m_GlobeLock.lockForWrite();
	in >> m_AtmColor;
	in >> m_Population;
	quint8 ui8;
	in >> ui8;
	if(m_pSentient)
		delete m_pSentient;
	if(ui8)
	{
		m_pSentient = new AuSpecies;
		in >> *m_pSentient;
	}
	else
		m_pSentient = 0;
	in >> m_RotationAngle;
	in >> m_SpinAngle;
	in >> m_SpinAxis;
	in >> m_ZoneRadius;

	if(m_pFauna)
		delete [] m_pFauna;
	in >> ui8;
	if(ui8)
	{
		quint8 zones;
		in >> zones;
		Q_ASSERT(zones == ResourceZones());
		m_pFauna = new DePlanetFauna[zones];
		for(int z=0; z<zones; z++)
			in >> m_pFauna[z];
	}
	else
		m_pFauna = 0;
	if(m_pFlora)
		delete [] m_pFlora;
	in >> ui8;
	if(ui8)
	{
		quint8 zones;
		in >> zones;
		Q_ASSERT(zones == ResourceZones());
		m_pFlora = new DePlanetFlora[zones];
		for(int z=0; z<zones; z++)
			in >> m_pFlora[z];
	}
	else
		m_pFlora = 0;
	in >> m_tmFloraChange;
	
	in >> m_TerrainFrequency;
	in >> m_TerrainPersFactor;
	in >> m_TerrainPersistence;
	in >> m_TerrainXOff;
	in >> m_TerrainYOff;
	in >> m_TerrainWaterFactor;

	if(verAtm & 0x10)
		in >> *m_FogOfWar;

	m_ThinkRotation = m_RotationAngle;
	m_ThinkTransform = Transform();
	m_GlobeLock.unlock();
}

bool DaWorldGlobe::HitByAsteroid(quint8 asteroidSize, const AuPoint& asteroidLoc)
{
	AuEther* ether = Ether();
	if(!ether)
		return true;
	DestroyCities();		// WHAM!

	int killsize = asteroidSize * 3 - 20;
	//qDebug() << "DaWorldGlobe::HitByAsteroid" << *this << "asteroidSize" << asteroidSize << "killsize" << killsize
		//<< "mysize" << m_Radius100km;
	if(killsize < m_Radius100km || IsPlanetoidSize())
	{
		// This planet or asteroid is not destroyed. Make a crater.
		float craterRad = (float)DaAsteroid::ObstacleRadius(asteroidSize);
		float debrisHeight = g_Au.Dice().Roll(1,craterRad/5,1);
		float bottomMSL = -craterRad/2 - g_Au.Dice().Roll(1,100,50) * FeetPerMeter();	// Size 1 asteroid is 1250' radius.
		if(bottomMSL < -GlobeRadius()/2)
			bottomMSL = -GlobeRadius()/2;
		AuGlobeLLF llf;
		LLOfLoc(llf, asteroidLoc);
		AuGeoCrater* geo = new AuGeoCrater(craterRad, debrisHeight, bottomMSL, llf);
		AuGeologicalFeatures& geof = LockGeologicalFeaturesForWrite();
		geof.append(geo);
		UnlockGeologicalFeatures();
		GeologyChanged();
		return false;
	}

	// The asteroid is large enough to destroy this planet.
	SetDormant();	// Keep everybody away while we clean up.

	DaAtom* parent = Parent();
	bool isSatellite = IsSatellite();
	if(isSatellite)
	{
		// Satellites get reduced to rings.
		// Create a ring in my place.
		DaWorldRing* r = new DaWorldRing;
		r->ConnectSignals();
		r->Create(OrbitRadiusAu(), OrbitZone());
		r->SetPosAndOrient(AuAtomPos(ParentId(), AuMatrix4x4()));
		ether->AddAtom(r);

		r->SetName(Name());
        g_Au.AtomAdded(r->Id());
		r->SetNormal();	// New atom is ready for normal thread processing.
		r->TickTock();
	}
	else
	{
		// Primary worlds get reduced to asteroid belts.
		double orbitRadiusAu = OrbitRadiusAu();
		ORBITZONE orbitZone = OrbitZone();

		// This world can be replaced by an asteroid belt. If the system decays and regens, I will be restored to my former self.
		DaWorldGlobe* r = new DaWorldGlobe;
		r->ConnectSignals();
		r->Create(BODY_Planetoid, HABITABLE_Unspecified, g_Au.Dice(), orbitRadiusAu, orbitZone, 0);
		r->SetPosAndOrient(AuAtomPos(ParentId(), AuMatrix4x4()));
		ether->AddAtom(r);

		r->SetName(Name());
        g_Au.AtomAdded(r->Id());
		r->SetNormal();
		r->TickTock();
		//qDebug() << "DaWorldGlobe::HitByAsteroid" << *this << "replaced by" << *r;

		// My moons will join the belt.
		DaAtomList mymoons;
		DaAtomList subs;
		ListNormalSubatoms(subs);
		for(DaAtomList::const_iterator it = subs.cbegin(); it != subs.cend(); it++)
		{
			DaAtom* atom = *it;
			if(!dynamic_cast<DaWorld*>(atom))
				continue;
			mymoons.append(atom);
		}

		// Reparent my moons as planetoids of the asteroid belt and release rings as loose asteroids.
		int orbitIndex = parent->HighestWorldOrbitIndex(orbitRadiusAu) + 1;	// Orbit index of 1st secondary planetoid in my belt.
		for(DaAtomList::const_iterator it = mymoons.begin(); it != mymoons.end(); it++)
		{
			DaWorld* world = (DaWorld*)(*it);
			world->ParentDestroyedByAsteroid(parent, orbitIndex, orbitRadiusAu);
			orbitIndex++;
		}
	}

	// Make an explosion effect.
	DaEffect* explode = parent->CreateEffect();
	if(explode)
	{
		WEAPONEFFECT ex2s[] =	// Secondary explosion effect because I can't decide.
		{
			WE_Radiation,
			WE_Electric,
			WE_Bludgeon,
			WE_Crush,
			WE_Heat,
			WE_Pierce,
			WE_Slash,
		};
		int ex2cnt = sizeof(ex2s) / sizeof(WEAPONEFFECT);
		WEAPONEFFECT we2 = ex2s[g_Au.Dice().Roll(1,ex2cnt,-1)];
		float radm2 = g_Au.Dice().Roll(1,60,20) / 10.f;
		float gain = (float)ObstacleRadius() / 10.f;
		float pitch = .5f + (float)g_Au.Dice().Roll(1,100,-1)/1000.f;
		AuEffect effect(Location(), AuPoint(0,0), AuPoint(0,0), SOUND_ExplodeVehicle, gain, pitch, VISUAL_Explosion);
		effect.SetExplosionEffect1(WE_Heat, (float)ObstacleRadius() * 1.5);
		effect.SetExplosionEffect2(we2, (float)ObstacleRadius() * radm2);
		explode->AddEffect(effect);
	}

	// Clean up the rubble.
	// Reparent my subatoms before I go away.
	DaAtomList myatoms;
	DaAtomList subs;
	ListNormalSubatoms(subs);
	for(DaAtomList::const_iterator it = subs.cbegin(); it != subs.cend(); it++)
	{
		DaAtom* atom = *it;
		DaWorld* world = dynamic_cast<DaWorld*>(atom);	// There should be none of these.
		if(!world)
			myatoms.append(atom);
	}

	// Non-world subatoms simply get reparented and kicked into motion.
	for(DaAtomList::const_iterator it = myatoms.begin(); it != myatoms.end(); it++)
	{
		DaAtom* atom = *it;
		AuMatrix4x4 newt = Transform() * atom->Transform();
		atom->ForcePosMove(AuAtomPos(ParentId(), newt), AuParticleSystem::GetRandomVector());
		atom->InvalidateEnvironmentRecursive();
		atom->SetModified();
		atom->TickTock();					// Get it moving right away.
	}

	// Create some large asteroids at this planet's location.
	int asize = (int)round(SeaLevelRadius() / 250 + 5);	// Asteroid size that corresponds to my radius. World Size 1 = asize 17
	if(asize < 6)
		asize = 6;			// Smallest valid asteroid size. Not really possible for this planet; my min is 17.
	else if(asize > 48)
		asize = 48;			// Largest valid asteroid size is 45. We're about to subtract at least 3 from asize.
	bool inScene = IsInAnyScene();
	AuMatrix4x4 myT(Transform());
	AuPoint myV(Vector());
	double rad = ObstacleRadius();
	Kill();
	SetModified();

	quint8 newSize = asize - g_Au.Dice().Roll(1,4,2);	// subtract 3-6
	while(newSize >= 6)
	{
		// Pick a random direction to go. Smaller rocks move faster.
		AuPoint godir = AuParticleSystem::GetRandomVector();
		AuPoint roidVec = myV + godir * (g_Au.Dice().Roll(1,900 - newSize*20,200) * FeetPerMeter());

		AuMatrix4x4 troid(myT);
		troid.Translate(godir * rad/3);

		DaAsteroid* roid = new DaAsteroid(newSize);
		roid->ConnectSignals();
		roid->Create();
		roid->SetPosAndOrient(AuAtomPos(ParentId(), troid));
		ether->AddAtom(roid);

		roid->SetVector(roidVec);
		roid->SetInMotion();
		g_Au.AtomAdded(roid->Id());
		if(inScene)
			roid->SetInScene();				// So it doesn't get deleted right away in deep space.
		roid->SetNormal();					// New atom is ready for normal thread processing.
		roid->TickTock();					// Get it moving right away.

		newSize -= g_Au.Dice().Roll(1,4,2);	// subtract 3-6
	}

	return false;
}

void DaWorldGlobe::ParentDestroyedByAsteroid(DaAtom* nuParent, quint8 orbitIndex, double orbitRadiusAu)
{
	//qDebug() << "DaWorldGlobe::ParentDestroyedByAsteroid" << *this << "nuParent" << *nuParent << "orbitIndex" << orbitIndex
		//<< "orbitRadiusAu";
	// When my parent world is destroyed by an asteroid, it becomes an asteroid belt.
	// I will join the belt as a secondary asteroid.
	m_OrbitIndex = orbitIndex;
	GeologyChanged();								// So client will get update to orbit index.
	SetOrbitRadiusAu(orbitRadiusAu);
	ChangePos(AuAtomPos(nuParent->Id(), AuMatrix4x4()));		// Change my parent.
	InitSystemPosition();							// This will position me in the belt.
	SetModified();
}

bool DaWorldGlobe::HasWorkerSpecies() const
{
	m_GlobeLock.lockForRead();
	bool v = m_pSentient;
	m_GlobeLock.unlock();
	return v;
}

void DaWorldGlobe::SetWorkerSpecies(const AuSpecies& species)
{
	m_GlobeLock.lockForWrite();
	if(!m_pSentient)
		m_pSentient = new AuSpecies(species);
	else
		*m_pSentient = species;
	if(m_pSentient->IsNull())
	{
		delete m_pSentient;
		m_pSentient = 0;
	}
	m_GlobeLock.unlock();
}

AuSpecies DaWorldGlobe::WorkerSpecies() const
{
	AuSpecies s;
	m_GlobeLock.lockForRead();
	if(m_pSentient)
		s = *m_pSentient;
	m_GlobeLock.unlock();
	return s;
}

DaWorldLL* DaWorldGlobe::FindParentWorldNotSatelliteInEnv()
{
	if(IsSatellite())
		return DaWorldSphere::FindParentWorldNotSatelliteInEnv();
	return this;
}

const DaWorldLL* DaWorldGlobe::FindParentWorldNotSatelliteInEnv() const
{
	if(IsSatellite())
		return DaWorldSphere::FindParentWorldNotSatelliteInEnv();
	return this;
}

bool DaWorldGlobe::IsHabitable(HABITABILITY hab) const
{
	switch(hab)
	{
	case HABITABLE_Unspecified:
		return IsHabitableOrbit() && CanHaveAtmosphere();
	case HABITABLE_System:
		return IsHabitablePlanetOrMoon();
	case HABITABLE_HomeWorld:
		return IsSuitableHomePlanet();
	case HABITABLE_Ringworld:
	case HABITABLE_EmptySystem:
		break;
	}
	return false;
}

COMMODITYID DaWorldGlobe::GuaranteedRockAt(const AuGlobeLLF& rockLL, int resourceZone) const
{
	COMMODITYID cid;
	m_ResourcesLock.lockForRead();
	if(m_Resources)
		cid = m_Resources[resourceZone].GuaranteedRockAt(rockLL);
	else
		cid = CID_Invalid;
	m_ResourcesLock.unlock();
	return cid;
}

AuGlobeLLF DaWorldGlobe::GuaranteedRockLocationResLocked(const AuDice& Cdice, int eqDivs, int resourceZone) const
{
	AuDice dice(Cdice);
	AuGlobeLLF rockLL;
	do
	{
		rockLL = RoundedGlobeLoc(RandomLL(dice), eqDivs);
		dice.Random();
	}
	while(m_Resources[resourceZone].GuaranteedRockAt(rockLL) != CID_Invalid);
	return rockLL;
}

double DaWorldGlobe::AngleToPlanetAt(qint64 msecsSinceEpoch, double& rUYears) const
{
	if(IsTwinWorld())
	{
		// I am a twin world.
		// Find my twin.
		const DaAtom* parent = Parent();
		DaAtomList subs;
		parent->ListNormalSubatoms(subs);
		for(DaAtomList::const_iterator it = subs.cbegin(); it != subs.cend(); it++)
		{
			if(Is((*it)->Id()))
				continue;	// Skip myself
			const DaWorldGlobe* w = dynamic_cast<const DaWorldGlobe*>(*it);
			if(!w)
				continue;
			if(w->OrbitZone() != OrbitZone())
				continue;
			if(!FuzzyEquals(w->OrbitRadiusAu(), OrbitRadiusAu()))
				continue;
			// Found my twin.
			double ang = w->AngleToPlanetAt(msecsSinceEpoch, rUYears);

			// Calculate angle opposite my twin.
			ang += PI;
			if(ang > PI)
				ang -= PI*2;
			return ang;
		}
		// Twin planet not found. Lost to asteroid collision?
	}
	return DaWorldLL::AngleToPlanetAt(msecsSinceEpoch, rUYears);
}

float DaWorldGlobe::AsteroidBeltDensityRecursive(const AuPoint& envLoc) const
{
	// We only need to do the density calculation on the primary asteroid for the entire belt.
	if(!IsAsteroidBeltPrimary())
		return DaWorldSphere::AsteroidBeltDensityRecursive(envLoc);	// I might have a ring.
	DaAtom* parent = Parent();
	if(!parent)
		return 0;
	AuPoint vn = parent->EnvTransform().ProjectVector(0,0,1);
	AuPoint onbelt = envLoc.ClosestPointOnCircle(parent->EnvLocation(), Location().Length(), vn);
	AuPoint vloc(envLoc - onbelt);
	vloc.z *= 3;	// squash vertically
	double len = vloc.Length();
	if(len < FeetPerOrbit()/2)
	{
		float density = 1.f - (float)(len / (FeetPerOrbit()/2));
		density *= density;
		density *= 2;
		return density;
	}
	return 0;
}

BODY_TYPE DaWorldGlobe::BodyType() const
{
	if(m_Radius100km < 10 || (m_OrbitIndex && m_Radius100km <= 29))
		return BODY_Planetoid;
	else if(m_Radius100km <= 28)	// 29 is omitted so it may be considered a titan
		return BODY_Moon;
	else if(IsSatellite())
		return BODY_Titan;
	else
		return BODY_Planet;
}

bool DaWorldGlobe::IsSuitableHomePlanet() const
{
	return IsHabitableOrbit() &&								// Home worlds are always in the OZONE_Habitable zone.
			m_AtmType == ATMTYPE_Standard &&					// Home worlds always have a standard atmosphere.
			(m_Radius100km >= (RadiusStandard100km()-10) && m_Radius100km <= (RadiusStandard100km()+10)) &&	// Home world size.
			(m_byAtmDensity >= 40 && m_byAtmDensity <= 70) &&	// Home worlds have 40% to 70% atmosphere density.
			(m_byWater >= 20 && m_byWater <= 80);				// Home worlds are always 20% to 80% covered by water.
}

double DaWorldGlobe::CalcTransform(AuMatrix4x4& tBody, AuPoint& spinAxis, double& spinAngle, qint64 msecsSinceEpoch) const
{
	double rUYears;
	double angleToPlanet = AngleToPlanetAt(msecsSinceEpoch, rUYears);

	// Change the world transformation matrix for this planetary body.
	tBody.LoadIdentity();

	// Planet origin is at its orbit position.
	tBody.RotateZ(angleToPlanet);								// Rotate the model space to the planet's orbit position.
	tBody.Translate(AuPoint(OrbitRadius(), 0.0, 0.0));			// Translate to the location of this planet relative to its parent.
	tBody.RotateZ(-angleToPlanet);								// Rotate the model space to the planet's orbit position.

	// Apply axial rotation to planet.
	double rotationAngle = CalcAngleOfRotation(msecsSinceEpoch);	// Update axis rotation based on real time.
	tBody.RotateZ(rotationAngle);
	if(IsInAsteroidBelt())
	{
		// Planetoids also rotate on one other random axis.
		if(spinAxis.IsZero())
			CalcSpinAxis(spinAxis);

		double rUDays = rUYears * DaysPerYear();					// How many days have passed.

		// Modify the number of days by the rotation speed factor.
		rUDays *= RotationSpeedFactor() / 2;

		//rUDays *= 180;	// Really fast day/night cycles for debugging.

		// Calculate the orbit angle from the fractional day that we're in.
		double rFracDays = rUDays - (int)rUDays;
		spinAngle = rFracDays * PI*2.0 * DirectionOfRotation();	// Current rotation angle of this body.

		tBody.RotateAxis(spinAngle, spinAxis);
	}
	else
		tBody.RotateX(AxialTilt());

	return rotationAngle;
}

void DaWorldGlobe::CalcSpinAxis(AuPoint& spinAxis) const
{
	AuDice dice(GenSeed());
	spinAxis.x = dice.Roll(1,2001,-1001);	// Generate a random number from -1000 to 1000.
	spinAxis.y = dice.Roll(1,2001,-1001);	// Generate a random number from -1000 to 1000.
	spinAxis.z = dice.Roll(1,2001,-1001);	// Generate a random number from -1000 to 1000.
	spinAxis.Unit();
}

AuPoint DaWorldGlobe::PredictLocation(const AuPoint& loc, double secondsFromNow) const
{
	Q_UNUSED(loc);

	// Determine my transform at the future time.
	AuMatrix4x4 tFuture;
	AuPoint spinAxis;
	double spinAngle;
	CalcTransform(tFuture, spinAxis, spinAngle, g_Au.CoordinatedTime().MSecsSinceEpoch() + secondsFromNow*1000);

	AuPoint fuLoc = tFuture.Translation();					// Future loc relative to my parent.
	fuLoc = Transform().UnProject(fuLoc);					// Future loc relative to me.
	//double interceptDist = FeetPerMoonOrbit() * 1.8;		// Range will get even a human pilot to enter my zone.
	//if(fuLoc.Length() > interceptDist)
		//fuLoc.Unit(interceptDist);							// Aim point is at extreme leading edge of my orbiting zone.
	return fuLoc;
}

double DaWorldGlobe::ZoneRadius() const
{
	// Return my zone radius if it has already been calculated.
	m_GlobeLock.lockForRead();
	double zr = m_ZoneRadius;
	m_GlobeLock.unlock();
	if(zr != 0)
		return zr;	// Zone radius already calculated.

	// Calculate my zone radius.
	if(IsSatellite())
	{
		// This body orbits another body.
		if(CanSizeOrbitGlobe())
			zr = FeetPerMoonOrbit()/2;		// This is a moon or the smallest titan, which has the smallest domain.
		else
			zr = FeetPerMoonOrbit()*3/2;	// Titans always claim three lunar orbits.
	}
	else if(CanSizeOrbitGlobe())
		zr = FeetPerMoonOrbit()*2;			// This is a planetoid, which has a small domain.
	else
		zr = FeetPerOrbit()/2;				// This body orbits a star so it controls a larger region of space.

	// Store my calculated zone radius.
	m_GlobeLock.lockForWrite();
	m_ZoneRadius = zr;
	m_GlobeLock.unlock();
	return zr;
}

void DaWorldGlobe::SetFogOfWar(const AuFogOfWar& fow)
{
	m_GlobeLock.lockForWrite();
	delete m_FogOfWar;
	m_FogOfWar = new AuFogOfWar(fow);
	m_GlobeLock.unlock();
}

void DaWorldGlobe::Explore(const AuId& avatarId, quint32 empireId, const AuPoint& seaLevelLoc, double radius)
{
	m_GlobeLock.lockForRead();
	bool needsInit = m_FogOfWar->NeedsInit(avatarId, empireId);
	m_GlobeLock.unlock();
	if(needsInit)
	{
		// Init fog of war locations.
		double radius = GlobeRadius();
		double circ = PI * radius * 2;	// circumference
		quint16 equatorSteps = circ / (AuFogOfWarData::Radius() * 1.5);
		AuScFaceList faces;
		faces.MakeSphereUniform(AuPoint(0,0), radius, equatorSteps, 1, AuMatrix4x4());
		AuPointArray verts;
		faces.VertexLocations(verts);	// All vertices including overlaps.
		AuPointArray uniqueVerts;
		for(AuPointArray::const_iterator vi = verts.cbegin(); vi != verts.cend(); vi++)
			uniqueVerts.AddIfUnique(*vi);
		m_GlobeLock.lockForWrite();
		m_FogOfWar->Init(avatarId, empireId, uniqueVerts);
	}
	else
		m_GlobeLock.lockForWrite();
	bool chg = m_FogOfWar->Explore(avatarId, empireId, seaLevelLoc, radius);
	m_GlobeLock.unlock();
	if(chg)
		SetModified();
}

void DaWorldGlobe::ExploreAll(const AuId& avatarId, quint32 empireId)
{
	m_GlobeLock.lockForWrite();
	bool chg = m_FogOfWar->ExploreAll(avatarId, empireId);
	m_GlobeLock.unlock();
	if(chg)
		SetModified();
}

void DaWorldGlobe::EmpireDeleted(quint32 empireId)
{
	m_GlobeLock.lockForWrite();
	bool chg = m_FogOfWar->EmpireDeleted(empireId);
	m_GlobeLock.unlock();
	if(chg)
		SetModified();
}

bool DaWorldGlobe::FogOfWar(const AuId& avatarId, quint32 empireId, AuFogOfWarData& fow) const
{
	m_GlobeLock.lockForRead();
	m_FogOfWar->GetData(avatarId, empireId, fow);
	m_GlobeLock.unlock();
	return true;
}

bool DaWorldGlobe::FogOfWarTest(const AuId& avatarId, quint32 empireId, const AuGlobeLL& ll) const
{
	AuPoint loc = LocOfLL(ll);
	m_GlobeLock.lockForRead();
	bool isExplored = m_FogOfWar->IsExplored(avatarId, empireId, loc);
	m_GlobeLock.unlock();
	return isExplored;
}

const QImage* DaWorldGlobe::SurfaceImage() const
{
	// Return the current surface map, if we have created one.
	if(m_Surface && m_Surface != (QImage*)-1)
		return m_Surface;

	// If the map has not been created, trigger creation of it now. We can't do it right now because we must wait until a
	// GL context is current.
	if(!m_Surface)
		m_Surface = (QImage*)-1;
	return 0;
}

double DaWorldGlobe::SurfaceImageHeight() const
{
	return GlobeRadius() * PI;	// 1/2 circumference
}

GLuint DaWorldGlobe::SurfaceTexture() const
{
	if(m_glTexNearSurface)
		return m_glTexNearSurface;
	else
		return m_glTexFarSurface;
}


static const double s_SpawnRingFt[3] = {1000., 2500., 5000.};
static const int s_SpawnRingNeed[3] = {16, 15, 13};
static const int s_SpawnRingNeedLoose[3] = {15, 13, 10};
static const int s_SpawnTreeVeg = 45;
static const double s_SpawnTreeFt = 600.;

static AuGlobeLL SpawnOffset(const AuGlobeLL& ll, double radius, double ft, double ang)
{
	double d = ft/radius;
	double cl = MAX(cos(ll.Latitude()), .05);
	return AuGlobeLL(remainder(ll.Longitude() + d*cos(ang)/cl, PI*2), MAX(MIN(PI/2, ll.Latitude() + d*sin(ang)), -PI/2));
}

bool DaWorldGlobe::SpawnLandmassOk(const AuGlobeLL& ll, bool strict) const
{
	double radius = GlobeRadius();
	const int* need = strict ? s_SpawnRingNeed : s_SpawnRingNeedLoose;
	for(int r=0; r<3; r++)
	{
		int land = 0;
		for(int k=0; k<16; k++)
		{
			if(SurfaceAltitudeMSL(SpawnOffset(ll, radius, s_SpawnRingFt[r], k*PI/8 + r*.2)) > 0)
				land++;
			else if(land + (15 - k) < need[r])
				return false;
		}
		if(land < need[r])
			return false;
	}
	return true;
}

double DaWorldGlobe::SpawnVegetationDistance(const AuGlobeLL& ll, double maxFt, int minVeg) const
{
	double radius = GlobeRadius();
	int rings = MAX((int)ceil(maxFt/150.), 1);
	for(int r=0; r<=rings; r++)
	{
		double ft = r == 0 ? 0. : maxFt*r/rings;
		int n = r == 0 ? 1 : 12;
		for(int k=0; k<n; k++)
		{
			const AuGlobeLL p = r == 0 ? ll : SpawnOffset(ll, radius, ft, k*PI/6 + r*.3);
			float alt = (float)TerrainAltitudeMSL(p);
			if(alt <= 0)
				continue;
			if(VegetationAt(p, alt, 0, IsIrrigated(p)) >= minVeg)
				return ft;
		}
	}
	return -1;
}

bool DaWorldGlobe::FindSpawnSite(AuDice& dice, bool wantLight, AuGlobeLL& out, int* stage) const
{
	float lightLevel;
	if(OrbitZone() == OZONE_Penumbral)
		lightLevel = .05f;
	else if(OrbitZone() == OZONE_Frigid)
		lightLevel = .2f;
	else if(OrbitZone() == OZONE_Outer)
		lightLevel = .4f;
	else if(OrbitZone() == OZONE_Habitable)
		lightLevel = .65f;
	else if(OrbitZone() == OZONE_Inner)
		lightLevel = .7f;
	else
		lightLevel = .8f;
	bool flora = AverageFoliage() > 0;
	double sinPolar = sin(MAX(MIN(PI/2, (double)PolarLatitude()), .1));
	static const int tries[6] = {400, 1500, 1500, 800, 800, 800};
	for(int st=0; st<6; st++)
	{
		if(st == 0 && !wantLight)
			continue;
		if(st <= 3 && !flora)
			continue;
		for(int t=0; t<tries[st]; t++)
		{
			double u = (double)dice.Random()/4294967296.;
			double v = (double)dice.Random()/4294967296.;
			const AuGlobeLL ll(PI*(2*v - 1), asin(sinPolar*(2*u - 1)));
			if(SurfaceAltitudeMSL(ll) <= 0)
				continue;
			if(st == 0 && QuerySunlight(LocOfLL(ll, (float)SurfaceAltitudeMSL(ll))) < lightLevel)
				continue;
			if(st <= 2 && SpawnVegetationDistance(ll, s_SpawnTreeFt, s_SpawnTreeVeg) < 0)
				continue;
			if(st == 3 && SpawnVegetationDistance(ll, 2500., 1) < 0)
				continue;
			if(!SpawnLandmassOk(ll, st <= 1 || st == 5))
				continue;
			out = ll;
			if(stage)
				*stage = st;
			return true;
		}
	}
	return false;
}

AuPoint DaWorldGlobe::RandomAvatarLocation() const
{
	AuGlobeLL ll;
	int stage = -1;
	if(FindSpawnSite(g_Au.Dice(), true, ll, &stage))
	{
		if(g_Au.m_LogMessages & LOG_Spawn)
			qDebug() << "DaWorldGlobe::RandomAvatarLocation" << Id() << Name() << "spawn site stage" << stage << ll.ToString();
		return LocOfLL(ll, (float)SurfaceAltitudeMSL(ll));
	}
	return DaWorldLL::RandomAvatarLocation();
}
