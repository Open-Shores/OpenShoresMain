// Copyright (c) 2026 OpenShores

#include "auexpparticles.h"
#include "auexpprogram.h"
#include "auexppost.h"
#include "augleffects.h"
#include <QDebug>
#include <QElapsedTimer>
#include <QOpenGLContext>
#include <QVector>
#include <math.h>

void AuGLSLHoldSource(bool hold);

namespace
{
typedef void (QOPENGLF_APIENTRYP ExpPartDivisorFn)(GLuint, GLuint);

const int ExpDustCount = 5000;
const float ExpDustBox = 400.f;
const float ExpDustStreak = .04f;
const double ExpWispCell[3] = { 12000000., 12000000., 2400000. };
const int ExpWispPerCell = 22;
const double ExpWispReach = 9000000.;
const double ExpWarpSpeed = 200000000.;
const float ExpSkyCap = 3.03f;

struct ExpPartState
{
	ExpPartState()
	{
		built = false;
		failed = false;
		dustVao = dustVbo = wispVao = wispVbo = corner = 0;
		divisor = 0;
		speedValid = false;
		rawValid = false;
		frameKey = 0;
	}

	bool								built;
	bool								failed;
	AuExpProgram						dust;
	AuExpProgram						wisp;
	GLuint								dustVao;
	GLuint								dustVbo;
	GLuint								wispVao;
	GLuint								wispVbo;
	GLuint								corner;
	ExpPartDivisorFn					divisor;
	bool								speedValid;
	quintptr							frameKey;
	bool								rawValid;
	AuPoint								raw;
	AuPoint								lastEye;
	AuPoint								vel;
	QElapsedTimer						clock;
};

ExpPartState& ExpParts()
{
	static ExpPartState s;
	return s;
}

quint32 ExpPartHash(qint64 x, qint64 y, qint64 z)
{
	quint32 h = 2166136261u;
	quint32 v[3] = { (quint32)x, (quint32)y, (quint32)z };
	for(int i=0; i<3; i++)
	{
		h ^= v[i];
		h *= 16777619u;
	}
	return h ? h : 1;
}

class ExpPartDice
{
public:
	quint32								m_Next;

	ExpPartDice(quint32 seed)
	{
		m_Next = seed;
	}

	inline float RandomMinMax(float a, float b)
	{
		m_Next = m_Next*1103515245u + 12345u;
		return a + (b - a)*((float)m_Next/(float)0xffffffff);
	}
};

bool ExpPartBuild(AuGLEffects& re)
{
	ExpPartState& s = ExpParts();
	if(s.failed)
		return false;
	if(s.built)
		return true;
	s.built = true;
	while(re.glGetError() != GL_NO_ERROR)
		;
	GLint program = 0, vao = 0, arrayBuffer = 0;
	re.glGetIntegerv(GL_CURRENT_PROGRAM, &program);
	re.glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
	re.glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &arrayBuffer);
	static const char* const dustAttribs[1] = { "seedEnd" };
	static const char* const wispAttribs[3] = { "corner", "center", "tint" };
	QString why;
	AuGLSLHoldSource(true);
	bool ok = s.dust.Build(re, "ExpDust.v", "ExpDust.f", dustAttribs, 1, why)
			&& s.wisp.Build(re, "ExpWisp.v", "ExpWisp.f", wispAttribs, 3, why);
	AuGLSLHoldSource(false);
	if(ok)
	{
		s.divisor = (ExpPartDivisorFn)QOpenGLContext::currentContext()->getProcAddress("glVertexAttribDivisor");
		if(!s.divisor)
			s.divisor = (ExpPartDivisorFn)QOpenGLContext::currentContext()->getProcAddress("glVertexAttribDivisorARB");
		if(!s.divisor)
		{
			why = "no instancing";
			ok = false;
		}
	}
	if(ok)
	{
		quint32 seed = 77;
		QVector<float> dv;
		dv.reserve(ExpDustCount*8);
		for(int i=0; i<ExpDustCount; i++)
		{
			float c[3];
			for(int k=0; k<3; k++)
			{
				seed = seed*1103515245u + 12345u;
				c[k] = (float)seed/(float)0xffffffff;
			}
			dv << c[0] << c[1] << c[2] << 0.f << c[0] << c[1] << c[2] << 1.f;
		}
		re.glGenVertexArrays(1, &s.dustVao);
		re.glGenBuffers(1, &s.dustVbo);
		re.glBindVertexArray(s.dustVao);
		re.glBindBuffer(GL_ARRAY_BUFFER, s.dustVbo);
		re.glBufferData(GL_ARRAY_BUFFER, dv.size()*sizeof(float), dv.constData(), GL_STATIC_DRAW);
		re.glEnableVertexAttribArray(0);
		re.glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 0, 0);
		static const float quad[12] = { -1, -1, -1, 1, 1, 1, 1, 1, 1, -1, -1, -1 };
		re.glGenBuffers(1, &s.corner);
		re.glBindBuffer(GL_ARRAY_BUFFER, s.corner);
		re.glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
		re.glGenVertexArrays(1, &s.wispVao);
		re.glGenBuffers(1, &s.wispVbo);
		re.glBindVertexArray(s.wispVao);
		re.glBindBuffer(GL_ARRAY_BUFFER, s.corner);
		re.glEnableVertexAttribArray(0);
		re.glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
		re.glBindBuffer(GL_ARRAY_BUFFER, s.wispVbo);
		re.glBufferData(GL_ARRAY_BUFFER, 8*sizeof(float), 0, GL_STREAM_DRAW);
		re.glEnableVertexAttribArray(1);
		re.glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 8*sizeof(float), 0);
		s.divisor(1, 1);
		re.glEnableVertexAttribArray(2);
		re.glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, 8*sizeof(float), (void*)(4*sizeof(float)));
		s.divisor(2, 1);
		if(re.glGetError() != GL_NO_ERROR)
		{
			why = "no buffers";
			ok = false;
		}
	}
	re.glBindVertexArray(vao);
	re.glBindBuffer(GL_ARRAY_BUFFER, arrayBuffer);
	re.glUseProgram(program);
	if(!ok)
	{
		qWarning() << "ExpPartBuild FAILED" << why;
		s.failed = true;
	}
	return ok;
}
}

