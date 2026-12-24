// Copyright (c) 2026 OpenShores

#include "auexpsky.h"
#include "auexppost.h"
#include "augleffects.h"
#include <QDebug>
#include <QList>
#include <QOpenGLContext>
#include <algorithm>
#include <math.h>
#include <string.h>

#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_TEXTURE_MAX_ANISOTROPY_EXT		0x84FE
#endif
#ifndef GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT	0x84FF
#endif

void AuGLSLHoldSource(bool hold);

namespace
{
typedef void (QOPENGLF_APIENTRYP ExpDivisorFn)(GLuint, GLuint);

const float ExpTempMin = 1000.f;
const float ExpTempMax = 40000.f;
const float ExpSkyCap = 3.03f;
const double ExpSunRadiusFeet = 324173.;
const float ExpNebRadius = 2.6f;
const int ExpPointCap = 48000;
const float ExpPointFloor = .000001f;
const float ExpPointK = .00932f;
float s_Bright[128];
int s_BrightCount = 0;
int s_BrightFrame = -1;
float s_EyeFromCube[9] = { 1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f };

QList<AuExpSky*>& ExpOrder()
{
	static QList<AuExpSky*> order;
	return order;
}

class ExpDice
{
public:
	quint32								m_Next;

	ExpDice(quint32 seed)
	{
		m_Next = seed;
	}

	inline quint32 Random()
	{
		m_Next = m_Next*1103515245u + 12345u;
		return m_Next;
	}

	inline float RandomMinMax(float a, float b)
	{
		return a + (b - a)*((float)Random()/(float)0xffffffff);
	}
};

struct ExpShared
{
	ExpShared()
	{
		built = false;
		failed = false;
		blackbody = detail = corner = 0;
		divisor = 0;
	}

	bool								built;
	bool								failed;
	AuExpProgram						cloud;
	AuExpProgram						glow;
	AuExpProgram						neb;
	AuExpProgram						composite;
	AuExpProgram						box;
	AuExpProgram						star;
	AuExpProgram						march;
	GLuint								blackbody;
	GLuint								detail;
	GLuint								corner;
	ExpDivisorFn						divisor;
};

ExpShared& ExpSharedState()
{
	static ExpShared s;
	return s;
}

float ExpHash3(int x, int y, int z)
{
	quint32 h = (quint32)x*73856093u ^ (quint32)y*19349663u ^ (quint32)z*83492791u;
	h = (h ^ (h >> 13))*1274126177u;
	return (h & 0xffffff)/float(0xffffff);
}

float ExpValueNoise(const QVector3D& p)
{
	int ix = (int)floorf(p.x()), iy = (int)floorf(p.y()), iz = (int)floorf(p.z());
	float fx = p.x() - ix, fy = p.y() - iy, fz = p.z() - iz;
	float ux = fx*fx*(3 - 2*fx), uy = fy*fy*(3 - 2*fy), uz = fz*fz*(3 - 2*fz);
	float v[2][2][2];
	for(int a=0; a<2; a++)
		for(int b=0; b<2; b++)
			for(int c=0; c<2; c++)
				v[a][b][c] = ExpHash3(ix + a, iy + b, iz + c);
	float x00 = v[0][0][0] + (v[1][0][0] - v[0][0][0])*ux, x10 = v[0][1][0] + (v[1][1][0] - v[0][1][0])*ux;
	float x01 = v[0][0][1] + (v[1][0][1] - v[0][0][1])*ux, x11 = v[0][1][1] + (v[1][1][1] - v[0][1][1])*ux;
	float y0 = x00 + (x10 - x00)*uy, y1 = x01 + (x11 - x01)*uy;
	return y0 + (y1 - y0)*uz;
}

double ExpLobe(double l, double mu, double s1, double s2)
{
	double t = (l - mu)/(l < mu ? s1 : s2);
	return exp(-.5*t*t);
}

QVector3D ExpBlackbody(double T)
{
	double X = 0, Y = 0, Z = 0;
	for(double l=380; l<=780; l+=2)
	{
		double lm = l*.000000001;
		double b = 1./(pow(lm, 5)*(exp(.014388/(lm*T)) - 1.));
		X += b*(1.056*ExpLobe(l, 599.8, 37.9, 31.0) + .362*ExpLobe(l, 442.0, 16.0, 26.7) - .065*ExpLobe(l, 501.1, 20.4, 26.2));
		Y += b*(.821*ExpLobe(l, 568.8, 46.9, 40.5) + .286*ExpLobe(l, 530.9, 16.3, 31.1));
		Z += b*(1.217*ExpLobe(l, 437.0, 11.8, 36.0) + .681*ExpLobe(l, 459.0, 26.0, 13.8));
	}
	QVector3D c(3.2406*X - 1.5372*Y - .4986*Z, -.9689*X + 1.8758*Y + .0415*Z, .0557*X - .2040*Y + 1.0570*Z);
	c /= (float)Y;
	c = QVector3D(MAX(0.f, c.x()), MAX(0.f, c.y()), MAX(0.f, c.z()));
	float lum = .2126f*c.x() + .7152f*c.y() + .0722f*c.z();
	return c/MAX(.0001f, lum);
}

QVector3D ExpBlackbodyFast(float T)
{
	static QVector3D table[256];
	static bool made = false;
	if(!made)
	{
		for(int i=0; i<256; i++)
			table[i] = ExpBlackbody(ExpTempMin*pow(ExpTempMax/ExpTempMin, i/255.));
		made = true;
	}
	float x = MAX(MIN(1.f, (logf(T) - logf(ExpTempMin))/(logf(ExpTempMax) - logf(ExpTempMin))), 0.f)*255.f;
	const int i = MIN((int)x, 254);
	return table[i] + (table[i + 1] - table[i])*(x - i);
}

float ExpSpectralTemp(ExpDice& d)
{
	float u = d.RandomMinMax(0, 1), v = d.RandomMinMax(0, 1);
	float a, b;
	if(u < .1f)
		a = 10500, b = 30000;
	else if(u < .3f)
		a = 7600, b = 10500;
	else if(u < .46f)
		a = 6000, b = 7600;
	else if(u < .62f)
		a = 5200, b = 6000;
	else if(u < .9f)
		a = 3800, b = 5200;
	else
		a = 2700, b = 3800;
	return a*powf(b/a, v);
}

float ExpLuma(const QVector3D& c)
{
	return .2126f*c.x() + .7152f*c.y() + .0722f*c.z();
}

int ExpShell(float dist)
{
	return dist < 6.f ? 0 : dist < 30.f ? 1 : 2;
}

float ExpPointFlux(const QVector3D& pos, const QVector3D& col, float size)
{
	float len = MAX(.000001f, pos.length());
	float m = MAX(fabsf(pos.z()), MAX(fabsf(pos.y()), fabsf(pos.x())))/len;
	return ExpLuma(col)*size*size*ExpPointK*m*m*m;
}

void ExpMatrix(const AuMatrix4x4& m, float* out)
{
	for(int i=0; i<16; i++)
		out[i] = (float)m[i];
}

AuMatrix4x4 ExpFaceModel(int i)
{
	AuMatrix4x4 model;
	if(i == 0)
	{
		model.RotateAxis(-180*DEG2RAD, 0, 0, 1);
		model.RotateAxis(90*DEG2RAD, 0, 1, 0);
	}
	else if(i == 1)
	{
		model.RotateAxis(-180*DEG2RAD, 0, 0, 1);
		model.RotateAxis(-90*DEG2RAD, 0, 1, 0);
	}
	else if(i == 2)
		model.RotateAxis(-90*DEG2RAD, 1, 0, 0);
	else if(i == 3)
		model.RotateAxis(90*DEG2RAD, 1, 0, 0);
	else if(i == 4)
		model.RotateAxis(-180*DEG2RAD, 1, 0, 0);
	else if(i == 5)
		model.RotateAxis(-180*DEG2RAD, 0, 0, 1);
	return model;
}

AuMatrix4x4 ExpRotationOnly(const AuMatrix4x4& m)
{
	AuMatrix4x4 r(m);
	r[12] = 0;
	r[13] = 0;
	r[14] = 0;
	return r;
}

class ExpKeep
{
public:
	AuOpenGLFunctions&					gl;
	GLint								drawFbo;
	GLint								readFbo;
	GLint								viewport[4];
	GLint								program;
	GLint								vao;
	GLint								activeTex;
	GLint								tex2D[8];
	GLint								texCube[3];
	GLint								tex3D;
	GLint								tex1D;
	GLint								arrayBuffer;
	GLint								blendSrcRGB;
	GLint								blendDstRGB;
	GLint								blendSrcA;
	GLint								blendDstA;
	GLint								blendEqRGB;
	GLint								blendEqA;
	GLboolean							blend;
	GLboolean							depthTest;
	GLboolean							cull;
	GLboolean							scissor;
	GLboolean							pointSize;
	GLboolean							depthMask;

