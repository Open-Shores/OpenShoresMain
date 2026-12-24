// Copyright (c) 2026 OpenShores

#include "auexpatmo.h"
#include "auexppost.h"
#include "auexpprogram.h"
#include "auexpsky.h"
#include "augleffects.h"
#include <QByteArray>
#include <QDateTime>
#include <QDebug>
#include <QElapsedTimer>
#include <QHash>
#include <math.h>
#include <string.h>

void AuGLSLHoldSource(bool hold);

namespace
{
const int ExpAtmLutCap = 32;
const float ExpAtmTaper = .15f;

struct ExpAtmParams
{
	float								topR;
	float								scaleH;
	float								mieH;
	float								rayleigh[3];
	float								mie[3];
	float								absorb[3];
	float								haze[3];
	float								hazeH;
	float								hazeG;
	float								mieG;
	float								groundAlbedo;
	float								taper;
};

struct ExpAtmLut
{
	GLuint								trans;
	GLuint								ms;
	qint64								used;
	float								zen[3];
	bool								zenReady;
};

struct ExpAtmState
{
	ExpAtmState()
	{
		built = false;
		failed = false;
		vao = 0;
		fbo = 0;
		lowFbo = lowL = lowT = 0;
		lowW = lowH = 0;
		insideValid = false;
		clock.start();
	}

	bool								built;
	bool								failed;
	AuExpProgram						trans;
	AuExpProgram						ms;
	AuExpProgram						atmo;
	AuExpProgram						comp;
	GLuint								vao;
	GLuint								fbo;
	GLuint								lowFbo;
	GLuint								lowL;
	GLuint								lowT;
	int									lowW;
	int									lowH;
	QHash<QByteArray, ExpAtmLut>		luts;
	QElapsedTimer						clock;
	QElapsedTimer						insideAt;
	bool								insideValid;
};

ExpAtmState& ExpAtm()
{
	static ExpAtmState s;
	return s;
}

struct ExpEyeSky
{
	ExpEyeSky()
	{
		key = 0;
		R = H = k = 0.;
		centerValid = false;
		moonCount = 0;
		frame = -1;
		zen[0] = zen[1] = zen[2] = 1.f;
	}

	quint32								key;
	double								R;
	double								H;
	double								k;
	bool								centerValid;
	AuPoint								center;
	int									moonCount;
	float								moons[20];
	int									frame;
	float								zen[3];
};

ExpEyeSky& ExpEye()
{
	static ExpEyeSky e;
	return e;
}

struct ExpRingSky
{
	ExpRingSky()
	{
		frame = -1;
		up[0] = up[1] = 0.f;
		up[2] = 1.f;
		zen[0] = zen[1] = zen[2] = 1.f;
	}

