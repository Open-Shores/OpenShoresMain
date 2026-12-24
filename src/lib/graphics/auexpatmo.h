// Copyright (c) 2026 OpenShores

#ifndef AuExpAtmo_H
#define AuExpAtmo_H

#include "auglsl.h"
#include "aumatrix4x4.h"
#include "aupoint.h"

class AuGLEffects;

struct AuExpAtmWorld
{
	double								seaRadius;
	double								atmRadius;
	int									densityByte;
	int									atmType;
	bool								giant;
	bool								frigid;
	bool								inferno;
	float								air[3];
	float								aurora;
	float								auroraColor[3];
	quint32								key;

	AuExpAtmWorld()
	{
		aurora = 0;
		key = 0;
		auroraColor[0] = auroraColor[1] = auroraColor[2] = 0;
	}
};

struct AuExpAtmView
{
	AuPoint								eye;
	AuPoint								camF;
	AuPoint								camR;
	AuPoint								camU;
	float								tanHalf[2];
	float								depthP[2];
	GLuint								texDepth;
	GLuint								texScene;
	int									viewH;
	int									viewW;
	bool								scissor;
	int									rect[4];
	int									viewX;
	int									viewY;
};

class AUGL_DLL AuExpAtmo
{
public:
	static bool Ready(AuGLEffects& re);
	static bool AirActive();
	static double ProxyRadius(const AuExpAtmWorld& w, double eyeDistance, float tanHalfY, int viewH);
	static bool Draw(AuGLEffects& re, const AuExpAtmWorld& w, const AuExpAtmView& v, const AuMatrix4x4& model, bool half);
	static GLuint Transmittance(AuGLEffects& re, const AuExpAtmWorld& w, float& topR);
	static quint32 EyeWorld();
	static bool EyeGround(float* up, float* zen);
	static bool EyeRing();
	static void SetRingGround(AuGLEffects& re, const AuExpAtmWorld* w, const float* up);
	static void SetSkyBodies(bool eyeFound, const AuPoint& eyeCenter, int moonCount, const float* moons);
	static bool SunRefraction(const AuPoint& sun, double radius, AuMatrix4x4& m);
};

#endif