	ExpKeep(AuOpenGLFunctions& f) : gl(f)
	{
		gl.glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &drawFbo);
		gl.glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &readFbo);
		gl.glGetIntegerv(GL_VIEWPORT, viewport);
		gl.glGetIntegerv(GL_CURRENT_PROGRAM, &program);
		gl.glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
		gl.glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTex);
		gl.glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &arrayBuffer);
		for(int i=0; i<8; i++)
		{
			gl.glActiveTexture(GL_TEXTURE0 + i);
			gl.glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex2D[i]);
			if(i < 3)
				gl.glGetIntegerv(GL_TEXTURE_BINDING_CUBE_MAP, &texCube[i]);
			if(i == 0)
				gl.glGetIntegerv(GL_TEXTURE_BINDING_1D, &tex1D);
			if(i == 1)
				gl.glGetIntegerv(GL_TEXTURE_BINDING_3D, &tex3D);
		}
		gl.glGetIntegerv(GL_BLEND_SRC_RGB, &blendSrcRGB);
		gl.glGetIntegerv(GL_BLEND_DST_RGB, &blendDstRGB);
		gl.glGetIntegerv(GL_BLEND_SRC_ALPHA, &blendSrcA);
		gl.glGetIntegerv(GL_BLEND_DST_ALPHA, &blendDstA);
		gl.glGetIntegerv(GL_BLEND_EQUATION_RGB, &blendEqRGB);
		gl.glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &blendEqA);
		blend = gl.glIsEnabled(GL_BLEND);
		depthTest = gl.glIsEnabled(GL_DEPTH_TEST);
		cull = gl.glIsEnabled(GL_CULL_FACE);
		scissor = gl.glIsEnabled(GL_SCISSOR_TEST);
		pointSize = gl.glIsEnabled(GL_PROGRAM_POINT_SIZE);
		gl.glGetBooleanv(GL_DEPTH_WRITEMASK, &depthMask);
	}

	~ExpKeep()
	{
		gl.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, drawFbo);
		gl.glBindFramebuffer(GL_READ_FRAMEBUFFER, readFbo);
		gl.glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
		gl.glBindVertexArray(vao);
		gl.glUseProgram(program);
		gl.glBindBuffer(GL_ARRAY_BUFFER, arrayBuffer);
		for(int i=7; i>=0; i--)
		{
			gl.glActiveTexture(GL_TEXTURE0 + i);
			gl.glBindTexture(GL_TEXTURE_2D, tex2D[i]);
			if(i < 3)
				gl.glBindTexture(GL_TEXTURE_CUBE_MAP, texCube[i]);
			if(i == 0)
				gl.glBindTexture(GL_TEXTURE_1D, tex1D);
			if(i == 1)
				gl.glBindTexture(GL_TEXTURE_3D, tex3D);
		}
		gl.glActiveTexture(activeTex);
		gl.glBlendFuncSeparate(blendSrcRGB, blendDstRGB, blendSrcA, blendDstA);
		gl.glBlendEquationSeparate(blendEqRGB, blendEqA);
		gl.glDepthMask(depthMask);
		if(blend)
			gl.glEnable(GL_BLEND);
		else
			gl.glDisable(GL_BLEND);
		if(depthTest)
			gl.glEnable(GL_DEPTH_TEST);
		else
			gl.glDisable(GL_DEPTH_TEST);
		if(cull)
			gl.glEnable(GL_CULL_FACE);
		else
			gl.glDisable(GL_CULL_FACE);
		if(scissor)
			gl.glEnable(GL_SCISSOR_TEST);
		else
			gl.glDisable(GL_SCISSOR_TEST);
		if(pointSize)
			gl.glEnable(GL_PROGRAM_POINT_SIZE);
		else
			gl.glDisable(GL_PROGRAM_POINT_SIZE);
	}
};
}

bool AuExpSky::Shared(AuGLEffects& re)
{
	ExpShared& s = ExpSharedState();
	if(s.failed)
		return false;
	if(s.built)
		return true;
	s.built = true;
	while(re.glGetError() != GL_NO_ERROR)
		;
	GLint program = 0, tex1D = 0, tex3D = 0, arrayBuffer = 0, activeTex = 0;
	re.glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTex);
	re.glGetIntegerv(GL_CURRENT_PROGRAM, &program);
	re.glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &arrayBuffer);
	re.glActiveTexture(GL_TEXTURE0);
	re.glGetIntegerv(GL_TEXTURE_BINDING_1D, &tex1D);
	re.glGetIntegerv(GL_TEXTURE_BINDING_3D, &tex3D);
	static const char* const cloudAttribs[3] = { "corner", "center", "tint" };
	static const char* const glowAttribs[3] = { "corner", "position", "colorSize" };
	static const char* const nebAttribs[3] = { "corner", "center", "color" };
	static const char* const boxAttribs[1] = { "position" };
	static const char* const starAttribs[3] = { "corner", "starDir", "starInfo" };
	QString why;
	AuGLSLHoldSource(true);
	bool ok = s.cloud.Build(re, "ExpSkyCloud.v", "ExpSkyCloud.f", cloudAttribs, 3, why)
			&& s.glow.Build(re, "ExpSkyGlow.v", "ExpSkyGlow.f", glowAttribs, 3, why)
			&& s.neb.Build(re, "ExpSkyNeb.v", "ExpSkyNeb.f", nebAttribs, 3, why)
			&& s.composite.Build(re, "VolCloudQuad.v", "ExpSkyComposite.f", 0, 0, why)
			&& s.box.Build(re, "ExpSkyBox.v", "ExpSkyBox.f", boxAttribs, 1, why)
			&& s.star.Build(re, "ExpLiveStar.v", "ExpLiveStar.f", starAttribs, 3, why)
			&& s.march.Build(re, "VolCloudQuad.v", "ExpNebMarch.f", 0, 0, why);
	AuGLSLHoldSource(false);
	if(ok)
	{
		s.divisor = (ExpDivisorFn)QOpenGLContext::currentContext()->getProcAddress("glVertexAttribDivisor");
		if(!s.divisor)
			s.divisor = (ExpDivisorFn)QOpenGLContext::currentContext()->getProcAddress("glVertexAttribDivisorARB");
		if(!s.divisor)
		{
			why = "no instancing";
			ok = false;
		}
	}
	if(ok)
	{
		int n = 256;
		QVector<float> data;
		for(int i=0; i<n; i++)
		{
			QVector3D c = ExpBlackbody(ExpTempMin*pow(ExpTempMax/ExpTempMin, i/double(n - 1)));
			data << c.x() << c.y() << c.z();
		}
		re.glGenTextures(1, &s.blackbody);
		re.glBindTexture(GL_TEXTURE_1D, s.blackbody);
		re.glTexImage1D(GL_TEXTURE_1D, 0, GL_RGB16F, n, 0, GL_RGB, GL_FLOAT, data.constData());
		re.glTexParameteri(GL_TEXTURE_1D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		re.glTexParameteri(GL_TEXTURE_1D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		re.glTexParameteri(GL_TEXTURE_1D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);

		int dn = 64;
		QVector<unsigned char> buf(dn*dn*dn);
		for(int z=0; z<dn; z++)
			for(int y=0; y<dn; y++)
				for(int x=0; x<dn; x++)
				{
					float v = 0, a = .5f, w = 0;
					for(int o=0, p=4; o<4; o++, p*=2, a*=.5f)
					{
						float px = x*p/(float)dn, py = y*p/(float)dn, pz = z*p/(float)dn;
						int ix = (int)floorf(px), iy = (int)floorf(py), iz = (int)floorf(pz);
						float fx = px - ix, fy = py - iy, fz = pz - iz;
						fx = fx*fx*(3 - 2*fx);
						fy = fy*fy*(3 - 2*fy);
						fz = fz*fz*(3 - 2*fz);
						float sum = 0;
						for(int k=0; k<8; k++)
						{
							int dx = k & 1, dy = (k >> 1) & 1, dz = k >> 2;
							int lx = ((ix + dx) % p + p) % p, ly = ((iy + dy) % p + p) % p, lz = ((iz + dz) % p + p) % p;
							unsigned h = (unsigned)(lx*73856093u) ^ (unsigned)(ly*19349663u) ^ (unsigned)(lz*83492791u)
									^ (unsigned)p*2654435761u;
							h ^= h >> 13;
							h *= 0x5bd1e995u;
							h ^= h >> 15;
							sum += (h & 0xffffu)/65535.f*(dx ? fx : 1 - fx)*(dy ? fy : 1 - fy)*(dz ? fz : 1 - fz);
						}
						v += sum*a;
						w += a;
					}
					buf[(z*dn + y)*dn + x] = (unsigned char)MAX(MIN(255, (int)lroundf(v/w*255.f)), 0);
				}
		GLint align = 4;
		re.glGetIntegerv(GL_UNPACK_ALIGNMENT, &align);
		re.glGenTextures(1, &s.detail);
		re.glBindTexture(GL_TEXTURE_3D, s.detail);
		re.glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
		re.glTexImage3D(GL_TEXTURE_3D, 0, GL_R8, dn, dn, dn, 0, GL_RED, GL_UNSIGNED_BYTE, buf.constData());
		re.glPixelStorei(GL_UNPACK_ALIGNMENT, align);
		re.glGenerateMipmap(GL_TEXTURE_3D);
		re.glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
		re.glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		re.glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_REPEAT);
		re.glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_REPEAT);
		re.glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_REPEAT);

		static const float quad[12] = { -1, -1, -1, 1, 1, 1, 1, 1, 1, -1, -1, -1 };
		re.glGenBuffers(1, &s.corner);
		re.glBindBuffer(GL_ARRAY_BUFFER, s.corner);
		re.glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
		if(re.glGetError() != GL_NO_ERROR)
		{
			why = "lookup textures";
			ok = false;
		}
	}
	re.glBindTexture(GL_TEXTURE_1D, tex1D);
	re.glBindTexture(GL_TEXTURE_3D, tex3D);
	re.glBindBuffer(GL_ARRAY_BUFFER, arrayBuffer);
	re.glActiveTexture(activeTex);
	re.glUseProgram(program);
	if(!ok)
	{
		qWarning() << "AuExpSky::Shared FAILED" << why;
		s.failed = true;
	}
	return ok;
}

AuExpSky::AuExpSky(AuGLEffects& re) : m_RE(re)
{
	m_Stage = StageIdle;
	m_In.coreRadPc = m_In.galaxyRadPc = 0;
	m_In.seed = 0;
	m_In.pane = 1024;
	m_In.smokeTex = m_In.nebulaTex = 0;
	m_Rand = 1;
	m_PrepNext = 0;
	m_ClusterRand = m_HazeRand = 1;
	m_LiveGal = 0;
	m_In.galaxyCount = m_In.nebulaCount = 0;
	m_FieldDen = m_StarSeed = m_GlMin = 0.f;
	m_Pane = m_StarPane = m_StarLevel = 0;
	m_Face = m_Step = 0;
	m_Cube = m_StarCube = 0;
	for(int i=0; i<3; i++)
	{
		m_ETex[i] = m_TTex[i] = 0;
		for(int k=0; k<4; k++)
		{
			m_ShellVbo[i][k] = 0;
			m_ShellCount[i][k] = 0;
		}
	}
	m_PTex = m_STmp = m_Fbo = 0;
	m_NTex = 0;
	m_Vol = false;
	m_NebRes = m_NebSteps = m_NebDetail = m_Neb2 = m_NebRow = 0;
	m_LookShape = 0;
	m_LookEmit = 1.f;
	m_LookScat = .3f;
	m_LookThreshold = .4f;
	for(int i=0; i<16; i++)
		m_LookStars[i] = 0.f;
	m_In.hasNebula = m_In.nebulaReverse = false;
	m_In.nebulaColor = m_In.nebulaType = m_In.nebulaMode = m_In.nebulaQuality = 0;
	m_BlitFbo[0] = m_BlitFbo[1] = 0;
	m_NebVbo = 0;
	m_NebCount = 0;
	m_BakeVao = 0;
	m_StarVao = m_StarVbo = m_SpikeVao = m_SpikeVbo = 0;
	m_StarCount = m_SpikeCount = 0;
	m_NearVao = m_NearVbo = m_SkyVao = m_SkyVbo = 0;
}