	int									frame;
	float								up[3];
	float								zen[3];
};

ExpRingSky& ExpRing()
{
	static ExpRingSky r;
	return r;
}

void ExpTrueDir(const ExpEyeSky& e, const double* d, double* t)
{
	const AuPoint& c = e.center;
	double tca = c.x*d[0] + c.y*d[1] + c.z*d[2];
	double cp[3] = { d[0]*tca - c.x, d[1]*tca - c.y, d[2]*tca - c.z };
	double b = sqrt(cp[0]*cp[0] + cp[1]*cp[1] + cp[2]*cp[2]);
	double lh = sqrt(2.*e.R*e.H);
	double hEye = c.Length() - e.R;
	double delta;
	if(tca > 0.)
		delta = exp(-MAX(0., b - e.R)/e.H)*(1. - .5*exp(-tca/lh));
	else
		delta = exp(-MAX(0., hEye)/e.H)*.5*exp(tca/lh);
	double bend = b > .001*e.R ? MIN(delta*e.k, .25)/b : 0.;
	double l = 0.;
	for(int i=0; i<3; i++)
	{
		t[i] = d[i] - cp[i]*bend;
		l += t[i]*t[i];
	}
	l = sqrt(MAX(1e-30, l));
	for(int i=0; i<3; i++)
		t[i] /= l;
}

void ExpSeenDir(const ExpEyeSky& e, const double* s, double* a)
{
	double t[3];
	for(int i=0; i<3; i++)
		a[i] = s[i];
	for(int n=0; n<6; n++)
	{
		ExpTrueDir(e, a, t);
		double l = 0.;
		for(int i=0; i<3; i++)
		{
			a[i] += s[i] - t[i];
			l += a[i]*a[i];
		}
		l = sqrt(MAX(1e-30, l));
		for(int i=0; i<3; i++)
			a[i] /= l;
	}
}

void ExpAtmMake(const AuExpAtmWorld& w, ExpAtmParams& g)
{
	float tauR[3] = { .053f, .124f, .305f }, tauA[3] = { .009f, .026f, .0012f };
	float tauM = .035f, gM = .76f;
	if(w.atmType == 1)
	{
		for(int i=0; i<3; i++)
			tauR[i] *= .8f;
		tauM = .22f;
		tauA[0] = .05f, tauA[1] = .11f, tauA[2] = .26f;
		gM = .7f;
	}
	else if(w.atmType == 2)
	{
		for(int i=0; i<3; i++)
			tauR[i] *= .9f;
		tauM = .1f;
		tauA[0] = .2f, tauA[1] = .03f, tauA[2] = .12f;
	}
	else if(w.atmType == 3)
	{
		for(int i=0; i<3; i++)
			tauR[i] *= .6f;
		tauM = .18f;
		tauA[0] = .03f, tauA[1] = .12f, tauA[2] = .45f;
		gM = .66f;
	}
	else if(w.atmType == 4)
	{
		for(int i=0; i<3; i++)
			tauR[i] *= .7f;
		tauM = .35f;
		tauA[0] = .08f, tauA[1] = .3f, tauA[2] = .05f;
	}
	float lum = MAX(.299f*w.air[0] + .587f*w.air[1] + .114f*w.air[2], .05f);
	float dens = w.densityByte/50.f;
	g.scaleH = w.giant ? .012f : .03f;
	g.mieH = w.giant ? .006f : .008f;
	g.topR = 1.f + g.scaleH*6.5f;
	g.taper = ExpAtmTaper;
	bool fall = !w.giant;
	if(fall)
	{
		g.scaleH = .022f;
		g.mieH = .006f;
	}
	g.mieG = gM;
	g.hazeG = .6f;
	bool tint = true;
	if(w.giant)
	{
		tauR[0] = .03f, tauR[1] = .07f, tauR[2] = .16f;
		tauM = .08f;
		tauA[0] = 0.f, tauA[1] = .01f, tauA[2] = .03f;
		tint = false;
	}
	else if(w.inferno)
	{
		tauR[0] = .004f, tauR[1] = .006f, tauR[2] = .01f;
		tauM = .05f;
		tauA[0] = .01f, tauA[1] = .05f, tauA[2] = .12f;
		tint = false;
	}
	float tn[3];
	for(int i=0; i<3; i++)
		tn[i] = tint ? powf(MAX(.02f, w.air[i])/lum, 1.5f) : 1.f;
	if(w.frigid && !w.giant)
	{
		for(int i=0; i<3; i++)
		{
			tauR[i] *= .55f;
			tauA[i] *= .4f;
			tn[i] = .6f + tn[i]*.4f;
		}
		tauM = .018f;
	}
	for(int i=0; i<3; i++)
	{
		g.rayleigh[i] = tauR[i]*tn[i]*dens/g.scaleH;
		g.mie[i] = tauM*dens/g.mieH*sqrtf(tn[i]);
		g.absorb[i] = tauA[i]*dens/(g.scaleH*2.f);
		g.haze[i] = 0.f;
	}
	g.hazeH = .1f;
	if(!w.giant)
	{
		g.topR = (float)(w.atmRadius/MAX(1., w.seaRadius));
		g.hazeH = fall ? .012f : (g.topR - 1.f)*.22f;
		float gameDensity = MAX(MIN(3.f, w.densityByte/40.f), .15f);
		float tauV = .35f*.85f*.2f*gameDensity*.62f;
		float ray[3];
		for(int i=0; i<3; i++)
			ray[i] = tauR[i]*tn[i];
		float avg = MAX(.0001f, (ray[0] + ray[1] + ray[2])/3.f);
		for(int i=0; i<3; i++)
			g.haze[i] = (ray[i]/avg*.5f + .5f)*tauV/g.hazeH;
	}
	g.groundAlbedo = w.giant ? .4f : w.frigid ? .5f : w.inferno ? .12f : .3f;
	g.topR = MAX(1.f + g.scaleH*.5f, g.topR);
}

void ExpAtmUniforms(AuExpProgram& p, const ExpAtmParams& g)
{
	p.U1f("atmTop", g.topR);
	p.U1f("atmHR", g.scaleH);
	p.U1f("atmHM", g.mieH);
	p.U3f("betaR", g.rayleigh[0], g.rayleigh[1], g.rayleigh[2]);
	p.U3f("betaM", g.mie[0], g.mie[1], g.mie[2]);
	p.U3f("betaMext", g.mie[0]/.9f, g.mie[1]/.9f, g.mie[2]/.9f);
	p.U3f("betaA", g.absorb[0], g.absorb[1], g.absorb[2]);
	p.U3f("betaH", g.haze[0], g.haze[1], g.haze[2]);
	p.U1f("atmHH", g.hazeH);
	p.U1f("atmTaper", g.taper);
	p.U1f("hazeG", g.hazeG);
	p.U1f("mieG", g.mieG);
	p.U1f("groundAlbedo", g.groundAlbedo);
}

GLuint ExpAtmTexture(AuGLEffects& re, int w, int h)
{
	GLuint t = 0;
	re.glGenTextures(1, &t);
	re.glBindTexture(GL_TEXTURE_2D, t);
	re.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_FLOAT, 0);
	re.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	re.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	re.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	re.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	return t;
}