bool AuExpParticles::Usable()
{
	return !ExpParts().failed;
}

void AuExpParticles::Draw(AuGLEffects& re, const AuMatrix4x4& projection, const AuMatrix4x4& model, int level, GLuint smokeTex,
		bool interior, quintptr frameKey)
{
	ExpPartState& s = ExpParts();
	if(level <= 0 || !AuExpPost::FrameActive() || !ExpPartBuild(re))
		return;
	AuGpuPassScope gpuPass(AuPerfTimers::GP_ExpParticles);

	AuPoint eye = model.Inverse().Project(AuPoint(0, 0, 0));
	float dt = s.clock.isValid() ? s.clock.restart()/1000.f : 0.f;
	if(!s.clock.isValid())
		s.clock.start();
	bool reset = !s.speedValid || !(dt > 0.f) || dt >= .5f || frameKey != s.frameKey;
	if(reset)
		s.rawValid = false;
	else
	{
		AuPoint raw = (eye - s.lastEye)/(double)dt;
		if(s.rawValid && (raw - s.raw).Length()*dt > ExpDustBox*.5)
			reset = true;
		s.raw = raw;
		s.rawValid = true;
		if(!reset)
			s.vel = s.vel*.9 + raw*.1;
	}
	if(reset)
		s.vel = AuPoint(0, 0, 0);
	s.lastEye = eye;
	s.frameKey = frameKey;
	s.speedValid = true;
	double speed = s.vel.Length();
	if(speed > ExpWarpSpeed)
		return;

	AuMatrix4x4 rot(model);
	rot[12] = 0;
	rot[13] = 0;
	rot[14] = 0;
	const AuMatrix4x4 pr = projection*rot;
	float pmv[16];
	for(int i=0; i<16; i++)
		pmv[i] = (float)pr[i];

	double sunDir[3] = { 0, 0, 0 }, sunCol[3] = { 0, 0, 0 }, total = 0;
	for(int i=0; i<MAX_SUNS; i++)
	{
		const AuGLSun& sun = re.Sun(i);
		if(!sun.m_Enabled)
			continue;
		double ex = sun.m_LocX, ey = sun.m_LocY, ez = sun.m_LocZ;
		double d = sqrt(ex*ex + ey*ey + ez*ez);
		if(!(d > 0.))
			continue;
		double k = MIN(1./MAX(1e-30, (double)sun.m_Attenuation*d*d), 1.2);
		for(int j=0; j<3; j++)
			sunDir[j] += (rot[j*4]*ex + rot[j*4 + 1]*ey + rot[j*4 + 2]*ez)/d*k;
		sunCol[0] += sun.m_ColorR*k;
		sunCol[1] += sun.m_ColorG*k;
		sunCol[2] += sun.m_ColorB*k;
		total += k;
	}
	double dl = sqrt(sunDir[0]*sunDir[0] + sunDir[1]*sunDir[1] + sunDir[2]*sunDir[2]);
	float sd[3] = { 0.f, 0.f, 1.f }, sc[3] = { 0.f, 0.f, 0.f };
	for(int j=0; j<3; j++)
	{
		if(dl > 0.)
			sd[j] = (float)(sunDir[j]/dl);
		if(total > 0.)
			sc[j] = (float)(sunCol[j]/total);
	}

	GLint program = 0, vao = 0, activeTex = 0, tex0 = 0, tex3 = 0, arrayBuffer = 0;
	GLint blendSrcRGB = 0, blendDstRGB = 0, blendSrcA = 0, blendDstA = 0, blendEqRGB = 0, blendEqA = 0, depthFunc = GL_LESS;
	GLboolean depthMask = GL_TRUE;
	re.glGetIntegerv(GL_CURRENT_PROGRAM, &program);
	re.glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
	re.glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &arrayBuffer);
	re.glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTex);
	re.glActiveTexture(GL_TEXTURE3);
	re.glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex3);
	re.glActiveTexture(GL_TEXTURE0);
	re.glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex0);
	re.glGetIntegerv(GL_BLEND_SRC_RGB, &blendSrcRGB);
	re.glGetIntegerv(GL_BLEND_DST_RGB, &blendDstRGB);
	re.glGetIntegerv(GL_BLEND_SRC_ALPHA, &blendSrcA);
	re.glGetIntegerv(GL_BLEND_DST_ALPHA, &blendDstA);
	re.glGetIntegerv(GL_BLEND_EQUATION_RGB, &blendEqRGB);
	re.glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &blendEqA);
	re.glGetIntegerv(GL_DEPTH_FUNC, &depthFunc);
	re.glGetBooleanv(GL_DEPTH_WRITEMASK, &depthMask);
	GLboolean blend = re.glIsEnabled(GL_BLEND);
	GLboolean depthTest = re.glIsEnabled(GL_DEPTH_TEST);
	GLboolean cull = re.glIsEnabled(GL_CULL_FACE);
	GLboolean pointSize = re.glIsEnabled(GL_PROGRAM_POINT_SIZE);

	GLint vp[4] = { 0, 0, 1, 1 };
	re.glGetIntegerv(GL_VIEWPORT, vp);
	float h = (float)MAX(1, vp[3]);
	float fovDeg = (float)(2.*atan(1./MAX(.000001, fabs(projection[5])))/DEG2RAD);
	GLuint adapt = AuExpPost::AdaptTexture();

	re.glEnable(GL_DEPTH_TEST);
	re.glDepthFunc(GL_LEQUAL);
	re.glDepthMask(GL_FALSE);
	re.glDisable(GL_CULL_FACE);
	re.glEnable(GL_BLEND);
	re.glBlendEquation(GL_FUNC_ADD);
	re.glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE);
	re.glActiveTexture(GL_TEXTURE3);
	re.glBindTexture(GL_TEXTURE_2D, adapt);
	re.glActiveTexture(GL_TEXTURE0);

	if(level >= 2 && smokeTex && total > 0.)
	{
		QVector<float> inst;
		qint64 cx = (qint64)floor(eye.x/ExpWispCell[0]), cy = (qint64)floor(eye.y/ExpWispCell[1]);
		qint64 cz = (qint64)floor(eye.z/ExpWispCell[2]);
		int nz = (int)ceil(ExpWispReach/ExpWispCell[2]);
		for(qint64 ix=cx - 1; ix<=cx + 1; ix++)
			for(qint64 iy=cy - 1; iy<=cy + 1; iy++)
				for(qint64 iz=cz - nz; iz<=cz + nz; iz++)
				{
					ExpPartDice wd(ExpPartHash(ix, iy, iz) ^ 9137u);
					for(int i=0; i<ExpWispPerCell; i++)
					{
						double px = (ix + wd.RandomMinMax(0, 1))*ExpWispCell[0] - eye.x;
						double py = (iy + wd.RandomMinMax(0, 1))*ExpWispCell[1] - eye.y;
						double pz = (iz + wd.RandomMinMax(0, 1))*ExpWispCell[2] - eye.z;
						float size = wd.RandomMinMax(300000.f, 900000.f), ang = wd.RandomMinMax(0, 6.2832f);
						float kind = wd.RandomMinMax(0, 1), bright = wd.RandomMinMax(.4f, 1.f);
						float stretch = wd.RandomMinMax(1.6f, 3.4f);
						if(px*px + py*py + pz*pz > ExpWispReach*ExpWispReach)
							continue;
						inst << (float)px << (float)py << (float)pz << size << ang << kind << bright << stretch;
					}
				}
		if(!inst.isEmpty())
		{
			re.glBindVertexArray(s.wispVao);
			re.glBindBuffer(GL_ARRAY_BUFFER, s.wispVbo);
			re.glBufferData(GL_ARRAY_BUFFER, inst.size()*sizeof(float), inst.constData(), GL_STREAM_DRAW);
			re.glBindTexture(GL_TEXTURE_2D, smokeTex);
			s.wisp.Use();
			s.wisp.UMat4("pmv", pmv);
			s.wisp.U3f("right", (float)rot[0], (float)rot[4], (float)rot[8]);
			s.wisp.U3f("up", (float)rot[1], (float)rot[5], (float)rot[9]);
			s.wisp.U1i("tex", 0);
			s.wisp.U1i("adapt", 3);
			s.wisp.U1i("autoExp", adapt ? 1 : 0);
			s.wisp.U2f("evRange", AuExpPost::EvMin(), AuExpPost::EvMax());
			s.wisp.U1f("skyCap", ExpSkyCap);
			s.wisp.U3f("sunDir", sd[0], sd[1], sd[2]);
			s.wisp.U3f("sunColor", sc[0], sc[1], sc[2]);
			s.wisp.U1f("gain", .03f);
			re.glDrawArraysInstanced(GL_TRIANGLES, 0, 6, inst.size()/8);
		}
	}

	double vmax = ExpDustBox*.5/ExpDustStreak;
	double vk = speed > vmax ? vmax/speed : 1.;
	bool lines = speed > 5.;
	float tk = (float)(.25 + MIN(speed/400., 1.));
	double speedK = MAX(MIN(1., (speed - 300.)/3700.), 0.);
	float dim = (float)(1. - .85*speedK)*.6f;
	int drawCount = MAX((int)(ExpDustCount*.3*(1. - .9*speedK)), 100);
	float tint[3] = { .03f*tk, .028f*tk, .025f*tk };
	for(int j=0; j<3; j++)
		tint[j] = (tint[j]*.6f + sc[j]*.05f)*dim;
	float pxScale = 45.f*h/994.f*60.f/MAX(.001f, fovDeg);
	re.glBindVertexArray(s.dustVao);
	s.dust.Use();
	s.dust.UMat4("pmv", pmv);
	s.dust.U3f("eyeMod", (float)fmod(eye.x, (double)ExpDustBox), (float)fmod(eye.y, (double)ExpDustBox),
			(float)fmod(eye.z, (double)ExpDustBox));
	s.dust.U3f("vel", (float)(s.vel.x*vk), (float)(s.vel.y*vk), (float)(s.vel.z*vk));
	s.dust.U1f("boxSize", ExpDustBox);
	s.dust.U1f("streak", ExpDustStreak);
	s.dust.U1i("motes", lines ? 2 : 1);
	s.dust.U3f("tint", tint[0], tint[1], tint[2]);
	s.dust.U3f("sunDir", sd[0], sd[1], sd[2]);
	s.dust.U1f("pxScale", pxScale);
	s.dust.U1i("adapt", 3);
	s.dust.U1i("autoExp", adapt ? 1 : 0);
	s.dust.U2f("evRange", AuExpPost::EvMin(), AuExpPost::EvMax());
	s.dust.U1f("skyCap", ExpSkyCap);
	s.dust.U1i("farOnly", interior ? 1 : 0);
	s.dust.U2f("viewPx", (float)MAX(1, vp[2]), h);
	s.dust.U1f("maxPix", 12.f*h/994.f);
	if(lines)
		re.glDrawArrays(GL_LINES, 0, drawCount*2);
	else
	{
		re.glEnable(GL_PROGRAM_POINT_SIZE);
		re.glDrawArrays(GL_POINTS, 0, drawCount*2);
	}

	re.glActiveTexture(GL_TEXTURE3);
	re.glBindTexture(GL_TEXTURE_2D, tex3);
	re.glActiveTexture(GL_TEXTURE0);
	re.glBindTexture(GL_TEXTURE_2D, tex0);
	re.glActiveTexture(activeTex);
	re.glBindVertexArray(vao);
	re.glBindBuffer(GL_ARRAY_BUFFER, arrayBuffer);
	re.glUseProgram(program);
	re.glBlendFuncSeparate(blendSrcRGB, blendDstRGB, blendSrcA, blendDstA);
	re.glBlendEquationSeparate(blendEqRGB, blendEqA);
	re.glDepthFunc(depthFunc);
	re.glDepthMask(depthMask);
	if(!blend)
		re.glDisable(GL_BLEND);
	if(!depthTest)
		re.glDisable(GL_DEPTH_TEST);
	if(cull)
		re.glEnable(GL_CULL_FACE);
	if(!pointSize)
		re.glDisable(GL_PROGRAM_POINT_SIZE);
}