AuExpSky::~AuExpSky()
{
	ExpOrder().removeAll(this);
}

void AuExpSky::Touch()
{
	QList<AuExpSky*>& order = ExpOrder();
	if(!order.isEmpty() && order.first() == this)
		return;
	order.removeAll(this);
	order.prepend(this);
	while(order.size() > 2)
	{
		AuExpSky* old = order.takeLast();
		old->Release(old->m_RE);
	}
}

void AuExpSky::MakeLook()
{
	ExpDice d(m_In.seed ^ 0x9e3779b9u);
	static const int shapes[7] = { 0, 1, 0, 2, 0, 3, 1 };
	m_LookShape = shapes[MAX(MIN(6, m_In.nebulaType), 0)];
	int c = m_In.nebulaColor;
	if(c == 2 || c == 4)
	{
		m_LookOuter = QVector3D(1.f, .2f, .3f);
		m_LookCore = QVector3D(.3f, .75f, .72f);
		m_LookScatter = QVector3D(.45f, .55f, 1.f);
		m_LookEmit = 2.2f;
		m_LookScat = .35f;
		m_LookThird = QVector3D(.35f, .45f, 1.f);
	}
	else if(c == 1 || c == 3)
	{
		m_LookOuter = QVector3D(.22f, .36f, 1.f);
		m_LookCore = QVector3D(.55f, .72f, 1.f);
		m_LookScatter = QVector3D(.38f, .55f, 1.f);
		m_LookEmit = .2f;
		m_LookScat = 1.4f;
		m_LookThird = QVector3D(.75f, .35f, .9f);
	}
	else
	{
		m_LookOuter = QVector3D(1.f, .22f, .32f);
		m_LookCore = QVector3D(.08f, .9f, .72f);
		m_LookScatter = QVector3D(.5f, .8f, 1.f);
		m_LookEmit = 2.f;
		m_LookScat = .25f;
		m_LookThird = QVector3D(1.f, .55f, .16f);
	}
	if(m_In.nebulaReverse)
	{
		QVector3D t = m_LookOuter;
		m_LookOuter = m_LookCore;
		m_LookCore = t;
	}
	m_LookThreshold = .45f + d.RandomMinMax(0, .05f);
	m_LookAxis = QVector3D(d.RandomMinMax(-1, 1), d.RandomMinMax(-1, 1), d.RandomMinMax(-1, 1)).normalized();
	m_LookSeed = QVector3D(d.RandomMinMax(0, 100), d.RandomMinMax(0, 100), d.RandomMinMax(0, 100));
	for(int i=0; i<4; i++)
	{
		QVector3D p(d.RandomMinMax(-1, 1), d.RandomMinMax(-1, 1), d.RandomMinMax(-1, 1));
		p = p.normalized()*d.RandomMinMax(.1f, .5f);
		m_LookStars[i*4] = p.x();
		m_LookStars[i*4 + 1] = p.y();
		m_LookStars[i*4 + 2] = p.z();
		m_LookStars[i*4 + 3] = i < 2 ? d.RandomMinMax(.8f, 1.6f) : d.RandomMinMax(.2f, .6f);
	}
}

void AuExpSky::Fail(const QString& why)
{
	qWarning() << "AuExpSky::Fail" << why;
	m_Stage = StageFailed;
}

float AuExpSky::TempCoordinate(float tempK)
{
	return (logf(tempK) - logf(ExpTempMin))/(logf(ExpTempMax) - logf(ExpTempMin));
}

float AuExpSky::NearFlux(double radiusFeet, int tempK, bool known)
{
	if(!known || !(radiusFeet > 0.) || tempK <= 0)
		return 6.1f;
	double r = radiusFeet/ExpSunRadiusFeet, t = tempK/5780.;
	return (float)(6.1*MAX(MIN(1000000., r*r*t*t*t*t), .0001));
}

void AuExpSky::Start(const AuExpSkyInput& input)
{
	if(m_Stage != StageIdle)
		return;
	if(!Shared(m_RE))
	{
		m_Stage = StageFailed;
		return;
	}
	m_In = input;
	m_Pane = MAX(MIN(4096, input.pane), 256);
	m_Vol = input.hasNebula && input.nebulaMode == 1 && input.nebulaCount > 0;
	int q = MAX(MIN(2, input.nebulaQuality), 0);
	m_NebRes = q == 0 ? m_Pane/2 : q == 1 ? m_Pane*5/8 : m_Pane*3/4;
	m_NebSteps = q == 0 ? 80 : q == 1 ? 96 : 112;
	m_NebDetail = 1;
	m_Neb2 = q >= 1 ? 1 : 0;
	m_NebRow = 0;
	if(m_Vol)
		MakeLook();
	Touch();
	m_CoreDir = (-input.sector).normalized();
	ExpDice d(input.seed ^ 0x5eed1234u ^ (quint32)(input.sector.x()*131 + input.sector.y()*197 + input.sector.z()*7));
	m_Rand = d.m_Next;
	m_PrepNext = 0;
	m_LiveGal = 0;
	m_Gal.clear();
	m_All.clear();
	m_Live.clear();
	m_Spikes.clear();
	m_Pts.clear();
	m_Bright.clear();
	m_Started.start();
	m_Stage = StagePrep;
}

void AuExpSky::PrepChunk()
{
	ExpDice d(m_Rand);
	int count = m_In.galaxyCount;
	int end = MIN(count, m_PrepNext + (int)PrepBatch);
	m_Chunk.clear();
	if(end > m_PrepNext && m_In.galaxyChunk)
		m_In.galaxyChunk(m_PrepNext, end - m_PrepNext, m_Chunk);
	int n = MIN(end - m_PrepNext, m_Chunk.size()/(int)GalaxyStride);
	float bandGain = .02f, dustGain = .5f, dustBase = .05f;
	for(int i=0; i<n; i++)
	{
		const float* q = m_Chunk.constData() + i*GalaxyStride;
		QVector3D pos(q[0], q[1], q[2]);
		QVector3D img(q[3], q[4], q[5]);
		float value = q[6], density = q[7], planeZ = q[8];
		float dist = pos.length();
		int sh = ExpShell(dist);
		QVector3D world = (pos + m_In.sector)*10;
		float rPlanar = sqrtf(world.x()*world.x() + world.y()*world.y());
		float coreness = MAX(MIN(1.f, 1.f - rPlanar/(float)(m_In.coreRadPc*2.4)), 0.f);
		float bumpy = MAX((float)((1. - rPlanar/m_In.galaxyRadPc)*m_In.coreRadPc*value), 1.f);
		float nf = MAX(MIN(1.f, (dist - 3.f)/27.f), 0.f);
		float nearFade = nf*nf*(3.f - 2.f*nf);
		QVector3D lin(powf(img.x(), 2.2f), powf(img.y(), 2.2f), powf(img.z(), 2.2f));
		float sum = img.x() + img.y() + img.z() + .01f;
		float dusty = MAX(MIN(1.f, 3.f*(img.x() - img.z())/sum), 0.f)*MAX(MIN(1.f, 1.25f - 1.5f*value), 0.f);
		float pink = MAX(MIN(1.f, (img.x() - img.y())*2.5f - .3f), 0.f)*(img.x() > .45f ? 1.f : 0.f);
		{
			float ll = ExpLuma(lin);
			QVector3D col = QVector3D(ll, ll, ll) + (lin - QVector3D(ll, ll, ll))*1.7f;
			col = QVector3D(MAX(0.f, col.x()), MAX(0.f, col.y()), MAX(0.f, col.z()));
			float warm = MAX(MIN(1.f, coreness*1.3f + dusty*.7f), 0.f);
			col = col*(1 - warm) + QVector3D(1.f, .6f, .24f)*MAX(.35f*value, ExpLuma(lin))*1.4f*warm;
			col *= bandGain*(1.f + 3.f*coreness*coreness);
			float zr = planeZ/(bumpy*.45f);
			float thin = .2f + .8f*expf(-zr*zr);
			m_Cloud[sh] << pos.x() << pos.y() << pos.z() << col.x() << col.y() << col.z()
					<< (.6f + .4f*density)*nearFade*thin;
			if(pink > 0 && dist > 2.f && d.RandomMinMax(0, 1) < pink*.5f)
			{
				QVector3D hcol = QVector3D(1.f, .3f, .45f)*bandGain*2.5f*pink;
				m_Hii[sh] << pos.x() << pos.y() << pos.z() << hcol.x() << hcol.y() << hcol.z() << nearFade;
			}
		}
		float mag = d.RandomMinMax(0, 1);
		float lum = (.012f + .7f*powf(mag, 14.f))*density*7.f/(1.f + .02f*dist);
		float blue = img.z()/MAX(.01f, img.x() + img.y() + img.z());
		float T;
		if(d.RandomMinMax(0, 1) < coreness*1.3f)
			T = d.RandomMinMax(3300, 4900);
		else
			T = ExpSpectralTemp(d)*(.85f + .6f*MAX(MIN(1.f, (blue - .3f)*3.f), 0.f));
		Cand c = { lum*.02f, pos, T };
		m_Gal << c;
		if(fabsf(planeZ) < bumpy/3.f && dist > .8f)
		{
			float nz = ExpValueNoise(world*.04f)*.6f + ExpValueNoise(world*.11f)*.4f;
			float tau = (dustBase + dusty*(.4f + 1.2f*nz))*dustGain*(.5f + .5f*density)*MAX(MIN(1.f, (dist - 4.f)/16.f), 0.f);
			if(tau > .005f)
				m_Dust[sh] << pos.x() << pos.y() << pos.z() << 0.f << 0.f << 0.f << tau;
		}
	}
	m_PrepNext = end;
	m_Rand = d.m_Next;
	if(m_PrepNext >= count)
	{
		m_PrepNext = 0;
		ExpDice cd(0xc1a55e7u ^ (quint32)count);
		m_ClusterRand = cd.m_Next;
		m_Stage = StageClusters;
	}
}