void ExpAtmReadZen(AuGLEffects& re, ExpAtmLut& lut)
{
	GLint pack = 0, skipX = 0, skipY = 0;
	re.glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pack);
	re.glGetIntegerv(GL_PACK_SKIP_PIXELS, &skipX);
	re.glGetIntegerv(GL_PACK_SKIP_ROWS, &skipY);
	re.glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
	re.glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
	re.glPixelStorei(GL_PACK_SKIP_ROWS, 0);
	float zen[4] = { 1.f, 1.f, 1.f, 1.f };
	re.glReadPixels(0, 0, 1, 1, GL_RGBA, GL_FLOAT, zen);
	re.glPixelStorei(GL_PACK_SKIP_PIXELS, skipX);
	re.glPixelStorei(GL_PACK_SKIP_ROWS, skipY);
	re.glBindBuffer(GL_PIXEL_PACK_BUFFER, (GLuint)pack);
	for(int c=0; c<3; c++)
		lut.zen[c] = zen[c] >= 0.f && zen[c] <= 1.f ? zen[c] : 1.f;
	lut.zenReady = true;
}

bool ExpAtmLuts(AuGLEffects& re, const ExpAtmParams& g, ExpAtmLut& out, bool needZen)
{
	ExpAtmState& s = ExpAtm();
	QByteArray key((const char*)&g, (int)sizeof(g));
	QHash<QByteArray, ExpAtmLut>::iterator it = s.luts.find(key);
	if(it != s.luts.end())
	{
		if(needZen && !it->zenReady)
		{
			GLint prev = 0;
			re.glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prev);
			re.glBindFramebuffer(GL_READ_FRAMEBUFFER, s.fbo);
			re.glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, it->trans, 0);
			ExpAtmReadZen(re, *it);
			re.glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
			re.glBindFramebuffer(GL_READ_FRAMEBUFFER, prev);
		}
		it->used = s.clock.elapsed();
		out = *it;
		return true;
	}
	if(s.luts.size() >= ExpAtmLutCap)
	{
		QHash<QByteArray, ExpAtmLut>::iterator oldest = s.luts.begin();
		for(QHash<QByteArray, ExpAtmLut>::iterator i=s.luts.begin(); i!=s.luts.end(); ++i)
			if(i->used < oldest->used)
				oldest = i;
		re.glDeleteTextures(1, &oldest->trans);
		re.glDeleteTextures(1, &oldest->ms);
		s.luts.erase(oldest);
	}
	GLint fbo = 0, viewport[4] = { 0, 0, 0, 0 }, program = 0, vao = 0, tex0 = 0, activeTex = 0;
	re.glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fbo);
	re.glGetIntegerv(GL_VIEWPORT, viewport);
	re.glGetIntegerv(GL_CURRENT_PROGRAM, &program);
	re.glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
	re.glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTex);
	re.glActiveTexture(GL_TEXTURE0);
	re.glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex0);
	GLboolean blend = re.glIsEnabled(GL_BLEND);
	GLboolean scissor = re.glIsEnabled(GL_SCISSOR_TEST);
	GLboolean depthTest = re.glIsEnabled(GL_DEPTH_TEST);
	GLboolean cull = re.glIsEnabled(GL_CULL_FACE);
	GLboolean colorMask[4] = { GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE };
	re.glGetBooleanv(GL_COLOR_WRITEMASK, colorMask);
	while(re.glGetError() != GL_NO_ERROR)
		;
	ExpAtmLut lut = {};
	lut.trans = ExpAtmTexture(re, 256, 64);
	lut.ms = ExpAtmTexture(re, 32, 32);
	lut.used = s.clock.elapsed();
	re.glDisable(GL_BLEND);
	re.glDisable(GL_SCISSOR_TEST);
	re.glDisable(GL_DEPTH_TEST);
	re.glDisable(GL_CULL_FACE);
	re.glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	re.glBindVertexArray(s.vao);
	re.glBindFramebuffer(GL_FRAMEBUFFER, s.fbo);
	re.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, lut.trans, 0);
	re.glViewport(0, 0, 256, 64);
	s.trans.Use();
	ExpAtmUniforms(s.trans, g);
	re.glDrawArrays(GL_TRIANGLES, 0, 3);
	if(needZen)
		ExpAtmReadZen(re, lut);
	re.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, lut.ms, 0);
	re.glViewport(0, 0, 32, 32);
	re.glBindTexture(GL_TEXTURE_2D, lut.trans);
	s.ms.Use();
	ExpAtmUniforms(s.ms, g);
	s.ms.U1i("texTrans", 0);
	re.glDrawArrays(GL_TRIANGLES, 0, 3);
	re.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
	bool ok = re.glGetError() == GL_NO_ERROR;
	re.glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	re.glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
	re.glBindTexture(GL_TEXTURE_2D, tex0);
	re.glActiveTexture(activeTex);
	re.glBindVertexArray(vao);
	re.glUseProgram(program);
	if(blend)
		re.glEnable(GL_BLEND);
	if(scissor)
		re.glEnable(GL_SCISSOR_TEST);
	if(depthTest)
		re.glEnable(GL_DEPTH_TEST);
	if(cull)
		re.glEnable(GL_CULL_FACE);
	re.glColorMask(colorMask[0], colorMask[1], colorMask[2], colorMask[3]);
	if(!ok)
	{
		re.glDeleteTextures(1, &lut.trans);
		re.glDeleteTextures(1, &lut.ms);
		if(!s.failed)
			qWarning() << "ExpAtmLuts FAILED";
		s.failed = true;
		return false;
	}
	s.luts.insert(key, lut);
	out = lut;
	return true;
}
}