void AuExpSky::ClusterChunk()
{
	int count = m_In.galaxyCount;
	int end = MIN(count, m_PrepNext + (int)PrepBatch);
	m_Chunk.clear();
	if(end > m_PrepNext && m_In.galaxyChunk)
		m_In.galaxyChunk(m_PrepNext, end - m_PrepNext, m_Chunk);
	int n = MIN(end - m_PrepNext, m_Chunk.size()/(int)GalaxyStride);
	ExpDice cd(m_ClusterRand);
	float pxScale = 1024.f/1.6f;
	for(int i=0; i<n; i++)
	{
		const float* q = m_Chunk.constData() + i*GalaxyStride;
		QVector3D pos(q[0], q[1], q[2]);
		float density = q[7];
		float dist = pos.length();
		if(cd.RandomMinMax(0, 1) > .003f*density || dist < 3.f)
			continue;
		QVector3D world = (pos + m_In.sector)*10;
		float rPlanar = sqrtf(world.x()*world.x() + world.y()*world.y());
		float coreness = MAX(MIN(1.f, 1.f - rPlanar/(float)(m_In.coreRadPc*2.4)), 0.f);
		bool globular = cd.RandomMinMax(0, 1) < .12f + coreness*.6f;
		float rad = globular ? cd.RandomMinMax(.03f, .09f) : cd.RandomMinMax(.06f, .25f);
		int members = globular ? 90 + (int)cd.RandomMinMax(0, 140) : 18 + (int)cd.RandomMinMax(0, 70);
		int sh = ExpShell(dist);
		float fade = 1.f/(1.f + .015f*dist);
		float base = (globular ? .012f : .022f)*fade;
		QVector3D center = pos + QVector3D(cd.RandomMinMax(-.3f, .3f), cd.RandomMinMax(-.3f, .3f),
				cd.RandomMinMax(-.05f, .05f));
		float energy = 0;
		for(int k=0; k<members; k++)
		{
			float d1 = cd.RandomMinMax(0, 1);
			float u1 = MAX(.0001f, d1), u2 = cd.RandomMinMax(0, 6.2832f);
			float d3 = cd.RandomMinMax(0, 1);
			float u3 = MAX(.0001f, d3), u4 = cd.RandomMinMax(0, 6.2832f);
			float r1 = sqrtf(-2.f*logf(u1)), r2 = sqrtf(-2.f*logf(u3));
			QVector3D off(r1*cosf(u2), r1*sinf(u2), r2*cosf(u4));
			off *= rad*(globular ? .5f + .5f*cd.RandomMinMax(0, 1) : 1.f);
			float db = cd.RandomMinMax(0, 1);
			float b = MIN(powf(MAX(.001f, db), -1.f/1.5f), 25.f);
			float T = globular ? cd.RandomMinMax(3600, 5600)
					: (cd.RandomMinMax(0, 1) < .7f ? cd.RandomMinMax(9000, 25000) : cd.RandomMinMax(3800, 6000));
			QVector3D col = ExpBlackbodyFast(T)*base*b;
			QVector3D p = center + off;
			m_Pts << p.x() << p.y() << p.z() << col.x() << col.y() << col.z() << 2.2f << ExpPointFlux(p, col, 2.2f) << T;
			energy += ExpLuma(col)*2.1f;
		}
		float spx = MAX(MIN(500.f, 2.4f*rad/dist*pxScale*(globular ? .8f : 1.4f)), 4.f);
		float gi = energy*(globular ? 1.6f : .5f)/(.175f*spx*spx*2.56f);
		QVector3D gc = globular ? QVector3D(1.f, .8f, .55f)*gi : QVector3D(.75f, .85f, 1.f)*gi;
		m_Glow[sh] << center.x() << center.y() << center.z() << gc.x() << gc.y() << gc.z() << spx/1.6f;
	}
	m_ClusterRand = cd.m_Next;
	m_PrepNext = end;
	if(m_PrepNext >= count)
	{
		m_Chunk.clear();
		m_Chunk.squeeze();
		m_Stage = StageRank;
	}
}

void AuExpSky::Rank()
{
	ExpDice d(m_Rand);
	float k = .42f, mMin = -1.3f, mMax = 8.5f;
	float a0 = powf(10.f, k*mMin), a1 = powf(10.f, k*mMax);
	int uniCount = m_In.uniStars.size()/3;
	m_All.clear();
	for(int i=0; i<uniCount; i++)
	{
		const float* q = m_In.uniStars.constData() + i*3;
		float mag = log10f(a0 + d.RandomMinMax(0, 1)*(a1 - a0))/k;
		float T = ExpSpectralTemp(d);
		Cand c = { powf(10.f, -.4f*mag), QVector3D(q[0], q[1], q[2]), T };
		m_All << c;
	}
	m_Rand = d.m_Next;
	m_LiveGal = MIN(m_Gal.size(), 1500);
	if(m_LiveGal > 0)
	{
		if(m_LiveGal < m_Gal.size())
			std::nth_element(m_Gal.begin(), m_Gal.begin() + (m_LiveGal - 1), m_Gal.end(),
					[](const Cand& a, const Cand& b) { return a.flux > b.flux; });
		std::sort(m_Gal.begin(), m_Gal.begin() + m_LiveGal, [](const Cand& a, const Cand& b) { return a.flux > b.flux; });
		float faint = m_Gal[m_LiveGal - 1].flux*.25f;
		for(int i=0; i<m_LiveGal; i++)
		{
			m_Gal[i].flux = faint*powf(m_LiveGal/float(i + 1), .62f);
			m_All << m_Gal[i];
		}
	}
	ExpDice hd(0x7a3e91u ^ (quint32)m_Gal.size());
	m_HazeRand = hd.m_Next;
	m_PrepNext = m_LiveGal;
	m_Stage = StageHaze;
}

void AuExpSky::HazeChunk()
{
	ExpDice hd(m_HazeRand);
	float glowSize = 4.f, hazeSize = 30.f;
	float hazeScale = (glowSize/hazeSize)*(glowSize/hazeSize);
	int end = MIN(m_Gal.size(), m_PrepNext + (int)PrepBatch);
	for(int i=m_PrepNext; i<end; i++)
	{
		const Cand& c = m_Gal[i];
		QVector3D col = ExpBlackbodyFast(c.temp);
		col = (col*.85f + QVector3D(1, 1, 1)*.15f)*c.flux*.03f;
		int sh = ExpShell(c.pos.length());
		float dm = hd.RandomMinMax(0, 1);
		float m = powf(MAX(.0001f, dm), -1.f/1.35f)/3.8f;
		if(m < 1.6f)
		{
			QVector3D hc = col*hazeScale;
			m_Glow[sh] << c.pos.x() << c.pos.y() << c.pos.z() << hc.x() << hc.y() << hc.z() << hazeSize;
		}
		else
		{
			QVector3D rc = col*MIN(m, 40.f)*.7f;
			m_Pts << c.pos.x() << c.pos.y() << c.pos.z() << rc.x() << rc.y() << rc.z() << glowSize
					<< ExpPointFlux(c.pos, rc, glowSize) << c.temp;
		}
	}
	m_HazeRand = hd.m_Next;
	m_PrepNext = end;
	if(m_PrepNext >= m_Gal.size())
	{
		m_Gal.clear();
		m_Gal.squeeze();
		m_Stage = StageField;
	}
}

void AuExpSky::Field()
{
	ExpDice d(m_Rand);
	if(m_Vol)
		for(int i=0; i<4; i++)
		{
			QVector3D p = m_In.trans + QVector3D(m_LookStars[i*4], m_LookStars[i*4 + 1], m_LookStars[i*4 + 2])*ExpNebRadius;
			Cand c = { m_LookStars[i*4 + 3]*2.5f, p, d.RandomMinMax(16000, 32000) };
			m_All << c;
		}
	m_Rand = d.m_Next;
	QVector<float> fl;
	for(int i=0; i<m_All.size(); i++)
		fl << m_All[i].flux;
	float spikeCut = 1000000000.f;
	if(!fl.isEmpty())
	{
		int idx = MAX(MIN(fl.size() - 1, (int)(fl.size()*.995f)), 0);
		std::nth_element(fl.begin(), fl.begin() + idx, fl.end());
		spikeCut = fl[idx];
	}
	{
		int ptCount = m_Pts.size()/9;
		QVector<int> order(ptCount);
		for(int i=0; i<ptCount; i++)
			order[i] = i;
		int keep = MIN(ptCount, ExpPointCap);
		if(keep < ptCount)
			std::nth_element(order.begin(), order.begin() + keep, order.end(),
					[this](int a, int b) { return m_Pts[a*9 + 7] > m_Pts[b*9 + 7]; });
		int merged = 0;
		for(int n=0; n<ptCount; n++)
		{
			const float* q = m_Pts.constData() + order[n]*9;
			QVector3D pos(q[0], q[1], q[2]);
			if(n < keep && q[7] >= ExpPointFloor)
			{
				Cand c = { q[7], pos, q[8] };
				m_All << c;
			}
			else
			{
				m_Glow[ExpShell(pos.length())] << q[0] << q[1] << q[2] << q[3]/9.f << q[4]/9.f << q[5]/9.f << q[6]*3.f;
				merged++;
			}
		}
		qInfo("AuExpSky::Field %d points %d merged", ptCount - merged, merged);
		m_Pts.clear();
		m_Pts.squeeze();
	}
	for(int i=0; i<m_All.size(); i++)
	{
		const Cand& c = m_All[i];
		QVector3D dir = c.pos.normalized();
		float tc = TempCoordinate(c.temp);
		float ext = c.pos.length() > 1.001f ? MAX(MIN(1.f, c.pos.length()/60.f), .05f) : 1.f;
		m_Live << dir.x() << dir.y() << dir.z() << c.flux << tc << ext;
		if(c.flux >= spikeCut)
			m_Spikes << dir.x() << dir.y() << dir.z() << c.flux << tc << ext;
	}
	m_All.clear();
	m_All.squeeze();
	const QVector3D& s = m_In.sector;
	m_StarSeed = (float)((quint32)(s.x()*31 + s.y()*17 + s.z()*7) & 0xffffu);
	m_FieldDen = 0.f;
	m_FieldRand = 0x51f1e1du ^ (quint32)(s.x()*37 + s.y()*101 + s.z()*13);
	m_FieldMoved = m_PrepNext = 0;
	m_Stage = StageStars;
}