bool AuExpAtmo::Ready(AuGLEffects& re)
{
	ExpAtmState& s = ExpAtm();
	if(s.failed)
		return false;
	if(s.built)
		return true;
	s.built = true;
	while(re.glGetError() != GL_NO_ERROR)
		;
	GLint program = 0;
	re.glGetIntegerv(GL_CURRENT_PROGRAM, &program);
	QString why;
	AuGLSLHoldSource(true);
	bool ok = s.trans.Build(re, "VolCloudQuad.v", "ExpAtmTrans.f", 0, 0, why)
			&& s.ms.Build(re, "VolCloudQuad.v", "ExpAtmMs.f", 0, 0, why)
			&& s.atmo.Build(re, "VolCloudQuad.v", "ExpAtmo.f", 0, 0, why)
			&& s.comp.Build(re, "VolCloudQuad.v", "ExpAtmComp.f", 0, 0, why);
	AuGLSLHoldSource(false);
	if(ok)
	{
		re.glGenVertexArrays(1, &s.vao);
		re.glGenFramebuffers(1, &s.fbo);
		if(!s.vao || !s.fbo || re.glGetError() != GL_NO_ERROR)
		{
			why = "no objects";
			ok = false;
		}
	}
	re.glUseProgram(program);
	if(!ok)
	{
		qWarning() << "AuExpAtmo::Ready FAILED" << why;
		s.failed = true;
	}
	return ok;
}

bool AuExpAtmo::AirActive()
{
	const ExpAtmState& s = ExpAtm();
	return s.built && !s.failed && s.insideValid && s.insideAt.elapsed() < 250;
}

quint32 AuExpAtmo::EyeWorld()
{
	return AirActive() ? ExpEye().key : 0;
}

bool AuExpAtmo::EyeRing()
{
	return !AirActive() && ExpRing().frame == AuExpPost::FrameNo();
}

void AuExpAtmo::SetRingGround(AuGLEffects& re, const AuExpAtmWorld* w, const float* up)
{
	ExpRingSky& r = ExpRing();
	r.frame = -1;
	if(!w || !up || !Ready(re))
		return;
	ExpAtmParams g;
	memset(&g, 0, sizeof(g));
	ExpAtmMake(*w, g);
	ExpAtmLut lut;
	if(!ExpAtmLuts(re, g, lut, true))
		return;
	for(int c=0; c<3; c++)
	{
		r.up[c] = up[c];
		r.zen[c] = lut.zen[c];
	}
	r.frame = AuExpPost::FrameNo();
}

bool AuExpAtmo::EyeGround(float* up, float* zen)
{
	const ExpEyeSky& e = ExpEye();
	double d = e.center.Length();
	if(EyeRing())
	{
		const ExpRingSky& r = ExpRing();
		for(int c=0; c<3; c++)
		{
			up[c] = r.up[c];
			zen[c] = r.zen[c];
		}
		return true;
	}
	if(!AirActive() || !e.centerValid || e.frame != AuExpPost::FrameNo() || !(d > 0.))
		return false;
	up[0] = (float)(-e.center.x/d);
	up[1] = (float)(-e.center.y/d);
	up[2] = (float)(-e.center.z/d);
	for(int c=0; c<3; c++)
		zen[c] = e.zen[c];
	return true;
}

void AuExpAtmo::SetSkyBodies(bool eyeFound, const AuPoint& eyeCenter, int moonCount, const float* moons)
{
	ExpEyeSky& e = ExpEye();
	e.frame = AuExpPost::FrameNo();
	e.centerValid = eyeFound;
	e.center = eyeCenter;
	e.moonCount = MAX(MIN(4, moonCount), 0);
	for(int i=0; i<e.moonCount*5; i++)
		e.moons[i] = moons[i];
}