void AuExpSky::StarChunk()
{
	ExpDice fd(m_FieldRand);
	float fk = .45f, f0 = powf(10.f, fk*5.f), f1 = powf(10.f, fk*9.f);
	const int fieldN = 56000;
	for(int i=0; i<PrepBatch && m_PrepNext < fieldN; i++)
	{
		QVector3D dir(fd.RandomMinMax(-1, 1), fd.RandomMinMax(-1, 1), fd.RandomMinMax(-1, 1));
		float len = dir.length();
		if(len > 1.f || len < .05f)
			continue;
		QVector3D u = dir/len;
		float core = MAX(0.f, QVector3D::dotProduct(u, m_CoreDir));
		float wz = expf(-u.z()*u.z()/(.05f + .04f*core))*(1.f + .9f*core*core);
		if(fd.RandomMinMax(0, 1) > (.32f + .68f*wz)/1.9f)
			continue;
		float mag = log10f(f0 + fd.RandomMinMax(0, 1)*(f1 - f0))/fk + .6f*fd.RandomMinMax(0, 1);
		float tc = TempCoordinate(ExpSpectralTemp(fd));
		m_PrepNext++;
		if(mag > 8.3f)
		{
			m_FieldMoved++;
			continue;
		}
		m_Live << u.x() << u.y() << u.z() << powf(10.f, -.4f*mag) << tc << 1.f;
	}
	m_FieldRand = fd.m_Next;
	if(m_PrepNext < fieldN)
		return;
	{
		int liveCount = m_Live.size()/6;
		QVector<int> idx(liveCount);
		for(int i=0; i<liveCount; i++)
			idx[i] = i;
		int nb = MIN(liveCount, 32);
		std::partial_sort(idx.begin(), idx.begin() + nb, idx.end(),
				[this](int a, int b) { return m_Live[a*6 + 3] > m_Live[b*6 + 3]; });
		m_Bright.clear();
		for(int i=0; i<nb; i++)
		{
			const float* q = m_Live.constData() + idx[i]*6;
			m_Bright << q[0] << q[1] << q[2] << fmodf(i*.618034f + .17f, 1.f);
		}
	}
	m_PrepNext = 0;
	m_FieldRand = 0x7a11u;
	m_FieldAcc = 0.;
	m_Stage = StageDensity;
}

void AuExpSky::DensityChunk()
{
	if(m_FieldMoved)
	{
		ExpDice md(m_FieldRand);
		int end = MIN(20000, m_PrepNext + (int)PrepBatch);
		for(int i=m_PrepNext; i<end; i++)
		{
			float z = md.RandomMinMax(-1, 1), ph = md.RandomMinMax(0, 6.2831853f), r = sqrtf(MAX(1.f - z*z, 0.f));
			QVector3D u(r*cosf(ph), r*sinf(ph), z);
			float core = MAX(0.f, QVector3D::dotProduct(u, m_CoreDir));
			m_FieldAcc += (.32f + .68f*expf(-z*z/(.05f + .04f*core))*(1.f + .9f*core*core))/1.9f;
		}
		m_PrepNext = end;
		m_FieldRand = md.m_Next;
		if(end < 20000)
			return;
		m_FieldDen = m_FieldMoved/(4.f*3.14159265f*(float)(m_FieldAcc/20000.));
	}
	m_PrepNext = 0;
	m_In.nebula.clear();
	m_Stage = StageNebula;
}

void AuExpSky::NebulaChunk()
{
	int count = m_In.nebulaCount;
	int end = MIN(count, m_PrepNext + 4*(int)PrepBatch);
	if(m_In.nebula.isEmpty() && count > 0)
		m_In.nebula.reserve(count*6);
	if(end > m_PrepNext && m_In.nebulaChunk)
		m_In.nebulaChunk(m_PrepNext, end - m_PrepNext, m_In.nebula);
	m_PrepNext = end;
	if(m_PrepNext >= count)
		m_Stage = StageUpload;
}

GLuint AuExpSky::NewTexture2D(int w, int h, GLenum format, bool mips)
{
	GLuint t = 0;
	m_RE.glGenTextures(1, &t);
	m_RE.glBindTexture(GL_TEXTURE_2D, t);
	GLenum base = format == GL_R16F ? GL_RED : GL_RGBA;
	m_RE.glTexImage2D(GL_TEXTURE_2D, 0, format, w, h, 0, base, GL_FLOAT, 0);
	m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mips ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
	m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	m_RE.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	if(mips)
		m_RE.glGenerateMipmap(GL_TEXTURE_2D);
	return t;
}

GLuint AuExpSky::UploadBuffer(const QVector<float>& data)
{
	if(data.isEmpty())
		return 0;
	GLuint vbo = 0;
	m_RE.glGenBuffers(1, &vbo);
	m_RE.glBindBuffer(GL_ARRAY_BUFFER, vbo);
	m_RE.glBufferData(GL_ARRAY_BUFFER, data.size()*sizeof(float), data.constData(), GL_STATIC_DRAW);
	return vbo;
}

void AuExpSky::SetInstanceVao(GLuint& vao, GLuint vbo, int first)
{
	ExpShared& s = ExpSharedState();
	if(!vao)
		m_RE.glGenVertexArrays(1, &vao);
	m_RE.glBindVertexArray(vao);
	m_RE.glBindBuffer(GL_ARRAY_BUFFER, s.corner);
	m_RE.glEnableVertexAttribArray(0);
	m_RE.glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
	m_RE.glBindBuffer(GL_ARRAY_BUFFER, vbo);
	m_RE.glEnableVertexAttribArray(1);
	m_RE.glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 6*sizeof(float), (void*)(first*6*sizeof(float)));
	s.divisor(1, 1);
	m_RE.glEnableVertexAttribArray(2);
	m_RE.glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 6*sizeof(float), (void*)((first*6 + 4)*sizeof(float)));
	s.divisor(2, 1);
	m_RE.glBindVertexArray(0);
}

bool AuExpSky::Upload()
{
	ExpKeep keep(m_RE);
	while(m_RE.glGetError() != GL_NO_ERROR)
		;
	m_StarPane = MAX(16, m_Pane/8);
	m_StarLevel = m_Pane > 16 ? qRound(log2f(m_Pane/(float)m_StarPane)) : 0;
	m_RE.glGenTextures(1, &m_Cube);
	m_RE.glBindTexture(GL_TEXTURE_CUBE_MAP, m_Cube);
	for(int i=0; i<6; i++)
		m_RE.glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, 0, GL_RGBA16F, m_Pane, m_Pane, 0, GL_RGBA, GL_FLOAT, 0);
	m_RE.glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	m_RE.glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	m_RE.glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	m_RE.glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	m_RE.glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
	m_RE.glGenTextures(1, &m_StarCube);
	m_RE.glBindTexture(GL_TEXTURE_CUBE_MAP, m_StarCube);
	for(int i=0; i<6; i++)
		m_RE.glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, 0, GL_RGBA16F, m_StarPane, m_StarPane, 0, GL_RGBA, GL_FLOAT, 0);
	m_RE.glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	m_RE.glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	m_RE.glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	m_RE.glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	m_RE.glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
	for(int i=0; i<3; i++)
	{
		m_ETex[i] = NewTexture2D(m_Pane, m_Pane, GL_RGBA16F, false);
		m_TTex[i] = NewTexture2D(m_Pane, m_Pane, GL_R16F, false);
	}
	m_PTex = m_In.nebula.isEmpty() ? 0 : NewTexture2D(m_Pane, m_Pane, GL_RGBA16F, false);
	m_NTex = m_Vol ? NewTexture2D(m_NebRes, m_NebRes, GL_RGBA16F, false) : 0;
	m_STmp = NewTexture2D(m_Pane, m_Pane, GL_RGBA16F, true);
	m_RE.glGenFramebuffers(1, &m_Fbo);
	m_RE.glGenFramebuffers(2, m_BlitFbo);
	m_RE.glGenVertexArrays(1, &m_BakeVao);
	m_In.uniStars.clear();
	m_In.uniStars.squeeze();
	m_StarVbo = UploadBuffer(m_Live);
	m_StarCount = m_Live.size()/6;
	SetInstanceVao(m_StarVao, m_StarVbo, 0);
	m_SpikeVbo = UploadBuffer(m_Spikes);
	m_SpikeCount = m_Spikes.size()/6;
	if(m_SpikeVbo)
		SetInstanceVao(m_SpikeVao, m_SpikeVbo, 0);
	m_Live.clear();
	m_Live.squeeze();
	m_Spikes.clear();
	m_Spikes.squeeze();
	static const float cube[108] =
	{
		-1,-1,-1, 1,-1,-1, 1,1,-1, 1,1,-1, -1,1,-1, -1,-1,-1,
		-1,-1,1, 1,1,1, 1,-1,1, 1,1,1, -1,-1,1, -1,1,1,
		-1,-1,-1, -1,1,-1, -1,1,1, -1,1,1, -1,-1,1, -1,-1,-1,
		1,-1,-1, 1,-1,1, 1,1,1, 1,1,1, 1,1,-1, 1,-1,-1,
		-1,-1,-1, -1,-1,1, 1,-1,1, 1,-1,1, 1,-1,-1, -1,-1,-1,
		-1,1,-1, 1,1,-1, 1,1,1, 1,1,1, -1,1,1, -1,1,-1
	};
	float scaled[108];
	for(int i=0; i<108; i++)
		scaled[i] = cube[i]*1000000.f;
	m_RE.glGenVertexArrays(1, &m_SkyVao);
	m_RE.glGenBuffers(1, &m_SkyVbo);
	m_RE.glBindVertexArray(m_SkyVao);
	m_RE.glBindBuffer(GL_ARRAY_BUFFER, m_SkyVbo);
	m_RE.glBufferData(GL_ARRAY_BUFFER, sizeof(scaled), scaled, GL_STATIC_DRAW);
	m_RE.glEnableVertexAttribArray(0);
	m_RE.glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);
	m_RE.glBindVertexArray(0);
	m_RE.glGenVertexArrays(1, &m_NearVao);
	m_RE.glGenBuffers(1, &m_NearVbo);
	if(m_RE.glGetError() != GL_NO_ERROR)
	{
		Fail("bake targets");
		return false;
	}
	m_PrepNext = 0;
	m_Stage = StageShells;
	return true;
}

void AuExpSky::UploadShell()
{
	ExpKeep keep(m_RE);
	int sh = m_PrepNext;
	if(sh < 3)
	{
		const QVector<float>* lists[4] = { &m_Cloud[sh], &m_Hii[sh], &m_Glow[sh], &m_Dust[sh] };
		for(int k=0; k<4; k++)
		{
			m_ShellVbo[sh][k] = UploadBuffer(*lists[k]);
			m_ShellCount[sh][k] = lists[k]->size()/7;
		}
		m_Cloud[sh].clear();
		m_Hii[sh].clear();
		m_Glow[sh].clear();
		m_Dust[sh].clear();
		m_Cloud[sh].squeeze();
		m_Hii[sh].squeeze();
		m_Glow[sh].squeeze();
		m_Dust[sh].squeeze();
	}
	else
	{
		m_NebVbo = UploadBuffer(m_In.nebula);
		m_NebCount = m_In.nebula.size()/6;
		m_In.nebula.clear();
		m_In.nebula.squeeze();
	}
	m_PrepNext++;
	if(m_PrepNext > 3)
	{
		m_Face = 0;
		m_Step = 0;
		m_Stage = StageFaces;
	}
}

void AuExpSky::DrawQuads(GLuint vbo, int count, int stride, int sizeA, int sizeB)
{
	ExpShared& s = ExpSharedState();
	if(!vbo || count <= 0)
		return;
	m_RE.glBindVertexArray(m_BakeVao);
	m_RE.glBindBuffer(GL_ARRAY_BUFFER, s.corner);
	m_RE.glEnableVertexAttribArray(0);
	m_RE.glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
	s.divisor(0, 0);
	m_RE.glBindBuffer(GL_ARRAY_BUFFER, vbo);
	m_RE.glEnableVertexAttribArray(1);
	m_RE.glVertexAttribPointer(1, sizeA, GL_FLOAT, GL_FALSE, stride*sizeof(float), 0);
	s.divisor(1, 1);
	m_RE.glEnableVertexAttribArray(2);
	m_RE.glVertexAttribPointer(2, sizeB, GL_FLOAT, GL_FALSE, stride*sizeof(float), (void*)(sizeA*sizeof(float)));
	s.divisor(2, 1);
	m_RE.glDrawArraysInstanced(GL_TRIANGLES, 0, 6, count);
}

void AuExpSky::Face()
{
	ExpShared& s = ExpSharedState();
	ExpKeep keep(m_RE);
	AuMatrix4x4 projection;
	projection.Perspective(90*DEG2RAD, 1, .01, 100000);
	const AuMatrix4x4 model = ExpFaceModel(m_Face);
	float p[16], mv[16], pmv[16];
	ExpMatrix(projection, p);
	ExpMatrix(model, mv);
	ExpMatrix(projection*model, pmv);
	m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_Fbo);
	m_RE.glViewport(0, 0, m_Pane, m_Pane);
	m_RE.glDisable(GL_DEPTH_TEST);
	m_RE.glDisable(GL_CULL_FACE);
	m_RE.glDisable(GL_SCISSOR_TEST);
	m_RE.glDepthMask(GL_FALSE);
	m_RE.glBlendEquation(GL_FUNC_ADD);
	m_RE.glActiveTexture(GL_TEXTURE0);
	float zero[4] = { 0, 0, 0, 0 };
	if(m_Step < 3)
	{
		int sh = m_Step;
		m_RE.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_ETex[sh], 0);
		m_RE.glClearBufferfv(GL_COLOR, 0, zero);
		m_RE.glEnable(GL_BLEND);
		m_RE.glBlendFunc(GL_ONE, GL_ONE);
		m_RE.glBindTexture(GL_TEXTURE_2D, m_In.smokeTex);
		s.cloud.Use();
		s.cloud.UMat4("p", p);
		s.cloud.UMat4("mv", mv);
		s.cloud.U1i("tex", 0);
		s.cloud.U1i("absorb", 0);
		s.cloud.U1f("minAng", .035f);
		s.cloud.U1f("quadSize", 1.f);
		s.cloud.U1i("soft", 1);
		DrawQuads(m_ShellVbo[sh][0], m_ShellCount[sh][0], 7, 3, 4);
		s.cloud.U1i("soft", 0);
		s.cloud.U1f("quadSize", .45f);
		DrawQuads(m_ShellVbo[sh][1], m_ShellCount[sh][1], 7, 3, 4);
		s.glow.Use();
		s.glow.UMat4("pmv", pmv);
		s.glow.U1f("sizeScale", 1.6f/2048.f);
		DrawQuads(m_ShellVbo[sh][2], m_ShellCount[sh][2], 7, 3, 4);
		m_RE.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_TTex[sh], 0);
		m_RE.glClearBufferfv(GL_COLOR, 0, zero);
		s.cloud.Use();
		s.cloud.U1i("absorb", 1);
		s.cloud.U1f("quadSize", 1.35f);
		s.cloud.U1i("soft", 1);
		DrawQuads(m_ShellVbo[sh][3], m_ShellCount[sh][3], 7, 3, 4);
		m_Step = sh + 1;
		if(m_Step == 3 && !m_PTex)
			m_Step = 4;
		m_NebRow = 0;
		return;
	}
	if(m_Step == 3)
	{
		m_RE.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_PTex, 0);
		m_RE.glClearBufferfv(GL_COLOR, 0, zero);
		m_RE.glEnable(GL_BLEND);
		m_RE.glBlendFunc(GL_SRC_ALPHA, GL_ONE);
		AuMatrix4x4 nebModel(model);
		nebModel.Translate(AuPoint(m_In.trans.x(), m_In.trans.y(), m_In.trans.z()));
		float npmv[16];
		ExpMatrix(projection*nebModel, npmv);
		m_RE.glBindTexture(GL_TEXTURE_2D, m_In.nebulaTex);
		s.neb.Use();
		s.neb.UMat4("pmv", npmv);
		s.neb.U3f("right", (float)model[0], (float)model[4], (float)model[8]);
		s.neb.U3f("up", (float)model[1], (float)model[5], (float)model[9]);
		s.neb.U1f("quadSize", 4.f/300.f);
		s.neb.U1f("gain", m_Vol ? .06f : .9f);
		s.neb.U1i("tex", 0);
		DrawQuads(m_NebVbo, m_NebCount, 6, 3, 3);
		m_Step = 4;
		return;
	}
	if(m_Step == 4 && m_Vol)
	{
		March();
		return;
	}
	m_RE.glDisable(GL_BLEND);
	m_RE.glBindVertexArray(m_BakeVao);
	m_RE.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X + m_Face, m_Cube, 0);
	m_RE.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, m_STmp, 0);
	GLenum two[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
	m_RE.glDrawBuffers(2, two);
	for(int i=0; i<3; i++)
	{
		m_RE.glActiveTexture(GL_TEXTURE0 + i);
		m_RE.glBindTexture(GL_TEXTURE_2D, m_ETex[i]);
		m_RE.glActiveTexture(GL_TEXTURE3 + i);
		m_RE.glBindTexture(GL_TEXTURE_2D, m_TTex[i]);
	}
	m_RE.glActiveTexture(GL_TEXTURE6);
	m_RE.glBindTexture(GL_TEXTURE_2D, m_NTex ? m_NTex : m_ETex[0]);
	m_RE.glActiveTexture(GL_TEXTURE7);
	m_RE.glBindTexture(GL_TEXTURE_2D, m_PTex ? m_PTex : m_ETex[0]);
	m_RE.glActiveTexture(GL_TEXTURE0);
	s.composite.Use();
	static const char* const names[8] = { "e0", "e1", "e2", "t0", "t1", "t2", "neb", "nebP" };
	for(int i=0; i<8; i++)
		s.composite.U1i(names[i], i);
	float f2w[9];
	for(int c=0; c<3; c++)
		for(int r=0; r<3; r++)
			f2w[c*3 + r] = (float)model[r*4 + c];
	ExpDice sd(m_In.seed ^ (quint32)(m_In.sector.x()*31 + m_In.sector.y()*17 + m_In.sector.z()*5) ^ 0xabcdu);
	float so0 = sd.RandomMinMax(0, 50), so1 = sd.RandomMinMax(0, 50), so2 = sd.RandomMinMax(0, 50);
	s.composite.U1i("useP", m_PTex ? 1 : 0);
	s.composite.UMat3("faceToWorld", f2w);
	s.composite.U1i("useWarp", 1);
	s.composite.U1i("useNeb", m_Vol ? 1 : 0);
	s.composite.U3f("seedOff", so0, so1, so2);
	s.composite.U1f("warpFreq", 3.f);
	s.composite.U1f("warpAmp", 1.2f);
	s.composite.U1f("dustFreq", 7.f);
	s.composite.U3f("redden", .6f, .8f, 1.f);
	s.composite.U1i("aerial", 1);
	s.composite.U1i("volband", 1);
	s.composite.U1f("grain", MAX(MIN(1.f, (m_Pane - 1024)/1024.f), 0.f));
	s.composite.U1f("look", 1.f);
	s.composite.U1f("faceId", (float)m_Face);
	s.composite.U1i("grainPts", 0);
	m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
	GLenum one[1] = { GL_COLOR_ATTACHMENT0 };
	m_RE.glDrawBuffers(1, one);
	m_RE.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, 0, 0);
	m_RE.glBindTexture(GL_TEXTURE_2D, m_STmp);
	m_RE.glGenerateMipmap(GL_TEXTURE_2D);
	m_RE.glBindFramebuffer(GL_READ_FRAMEBUFFER, m_BlitFbo[0]);
	m_RE.glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_STmp, m_StarLevel);
	m_RE.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_BlitFbo[1]);
	m_RE.glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X + m_Face,
			m_StarCube, 0);
	m_RE.glBlitFramebuffer(0, 0, m_StarPane, m_StarPane, 0, 0, m_StarPane, m_StarPane, GL_COLOR_BUFFER_BIT, GL_NEAREST);
	m_Face++;
	m_Step = 0;
	if(m_Face >= 6)
		m_Stage = StageFinish;
}