bool AuExpAtmo::SunRefraction(const AuPoint& sun, double radius, AuMatrix4x4& m)
{
	const ExpEyeSky& e = ExpEye();
	if(!e.centerValid || e.frame != AuExpPost::FrameNo() || !(e.k > 0.) || !(e.H > 0.) || !AirActive())
		return false;
	double cd = e.center.Length(), dist = sun.Length();
	if(!(cd > 0.) || !(dist > radius))
		return false;
	double up[3] = { -e.center.x/cd, -e.center.y/cd, -e.center.z/cd };
	double s[3] = { sun.x/dist, sun.y/dist, sun.z/dist };
	double us = up[0]*s[0] + up[1]*s[1] + up[2]*s[2];
	double v[3] = { up[0] - s[0]*us, up[1] - s[1]*us, up[2] - s[2]*us };
	double vl = sqrt(v[0]*v[0] + v[1]*v[1] + v[2]*v[2]);
	if(vl < .000001)
		return false;
	for(int i=0; i<3; i++)
		v[i] /= vl;
	double a = asin(MIN(radius/dist, 1.));
	if(!(a > .000000000001))
		return false;
	double top[3] = { s[0]*cos(a) + v[0]*sin(a), s[1]*cos(a) + v[1]*sin(a), s[2]*cos(a) + v[2]*sin(a) };
	double bot[3] = { s[0]*cos(a) - v[0]*sin(a), s[1]*cos(a) - v[1]*sin(a), s[2]*cos(a) - v[2]*sin(a) };
	double ac[3], at[3], ab[3];
	ExpSeenDir(e, s, ac);
	ExpSeenDir(e, top, at);
	ExpSeenDir(e, bot, ab);
	double shift = atan2(ac[0]*v[0] + ac[1]*v[1] + ac[2]*v[2], ac[0]*s[0] + ac[1]*s[1] + ac[2]*s[2]);
	double eT = atan2(at[0]*v[0] + at[1]*v[1] + at[2]*v[2], at[0]*s[0] + at[1]*s[1] + at[2]*s[2]);
	double eB = atan2(ab[0]*v[0] + ab[1]*v[1] + ab[2]*v[2], ab[0]*s[0] + ab[1]*s[1] + ab[2]*s[2]);
	double squash = MAX(MIN(1., (eT - eB)/(2.*a)), .05);
	if(fabs(shift) < .000000001 && fabs(squash - 1.) < .000001)
		return false;
	double cs = cos(shift), sn = sin(shift);
	double c2[3] = { (s[0]*cs + v[0]*sn)*dist, (s[1]*cs + v[1]*sn)*dist, (s[2]*cs + v[2]*sn)*dist };
	double w[3] = { v[0]*cs - s[0]*sn, v[1]*cs - s[1]*sn, v[2]*cs - s[2]*sn };
	double sc[3] = { sun.x, sun.y, sun.z };
	double M[16];
	for(int c=0; c<3; c++)
	{
		for(int r=0; r<3; r++)
			M[c*4 + r] = (r == c ? 1. : 0.) + (squash - 1.)*w[r]*w[c];
		M[c*4 + 3] = 0.;
	}
	for(int r=0; r<3; r++)
		M[12 + r] = c2[r] - (M[r]*sc[0] + M[4 + r]*sc[1] + M[8 + r]*sc[2]);
	M[15] = 1.;
	m = AuMatrix4x4(M)*m;
	return true;
}

double AuExpAtmo::ProxyRadius(const AuExpAtmWorld& w, double eyeDistance, float tanHalfY, int viewH)
{
	double R = MAX(1., w.seaRadius);
	double topR = MAX(1.001, w.atmRadius/R);
	double pxR = 2.*tanHalfY/MAX(1, viewH)*eyeDistance/R;
	return R*(1. + MAX(pxR, topR - 1.))*1.003;
}

GLuint AuExpAtmo::Transmittance(AuGLEffects& re, const AuExpAtmWorld& w, float& topR)
{
	if(!Ready(re))
		return 0;
	ExpAtmParams g;
	memset(&g, 0, sizeof(g));
	ExpAtmMake(w, g);
	ExpAtmLut lut;
	if(!ExpAtmLuts(re, g, lut, false))
		return 0;
	topR = g.topR;
	return lut.trans;
}