void AuExpSky::March()
{
	ExpShared& s = ExpSharedState();
	ExpKeep keep(m_RE);
	const AuMatrix4x4 model = ExpFaceModel(m_Face);
	float f2w[9];
	for(int c=0; c<3; c++)
		for(int r=0; r<3; r++)
			f2w[c*3 + r] = (float)model[r*4 + c];
	int rows = MAX(16, m_NebRes/8);
	int n = MIN(rows, m_NebRes - m_NebRow);
	m_RE.glBindFramebuffer(GL_FRAMEBUFFER, m_Fbo);
	m_RE.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_NTex, 0);
	m_RE.glViewport(0, 0, m_NebRes, m_NebRes);
	m_RE.glEnable(GL_SCISSOR_TEST);
	m_RE.glScissor(0, m_NebRow, m_NebRes, n);
	m_RE.glDisable(GL_BLEND);
	m_RE.glDisable(GL_DEPTH_TEST);
	m_RE.glDisable(GL_CULL_FACE);
	m_RE.glDepthMask(GL_FALSE);
	m_RE.glBindVertexArray(m_BakeVao);
	s.march.Use();
	s.march.UMat3("faceToWorld", f2w);
	s.march.U3f("center", m_In.trans.x(), m_In.trans.y(), m_In.trans.z());
	s.march.U1f("radius", ExpNebRadius);
	s.march.U1i("shape", m_LookShape);
	s.march.U3f("colOuter", m_LookOuter.x(), m_LookOuter.y(), m_LookOuter.z());
	s.march.U3f("colCore", m_LookCore.x(), m_LookCore.y(), m_LookCore.z());
	s.march.U3f("scatterCol", m_LookScatter.x(), m_LookScatter.y(), m_LookScatter.z());
	s.march.U1f("kEmit", m_LookEmit*.3f);
	s.march.U1f("kScat", m_LookScat*.45f);
	s.march.U1i("dark", 1);
	s.march.U1f("kAbs", .6f);
	s.march.U1f("density", 4.f);
	s.march.U1f("threshold", m_LookThreshold);
	s.march.U3f("seedOff", m_LookSeed.x(), m_LookSeed.y(), m_LookSeed.z());
	s.march.U3f("axis", m_LookAxis.x(), m_LookAxis.y(), m_LookAxis.z());
	m_RE.glUniform4fv(s.march.Loc("starPos"), 4, m_LookStars);
	s.march.U1i("steps", m_NebSteps);
	s.march.U3f("redden", .6f, .8f, 1.f);
	s.march.U1i("detail", m_NebDetail);
	s.march.U1i("neb2", m_Neb2);
	s.march.U3f("colThird", m_LookThird.x(), m_LookThird.y(), m_LookThird.z());
	m_RE.glDrawArrays(GL_TRIANGLES, 0, 3);
	m_NebRow += n;
	if(m_NebRow >= m_NebRes)
		m_Step = 5;
}

void AuExpSky::Finish()
{
	{
		ExpKeep keep(m_RE);
		m_RE.glActiveTexture(GL_TEXTURE0);
		m_RE.glBindTexture(GL_TEXTURE_CUBE_MAP, m_Cube);
		m_RE.glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
		m_RE.glBindTexture(GL_TEXTURE_CUBE_MAP, m_StarCube);
		m_RE.glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
		int lv = 0;
		while((m_StarPane >> lv) > 16)
			lv++;
		int n = MAX(1, m_StarPane >> lv);
		GLint packAlign = 4, packBuffer = 0;
		m_RE.glGetIntegerv(GL_PACK_ALIGNMENT, &packAlign);
		m_RE.glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &packBuffer);
		m_RE.glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
		m_RE.glPixelStorei(GL_PACK_ALIGNMENT, 4);
		QVector<float> px(n*n*4);
		QVector<float> lum;
		for(int f=0; f<6; f++)
		{
			m_RE.glGetTexImage(GL_TEXTURE_CUBE_MAP_POSITIVE_X + f, lv, GL_RGBA, GL_FLOAT, px.data());
			for(int k=0; k<n*n; k++)
				lum << .2126f*px[k*4] + .7152f*px[k*4 + 1] + .0722f*px[k*4 + 2];
		}
		m_RE.glPixelStorei(GL_PACK_ALIGNMENT, packAlign);
		m_RE.glBindBuffer(GL_PIXEL_PACK_BUFFER, packBuffer);
		std::sort(lum.begin(), lum.end());
		m_GlMin = lum.isEmpty() ? 0.f : lum[lum.size()*9/10]*.15f;
	}
	FreeBake();
	bool ok = m_RE.glGetError() == GL_NO_ERROR;
	if(!ok)
	{
		Fail("bake unfinished");
		return;
	}
	{
		GLfloat most = 0.f;
		m_RE.glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &most);
		m_RE.glGetError();
		if(most > 1.f)
		{
			GLint was = 0;
			m_RE.glGetIntegerv(GL_TEXTURE_BINDING_CUBE_MAP, &was);
			m_RE.glBindTexture(GL_TEXTURE_CUBE_MAP, m_Cube);
			m_RE.glTexParameterf(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAX_ANISOTROPY_EXT, MIN(8.f, most));
			m_RE.glBindTexture(GL_TEXTURE_CUBE_MAP, was);
			m_RE.glGetError();
		}
	}
	m_Stage = StageReady;
	m_ReadyAt.start();
}

void AuExpSky::FreeBake()
{
	for(int i=0; i<3; i++)
	{
		if(m_ETex[i])
			m_RE.glDeleteTextures(1, &m_ETex[i]);
		if(m_TTex[i])
			m_RE.glDeleteTextures(1, &m_TTex[i]);
		m_ETex[i] = m_TTex[i] = 0;
		for(int k=0; k<4; k++)
		{
			if(m_ShellVbo[i][k])
				m_RE.glDeleteBuffers(1, &m_ShellVbo[i][k]);
			m_ShellVbo[i][k] = 0;
			m_ShellCount[i][k] = 0;
		}
	}
	if(m_PTex)
		m_RE.glDeleteTextures(1, &m_PTex);
	if(m_NTex)
		m_RE.glDeleteTextures(1, &m_NTex);
	m_NTex = 0;
	if(m_STmp)
		m_RE.glDeleteTextures(1, &m_STmp);
	if(m_Fbo)
		m_RE.glDeleteFramebuffers(1, &m_Fbo);
	if(m_BlitFbo[0])
		m_RE.glDeleteFramebuffers(2, m_BlitFbo);
	if(m_NebVbo)
		m_RE.glDeleteBuffers(1, &m_NebVbo);
	if(m_BakeVao)
		m_RE.glDeleteVertexArrays(1, &m_BakeVao);
	m_PTex = m_STmp = m_Fbo = m_NebVbo = m_BakeVao = 0;
	m_BlitFbo[0] = m_BlitFbo[1] = 0;
	m_NebCount = 0;
}

void AuExpSky::Continue()
{
	Touch();
	if(AuExpPost::Held())
		return;
	AuGpuPassScope gpuPass(AuPerfTimers::GP_ExpSkyBake);
	AuCpuDetailScope cpuBake(AuPerfTimers::CD_ExpSkyBake);
	QElapsedTimer budget;
	budget.start();
	for(;;)
	{
		const STAGE stage = m_Stage;
		Step();
		bool cpu = stage == StagePrep || stage == StageClusters || stage == StageHaze
				|| stage == StageStars || stage == StageDensity || stage == StageNebula;
		if(!cpu || m_Stage != stage || budget.elapsed() >= BudgetMs)
			break;
	}
}

void AuExpSky::Step()
{
	if(m_Stage == StagePrep)
		PrepChunk();
	else if(m_Stage == StageClusters)
		ClusterChunk();
	else if(m_Stage == StageRank)
		Rank();
	else if(m_Stage == StageHaze)
		HazeChunk();
	else if(m_Stage == StageField)
		Field();
	else if(m_Stage == StageStars)
		StarChunk();
	else if(m_Stage == StageDensity)
		DensityChunk();
	else if(m_Stage == StageNebula)
		NebulaChunk();
	else if(m_Stage == StageUpload)
		Upload();
	else if(m_Stage == StageShells)
		UploadShell();
	else if(m_Stage == StageFaces)
		Face();
	else if(m_Stage == StageFinish)
		Finish();
}

void AuExpSky::Release(AuOpenGLFunctions& gl)
{
	Q_UNUSED(gl);
	ExpOrder().removeAll(this);
	FreeBake();
	for(int i=0; i<3; i++)
	{
		m_Cloud[i].clear();
		m_Hii[i].clear();
		m_Glow[i].clear();
		m_Dust[i].clear();
	}
	m_Uni.clear();
	m_Gal.clear();
	m_Live.clear();
	m_Spikes.clear();
	m_Pts.clear();
	m_Bright.clear();
	m_Gal.clear();
	m_All.clear();
	m_Chunk.clear();
	m_In.nebula.clear();
	m_In.uniStars.clear();
	GLuint texs[2] = { m_Cube, m_StarCube };
	for(int i=0; i<2; i++)
		if(texs[i])
			m_RE.glDeleteTextures(1, &texs[i]);
	GLuint vbos[4] = { m_StarVbo, m_SpikeVbo, m_NearVbo, m_SkyVbo };
	for(int i=0; i<4; i++)
		if(vbos[i])
			m_RE.glDeleteBuffers(1, &vbos[i]);
	GLuint vaos[4] = { m_StarVao, m_SpikeVao, m_NearVao, m_SkyVao };
	for(int i=0; i<4; i++)
		if(vaos[i])
			m_RE.glDeleteVertexArrays(1, &vaos[i]);
	m_Cube = m_StarCube = 0;
	m_StarVbo = m_SpikeVbo = m_NearVbo = m_SkyVbo = 0;
	m_StarVao = m_SpikeVao = m_NearVao = m_SkyVao = 0;
	m_StarCount = m_SpikeCount = 0;
	m_Stage = StageIdle;
}

GLuint AuExpSky::CurrentCube(float& maxLod)
{
	const QList<AuExpSky*>& order = ExpOrder();
	if(order.isEmpty() || !order.first()->Ready() || !order.first()->m_Cube)
		return 0;
	maxLod = log2f((float)MAX(1, order.first()->m_Pane));
	return order.first()->m_Cube;
}

void AuExpSky::EyeRotation(float* rows)
{
	for(int a=0; a<3; a++)
	{
		for(int i=0; i<3; i++)
			rows[4*a + i] = s_EyeFromCube[3*a + i];
		rows[4*a + 3] = 0.f;
	}
}

int AuExpSky::BrightStars(float* out, int maxCount)
{
	if(s_BrightFrame != AuExpPost::FrameNo() || !out)
		return 0;
	int n = MAX(MIN(32, MIN(s_BrightCount, maxCount)), 0);
	memcpy(out, s_Bright, n*4*sizeof(float));
	return n;
}

float AuExpSky::Fade() const
{
	if(m_Stage != StageReady)
		return 0.f;
	double t = m_ReadyAt.elapsed()/1000.;
	return (float)MAX(MIN(1., t), 0.);
}

void AuExpSky::SkyUniforms(AuExpProgram& p, int adaptUnit)
{
	GLuint adapt = AuExpPost::AdaptTexture();
	m_RE.glActiveTexture(GL_TEXTURE0 + adaptUnit);
	m_RE.glBindTexture(GL_TEXTURE_2D, adapt);
	p.U1i("adapt", adaptUnit);
	p.U1i("autoExp", adapt ? 1 : 0);
	p.U2f("evRange", AuExpPost::EvMin(), AuExpPost::EvMax());
	p.U1f("skyCap", ExpSkyCap);
}

void AuExpSky::Draw(const AuMatrix4x4& projection, const AuMatrix4x4& model, float opacity)
{
	if(m_Stage != StageReady || !AuExpPost::FrameActive())
		return;
	AuGpuPassScope gpuPass(AuPerfTimers::GP_ExpSky);
	ExpShared& s = ExpSharedState();
	ExpKeep keep(m_RE);
	float fade = Fade();
	GLint vp[4] = { 0, 0, 1, 1 };
	m_RE.glGetIntegerv(GL_VIEWPORT, vp);
	float h = (float)MAX(1, vp[3]), w = (float)MAX(1, vp[2]);
	float pixA = 2.f/(MAX(.000001f, (float)fabs(projection[5]))*h);
	float p[16], mv[16], pr[16];
	const AuMatrix4x4 rot = ExpRotationOnly(model);
	for(int a=0; a<3; a++)
	{
		AuPoint axis = rot.Project(a == 0 ? 1.f : 0.f, a == 1 ? 1.f : 0.f, a == 2 ? 1.f : 0.f);
		s_EyeFromCube[3*a] = (float)axis.x;
		s_EyeFromCube[3*a + 1] = (float)axis.y;
		s_EyeFromCube[3*a + 2] = (float)axis.z;
	}
	ExpMatrix(projection, p);
	ExpMatrix(rot, mv);
	ExpMatrix(projection*rot, pr);
	{
		int nb = MIN(m_Bright.size()/4, 32);
		for(int i=0; i<nb; i++)
		{
			const float* q = m_Bright.constData() + i*4;
			AuPoint d = rot.Project(q[0], q[1], q[2]);
			s_Bright[i*4] = (float)d.x;
			s_Bright[i*4 + 1] = (float)d.y;
			s_Bright[i*4 + 2] = (float)d.z;
			s_Bright[i*4 + 3] = q[3];
		}
		s_BrightCount = nb;
		s_BrightFrame = AuExpPost::FrameNo();
	}
	m_RE.glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
	m_RE.glDisable(GL_DEPTH_TEST);
	m_RE.glDepthMask(GL_FALSE);
	m_RE.glDisable(GL_CULL_FACE);
	m_RE.glBlendEquation(GL_FUNC_ADD);
	if(fade < 1.f)
	{
		m_RE.glEnable(GL_BLEND);
		m_RE.glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
	}
	else
		m_RE.glDisable(GL_BLEND);
	s.box.Use();
	SkyUniforms(s.box, 3);
	m_RE.glActiveTexture(GL_TEXTURE2);
	m_RE.glBindTexture(GL_TEXTURE_CUBE_MAP, m_StarCube);
	m_RE.glActiveTexture(GL_TEXTURE1);
	m_RE.glBindTexture(GL_TEXTURE_3D, s.detail);
	m_RE.glActiveTexture(GL_TEXTURE0);
	m_RE.glBindTexture(GL_TEXTURE_CUBE_MAP, m_Cube);
	s.box.UMat4("p", p);
	s.box.UMat4("mv", mv);
	s.box.U1i("tex", 0);
	s.box.U1i("texDetail", 1);
	s.box.U1i("starTex", 2);
	s.box.U1f("opacity", opacity);
	s.box.U1f("fade", fade);
	s.box.U1f("lift", 1.f);
	s.box.U3f("liftColor", .0010f, .0011f, .0016f);
	s.box.U3f("coreDir", m_CoreDir.x(), m_CoreDir.y(), m_CoreDir.z());
	s.box.U1f("starK", 1.f);
	s.box.U1f("pixA", pixA);
	s.box.U1f("starSig", MAX(.7f*h/1080.f, .6f));
	s.box.U1f("fieldSig", MAX(.85f*h/1080.f, .6f));
	s.box.U1f("fieldDen", m_FieldDen);
	s.box.U1f("fieldGain", 40.f);
	s.box.U1f("starSeed", m_StarSeed);
	s.box.U1f("glMin", m_GlMin);
	s.box.U1i("starSrc", 1);
	s.box.U1f("starClump", 1.f);
	s.box.U1i("starKeep", 1);
	{
		float fovDeg = (float)(2.*atan(1./MAX(.000001, fabs(projection[5])))/DEG2RAD);
		float gain = (h/MAX(.001f, fovDeg))/(m_Pane/90.f);
		float k = MAX(MIN(1.f, (gain - .9f)/.8f), 0.f)*.85f;
		s.box.U1f("detailK", k);
		s.box.U1f("detailLod", 1.6f);
		s.box.U1f("detailMin", k > 0.f ? .03f : 1e30f);
		s.box.U1i("detailFlow", 1);
	}
	if(m_Vol)
		AuExpPost::SetNebula();
	m_RE.glBindVertexArray(m_SkyVao);
	m_RE.glDrawArrays(GL_TRIANGLES, 0, 36);
	if(m_StarCount <= 0)
		return;
	m_RE.glEnable(GL_BLEND);
	m_RE.glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE);
	s.star.Use();
	SkyUniforms(s.star, 3);
	m_RE.glActiveTexture(GL_TEXTURE1);
	m_RE.glBindTexture(GL_TEXTURE_CUBE_MAP, m_Cube);
	m_RE.glActiveTexture(GL_TEXTURE0);
	m_RE.glBindTexture(GL_TEXTURE_1D, s.blackbody);
	s.star.UMat4("pr", pr);
	s.star.U2f("viewport", w, h);
	s.star.U1i("blackbody", 0);
	s.star.U1i("sky", 1);
	s.star.U1f("sigma", MAX(.85f*h/1080.f, .6f));
	s.star.U1i("dimDesat", 2);
	s.star.U1f("glareFloor", .03f);
	s.star.U1f("glareK", .05f);
	s.star.U1f("glareR", 2.2f);
	s.star.U1f("gain", 40.f);
	s.star.U1f("saturation", 1.35f);
	s.star.U1f("spikeK", .35f);
	s.star.U1f("spikeLen", 5.f);
	s.star.U1i("mode", 0);
	s.star.U1i("nearMode", 0);
	s.star.U3f("redden", .6f, .8f, 1.f);
	s.star.U1i("extinct", 1);
	s.star.U1f("opacity", opacity*fade);
	m_RE.glBindVertexArray(m_StarVao);
	m_RE.glDrawArraysInstanced(GL_TRIANGLES, 0, 6, m_StarCount);
	if(m_SpikeCount > 0)
	{
		s.star.U1i("mode", 1);
		m_RE.glBindVertexArray(m_SpikeVao);
		m_RE.glDrawArraysInstanced(GL_TRIANGLES, 0, 6, m_SpikeCount);
	}
}

void AuExpSky::DrawNear(const AuMatrix4x4& projection, const AuMatrix4x4& model, float opacity, const QVector<float>& stars)
{
	if(m_Stage != StageReady || !AuExpPost::FrameActive() || stars.isEmpty())
		return;
	ExpShared& s = ExpSharedState();
	ExpKeep keep(m_RE);
	GLint vp[4] = { 0, 0, 1, 1 };
	m_RE.glGetIntegerv(GL_VIEWPORT, vp);
	float h = (float)MAX(1, vp[3]), w = (float)MAX(1, vp[2]);
	int count = stars.size()/NearStride;
	QVector<float> inst;
	QVector<float> spikes;
	inst.reserve(count*6);
	for(int i=0; i<count; i++)
	{
		const float* q = stars.constData() + i*NearStride;
		inst << q[0] << q[1] << q[2] << q[3] << q[4] << 0.f;
		if(q[3] > 6.1f*28.f)
			spikes << q[0] << q[1] << q[2] << q[3] << q[4] << 0.f;
	}
	int all = inst.size()/6;
	inst << spikes;
	m_RE.glBindBuffer(GL_ARRAY_BUFFER, m_NearVbo);
	m_RE.glBufferData(GL_ARRAY_BUFFER, inst.size()*sizeof(float), inst.constData(), GL_STREAM_DRAW);
	SetInstanceVao(m_NearVao, m_NearVbo, 0);
	float pr[16];
	ExpMatrix(projection*ExpRotationOnly(model), pr);
	m_RE.glDisable(GL_DEPTH_TEST);
	m_RE.glDepthMask(GL_FALSE);
	m_RE.glDisable(GL_CULL_FACE);
	m_RE.glEnable(GL_BLEND);
	m_RE.glBlendEquation(GL_FUNC_ADD);
	m_RE.glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE);
	s.star.Use();
	SkyUniforms(s.star, 3);
	m_RE.glActiveTexture(GL_TEXTURE1);
	m_RE.glBindTexture(GL_TEXTURE_CUBE_MAP, m_Cube);
	m_RE.glActiveTexture(GL_TEXTURE0);
	m_RE.glBindTexture(GL_TEXTURE_1D, s.blackbody);
	s.star.UMat4("pr", pr);
	s.star.U2f("viewport", w, h);
	s.star.U1i("blackbody", 0);
	s.star.U1i("sky", 1);
	s.star.U1f("sigma", MAX(.85f*h/1080.f, .6f));
	s.star.U1i("dimDesat", 2);
	s.star.U1f("glareFloor", .03f);
	s.star.U1f("glareK", .05f);
	s.star.U1f("glareR", 2.2f);
	s.star.U1f("gain", 40.f);
	s.star.U1f("saturation", 1.35f);
	s.star.U1f("spikeLen", 5.f);
	s.star.U3f("redden", .6f, .8f, 1.f);
	s.star.U1i("extinct", 0);
	s.star.U1i("nearMode", 1);
	s.star.U1f("opacity", opacity*Fade());
	s.star.U1i("mode", 0);
	s.star.U1f("spikeK", .35f);
	m_RE.glBindVertexArray(m_NearVao);
	m_RE.glDrawArraysInstanced(GL_TRIANGLES, 0, 6, all);
	if(spikes.size() > 0)
	{
		SetInstanceVao(m_NearVao, m_NearVbo, all);
		s.star.U1i("mode", 1);
		s.star.U1f("spikeK", .2f);
		m_RE.glBindVertexArray(m_NearVao);
		m_RE.glDrawArraysInstanced(GL_TRIANGLES, 0, 6, spikes.size()/6);
	}
}