static bool ExpAtmMayEclipse(const AuPoint& body, double radius, double air, const float* suns, const float* radii,
		int count)
{
	double d = body.Length();
	if(d <= air + radius)
		return true;
	double ab = asin((air + radius)/d);
	for(int i=0; i<count; i++)
	{
		const float* v = suns + 3*i;
		AuPoint sun(v[0], v[1], v[2]);
		double ds = sun.Length();
		if(ds <= air + radii[i])
			return true;
		double cone = ab + asin((air + radii[i])/ds) + .002;
		double cosine = (body.x*sun.x + body.y*sun.y + body.z*sun.z)/(d*ds);
		if(cone >= 3.14159265 || !(cosine < cos(cone)))
			return true;
	}
	return false;
}

bool AuExpAtmo::Draw(AuGLEffects& re, const AuExpAtmWorld& w, const AuExpAtmView& v, const AuMatrix4x4& model, bool half)
{
	ExpAtmState& s = ExpAtm();
	if(!Ready(re))
		return false;
	ExpAtmParams g;
	memset(&g, 0, sizeof(g));
	ExpAtmMake(w, g);
	ExpAtmLut lut;
	if(!ExpAtmLuts(re, g, lut, v.eye.Length() < w.atmRadius))
		return false;
	double R = MAX(1., w.seaRadius);
	double eyeDist = v.eye.Length()/R;
	float pxR = (float)(2.*v.tanHalf[1]/MAX(1, v.viewH)*eyeDist);
	float limbW = MAX(pxR, g.topR - 1.f);

	float sunPos[9] = { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, sunE[9] = { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, sunRad[3] = { 0, 0, 0 };
	int sunCount = 0;
	for(int i=0; i<MAX_SUNS && sunCount < 3; i++)
	{
		const AuGLSun& sun = re.Sun(i);
		if(!sun.m_Enabled || !(sun.m_Attenuation > 0.))
			continue;
		double d = sqrt((double)sun.m_LocX*sun.m_LocX + (double)sun.m_LocY*sun.m_LocY + (double)sun.m_LocZ*sun.m_LocZ);
		if(!(d > 0.))
			continue;
		double k = MIN(1./MAX(1e-30, (double)sun.m_Attenuation*d*d), 1.2);
		AuPoint p = model.UnProject(sun.m_LocX, sun.m_LocY, sun.m_LocZ);
		sunPos[sunCount*3] = (float)p.x;
		sunPos[sunCount*3 + 1] = (float)p.y;
		sunPos[sunCount*3 + 2] = (float)p.z;
		sunE[sunCount*3] = (float)(sun.m_ColorR*k);
		sunE[sunCount*3 + 1] = (float)(sun.m_ColorG*k);
		sunE[sunCount*3 + 2] = (float)(sun.m_ColorB*k);
		sunRad[sunCount] = sun.m_DiskRadius;
		sunCount++;
	}

	GLint program = 0, activeTex = 0, vao = 0, tex[4] = { 0, 0, 0, 0 };
	GLenum units[4] = { GL_TEXTURE0, GL_TEXTURE1, GL_TEXTURE7, GL_TEXTURE9 };
	re.glGetIntegerv(GL_CURRENT_PROGRAM, &program);
	re.glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
	re.glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTex);
	for(int i=0; i<4; i++)
	{
		re.glActiveTexture(units[i]);
		re.glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex[i]);
	}
	GLuint bind[4] = { lut.trans, lut.ms, v.texScene, v.texDepth };
	for(int i=0; i<4; i++)
	{
		re.glActiveTexture(units[i]);
		re.glBindTexture(GL_TEXTURE_2D, bind[i]);
	}
	AuExpProgram& p = s.atmo;
	p.Use();
	ExpAtmUniforms(p, g);
	p.U1i("texTrans", 0);
	p.U1i("texMs", 1);
	p.U1i("texScene", 7);
	p.U1i("texDepth", 9);
	p.U3f("eyeL", (float)(v.eye.x/R), (float)(v.eye.y/R), (float)(v.eye.z/R));
	p.U3f("camF", (float)v.camF.x, (float)v.camF.y, (float)v.camF.z);
	p.U3f("camR", (float)v.camR.x, (float)v.camR.y, (float)v.camR.z);
	p.U3f("camU", (float)v.camU.x, (float)v.camU.y, (float)v.camU.z);
	p.U2f("tanHalf", v.tanHalf[0], v.tanHalf[1]);
	p.U2f("depthP", v.depthP[0], v.depthP[1]);
	p.U1f("R", (float)R);
	p.U1i("sunCount", sunCount);
	re.glUniform3fv(p.Loc("sunPosL"), 3, sunPos);
	re.glUniform3fv(p.Loc("sunE"), 3, sunE);
	re.glUniform1fv(p.Loc("sunRad"), 3, sunRad);
	p.U1f("limbW", limbW);
	p.U1i("steps", 12);
	p.U1i("minSteps", 6);
	p.U1f("scatterGain", w.giant ? 1.f : w.inferno ? .8f : 1.f);
	p.U1f("hazeGain", 1.f);
	p.U1f("msGain", w.giant ? 1.f : .5f);
	p.U1i("twilight", 1);
	p.U1f("limbLayers", !w.giant && w.densityByte > 0 && !w.inferno ? 1.f : 0.f);
	p.U1i("minlimbSoft", 1);
	p.U1f("airglowK", !w.giant && w.densityByte > 0 && !w.inferno ? .005f : 0.f);
	p.U2f("airglowR", MIN(1.f + 3.6f*g.scaleH, g.topR - .02f), .2f*g.scaleH);
	p.U1f("auroraK", !w.giant && w.aurora > 0.f ? w.aurora : 0.f);
	p.U3f("auroraCol", w.auroraColor[0], w.auroraColor[1], w.auroraColor[2]);
	p.U1f("auroraT", (float)(QDateTime::currentMSecsSinceEpoch() % 3600000)/1000.f);
	{
		const float* bodies = re.GLSL().ShadowBodies();
		float local[32];
		int count = 0;
		for(int b=0; b<re.GLSL().ShadowBodyCount() && count < 8; b++)
		{
			AuPoint center = model.UnProject(bodies[4*b], bodies[4*b + 1], bodies[4*b + 2]);
			double radius = bodies[4*b + 3];
			if(center.Length() < radius*.5)
				continue;
			if(!ExpAtmMayEclipse(center, radius, R*g.topR, sunPos, sunRad, sunCount))
				continue;
			local[4*count] = (float)center.x;
			local[4*count + 1] = (float)center.y;
			local[4*count + 2] = (float)center.z;
			local[4*count + 3] = (float)radius;
			count++;
		}
		p.U1i("shadowBodyLocalCount", count);
		if(count > 0)
			re.glUniform4fv(p.Loc("shadowBodyLocal"), count, local);
	}
	{
		const ExpEyeSky& e = ExpEye();
		float md[16], ml[4];
		int mc = 0;
		AuPoint el(v.eye.x/R, v.eye.y/R, v.eye.z/R);
		if(e.frame == AuExpPost::FrameNo())
			for(int i=0; i<e.moonCount && mc < 4; i++)
			{
				AuPoint c = model.UnProject(e.moons[5*i], e.moons[5*i + 1], e.moons[5*i + 2]);
				AuPoint to(c.x - v.eye.x, c.y - v.eye.y, c.z - v.eye.z);
				double dist = to.Length(), rad = e.moons[5*i + 3];
				if(!(dist > rad))
					continue;
				AuPoint d(to.x/dist, to.y/dist, to.z/dist);
				double hb = el.x*d.x + el.y*d.y + el.z*d.z, hc = el.Length()*el.Length() - 1.;
				if(hb*hb - hc > 0. && -hb - sqrt(hb*hb - hc) > 0.)
					continue;
				md[4*mc] = (float)d.x;
				md[4*mc + 1] = (float)d.y;
				md[4*mc + 2] = (float)d.z;
				md[4*mc + 3] = (float)asin(rad/dist);
				ml[mc] = e.moons[5*i + 4];
				mc++;
			}
		p.U1i("moonCount", mc);
		if(mc > 0)
		{
			re.glUniform4fv(p.Loc("moonDir"), mc, md);
			re.glUniform1fv(p.Loc("moonLum"), mc, ml);
		}
		float sd[128];
		int sc = el.Length() < g.topR ? AuExpSky::BrightStars(sd, 32) : 0;
		AuPoint o = model.UnProject(0, 0, 0);
		for(int i=0; i<sc; i++)
		{
			AuPoint q = model.UnProject(sd[4*i], sd[4*i + 1], sd[4*i + 2]);
			AuPoint d(q.x - o.x, q.y - o.y, q.z - o.z);
			double l = MAX(1e-30, d.Length());
			sd[4*i] = (float)(d.x/l);
			sd[4*i + 1] = (float)(d.y/l);
			sd[4*i + 2] = (float)(d.z/l);
		}
		p.U1i("starCount", sc);
		if(sc > 0)
			re.glUniform4fv(p.Loc("starDir"), sc, sd);
		p.U1f("pixAng", 2.f*v.tanHalf[1]/MAX(1, v.viewH));
	}
	re.glBindVertexArray(s.vao);
	bool drawn = true;
	if(half)
	{
		int lw = MAX(v.viewW/2, 1), lh = MAX(v.viewH/2, 1);
		if(!s.lowFbo || lw != s.lowW || lh != s.lowH)
		{
			if(s.lowFbo)
			{
				re.glDeleteFramebuffers(1, &s.lowFbo);
				re.glDeleteTextures(1, &s.lowL);
				re.glDeleteTextures(1, &s.lowT);
			}
			s.lowL = ExpAtmTexture(re, lw, lh);
			s.lowT = ExpAtmTexture(re, lw, lh);
			re.glActiveTexture(GL_TEXTURE9);
			re.glBindTexture(GL_TEXTURE_2D, v.texDepth);
			re.glGenFramebuffers(1, &s.lowFbo);
			GLint was = 0;
			re.glGetIntegerv(GL_FRAMEBUFFER_BINDING, &was);
			re.glBindFramebuffer(GL_FRAMEBUFFER, s.lowFbo);
			re.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s.lowL, 0);
			re.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, s.lowT, 0);
			GLenum two[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
			re.glDrawBuffers(2, two);
			bool complete = re.glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
			re.glBindFramebuffer(GL_FRAMEBUFFER, was);
			s.lowW = lw;
			s.lowH = lh;
			if(!complete)
			{
				re.glDeleteFramebuffers(1, &s.lowFbo);
				re.glDeleteTextures(1, &s.lowL);
				re.glDeleteTextures(1, &s.lowT);
				s.lowFbo = s.lowL = s.lowT = 0;
				s.lowW = s.lowH = 0;
			}
		}
		if(!s.lowFbo)
			half = false;
	}
	if(half)
	{
		GLint was = 0, viewport[4] = { 0, 0, 0, 0 }, box[4] = { 0, 0, 0, 0 };
		re.glGetIntegerv(GL_FRAMEBUFFER_BINDING, &was);
		re.glGetIntegerv(GL_VIEWPORT, viewport);
		re.glGetIntegerv(GL_SCISSOR_BOX, box);
		GLboolean sc = re.glIsEnabled(GL_SCISSOR_TEST);
		float zero[4] = { 0, 0, 0, 0 };
		re.glBindFramebuffer(GL_FRAMEBUFFER, s.lowFbo);
		re.glViewport(0, 0, s.lowW, s.lowH);
		re.glDisable(GL_SCISSOR_TEST);
		re.glClearBufferfv(GL_COLOR, 0, zero);
		re.glClearBufferfv(GL_COLOR, 1, zero);
		if(v.scissor)
		{
			re.glEnable(GL_SCISSOR_TEST);
			re.glScissor((v.rect[0] - v.viewX)/2 - 1, (v.rect[1] - v.viewY)/2 - 1, v.rect[2]/2 + 3, v.rect[3]/2 + 3);
		}
		p.U1i("outMode", 1);
		re.glDrawArrays(GL_TRIANGLES, 0, 3);
		re.glBindFramebuffer(GL_FRAMEBUFFER, was);
		re.glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
		re.glScissor(box[0], box[1], box[2], box[3]);
		if(sc)
			re.glEnable(GL_SCISSOR_TEST);
		else
			re.glDisable(GL_SCISSOR_TEST);
		re.glActiveTexture(GL_TEXTURE0);
		re.glBindTexture(GL_TEXTURE_2D, s.lowL);
		re.glActiveTexture(GL_TEXTURE1);
		re.glBindTexture(GL_TEXTURE_2D, s.lowT);
		s.comp.Use();
		s.comp.U1i("texL", 0);
		s.comp.U1i("texT", 1);
		s.comp.U1i("texScene", 7);
		s.comp.U1i("texDepth", 9);
		s.comp.U2f("depthP", v.depthP[0], v.depthP[1]);
		s.comp.U2f("tanHalf", v.tanHalf[0], v.tanHalf[1]);
		s.comp.U1f("atmTop", g.topR);
		s.comp.U1f("R", (float)R);
		auto eyeDot = [&](const AuPoint& a) { return (float)((v.eye.x*a.x + v.eye.y*a.y + v.eye.z*a.z)/R); };
		s.comp.U3f("eyeView", eyeDot(v.camR), eyeDot(v.camU), eyeDot(v.camF));
		re.glDrawArrays(GL_TRIANGLES, 0, 3);
	}
	else
	{
		p.U1i("outMode", 0);
		re.glDrawArrays(GL_TRIANGLES, 0, 3);
	}
	if(v.eye.Length() < w.atmRadius)
	{
		s.insideAt.start();
		s.insideValid = true;
		ExpEyeSky& e = ExpEye();
		double hn = MAX(g.hazeH > 0.f && g.haze[0] > 0.f ? g.hazeH*.5 : 0., (double)g.scaleH);
		e.key = w.key;
		e.R = R;
		e.H = hn*R;
		e.k = (w.giant ? .8 : 1.5)*hn*MAX(MIN(2., w.densityByte/50.), .2);
		for(int c=0; c<3; c++)
			e.zen[c] = lut.zen[c];
	}
	for(int i=3; i>=0; i--)
	{
		re.glActiveTexture(units[i]);
		re.glBindTexture(GL_TEXTURE_2D, tex[i]);
	}
	re.glActiveTexture(activeTex);
	re.glBindVertexArray(vao);
	re.glUseProgram(program);
	return drawn;
}
