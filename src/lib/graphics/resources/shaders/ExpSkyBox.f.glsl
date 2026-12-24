// Copyright (c) 2026 OpenShores

#version 150

uniform float							opacity;
uniform float							fade;
uniform samplerCube						tex;
uniform float							lift;
uniform vec3							liftColor;
uniform vec3							coreDir;
uniform sampler3D						texDetail;
uniform float							detailK;
uniform float							detailLod;
uniform float							detailMin;
uniform int								detailFlow;
uniform float							starK;
uniform float							pixA;
uniform float							starSig;
uniform float							fieldSig;
uniform float							fieldDen;
uniform float							fieldGain;
uniform float							starSeed;
uniform float							glMin;
uniform samplerCube						starTex;
uniform int								starSrc;
uniform float							starClump;
uniform int								starKeep;

in vec3									vertTexCoord;
flat in float							skyK;
out vec4								fragColor;

vec4 hash4(vec2 p, float l)
{
	vec4 p4 = fract(vec4(p.xyxy + l) * vec4(.1031, .1030, .0973, .1099));
	p4 += dot(p4, p4.wzxy + 33.33);
	return fract((p4.xxyz + p4.yzzw) * p4.zywx);
}
vec3 starTint(float h)
{
	return h < .3 ? vec3(.86, .93, 1.15) : h < .75 ? vec3(1.02, 1., .96) : h < .93 ? vec3(1.1, .98, .84) : vec3(1.18, .92, .74);
}
vec3 bandLayer(vec2 uv, float fi, float k, float jf, bool keep, float clump, inout float cut)
{
	float N = 128. * exp2(jf);
	float cpx = 2. / N * k / pixA;
	float v = keep ? 1. : smoothstep(2., 4., cpx) * (1. - smoothstep(8., 12., cpx));
	float fj = jf < .5 ? .025 : jf < 1.5 ? .04 : .06;
	if(!keep)
		cut += v * fj;
	bool kb = starKeep != 0 && jf < .5;
	if(v <= 0. && !kb)
		return vec3(0.);
	float pk = .6 + .05 * jf;
	vec2 g = (uv * .5 + .5) * N;
	vec2 ci = floor(g);
	vec4 h = hash4(ci, fi * 211.7 + jf * 37.9 + starSeed);
	if(h.x >= min(pk * clump, .95))
		return vec3(0.);
	vec2 dp = (g - ci - (starClump > 0. ? .15 + .7 * h.yz : .25 + .5 * h.yz)) * cpx;
	float r2 = dot(dp, dp), sg = 2. * starSig * starSig;
	if(r2 >= 9. * sg)
		return vec3(0.);
	float b = min(pow(max(h.w, 1e-6), -.5556), 60.);
	float vb = kb ? max(v, smoothstep(4., 7., b)) : v;
	if(keep)
		vb *= smoothstep(4., 7., b);
	return starTint(fract(h.w * 61.3 + h.x * 7.1)) * b * exp(-r2 / sg) / (3.14159265 * sg) * vb * fj * cpx * cpx / (pk * 2.17);
}
void main()
{
	vec3 d = normalize(vertTexCoord);
	vec4 c4 = texture(tex, vertTexCoord);
	vec3 c = c4.rgb;
	vec3 m = detailK > 0. ? textureLod(tex, vertTexCoord, detailLod).rgb : vec3(0.);
	if(dot(m, vec3(1.)) > detailMin)
	{
		vec3 q = d*7.;
		float r;
		if(detailFlow != 0)
		{
			float ll = log2(max(dot(m, vec3(.2126, .7152, .0722)), 1e-7));
			float n1 = texture(texDetail, q*.6 + vec3(ll*.09, 0., 0.)).r;
			float n2 = texture(texDetail, q*1.4 + vec3(0., ll*.22 + n1*.6, 0.)).r;
			float n3 = texture(texDetail, q*3.6 + vec3(0., 0., ll*.45 + n2*.5)).r;
			float r1 = 1. - abs(n2*2. - 1.), r2 = 1. - abs(n3*2. - 1.);
			r = .62 + .38*(r1*r1*.7 + r2*r2*r2*.5 + n1*.3)*1.3 - .25;
		}
		else
		{
			float n1 = texture(texDetail, q).r;
			float n2 = texture(texDetail, q*2.7 + n1*.35).r;
			float n3 = texture(texDetail, q*7.3 + n2*.25).r;
			r = 1. - abs(n1*.5 + n2*.32 + n3*.18 - .5)*2.;
		}
		c = max(c + m*(mix(1., .5 + 1.2*r*r, detailK) - 1.), vec3(0.));
	}
	if(starK > 0. || fieldDen > 0.)
	{
		vec3 a = abs(d);
		bool fx = a.x >= a.y && a.x >= a.z, fy = !fx && a.y >= a.z;
		vec2 uv = fx ? d.yz / a.x : fy ? d.zx / a.y : d.xy / a.z;
		float fi = fx ? (d.x > 0. ? 0. : 1.) : fy ? (d.y > 0. ? 2. : 3.) : (d.z > 0. ? 4. : 5.);
		float k = pow(1. + dot(uv, uv), -.75);
		vec3 sc = starSrc != 0 ? textureLod(starTex, vertTexCoord, 0.).rgb : c;
		float gl = dot(sc, vec3(.2126, .7152, .0722));
		float core = max(dot(d, coreDir), 0.);
		float wz = exp(-d.z * d.z / (.05 + .04 * core)) * (1. + .9 * core * core);
		float j0 = max(ceil(log2(2. / 128. * k / pixA / 12.)), 0.);
		bool band = starK > 0. && gl > glMin;
		vec3 st = vec3(0.), sf = vec3(0.);
		float cut = 0.;
		float clump = 1.;
		if(band && starClump > 0.)
		{
			clump = exp2((texture(texDetail, d * 6.1 + .37).r - .5) * 5.5 * starClump);
		}
		{
			float N = 64.;
			float cpx = 2. / N * k / pixA;
			float ca = 2. / N * k;
			float pk = min(fieldDen * (.32 + .68 * wz) / 1.9 * ca * ca, .95);
			vec2 g = (uv * .5 + .5) * N;
			vec2 ci = floor(g);
			vec4 h = hash4(ci, fi * 211.7 + 3517.3 + starSeed);
			vec2 dp = (g - ci - .25 - .5 * h.yz) * cpx;
			float r2 = dot(dp, dp);
			float sg = 2. * fieldSig * fieldSig;
			if(h.x < pk && r2 < 9. * sg)
			{
				vec3 tint = mix(vec3(1.), starTint(fract(h.w * 61.3 + h.x * 7.1)), .5);
				float flux = pow(2630.27 + 18262.7 * h.w, -.888889);
				sf = tint * flux * fieldGain * exp(-r2 / sg) / (3.14159265 * sg);
			}
		}
		if(band)
		{
			st = bandLayer(uv, fi, k, j0, false, clump, cut) + bandLayer(uv, fi, k, j0 + 1., false, clump, cut);
			if(starKeep != 0 && j0 > .5)
				st += bandLayer(uv, fi, k, 0., true, clump, cut);
		}
		vec3 hue = mix(vec3(1.), sc / max(gl, 1e-9), .6);
		c = max(c - (starSrc != 0 ? min(sc, c) : c) * cut, vec3(0.)) + st * gl * hue * starK + sf * exp(-c4.a * vec3(.6, .8, 1.));
	}
	if(lift > 0.)
	{
		float toward = .5 + .5 * dot(d, coreDir);
		float plane = 1. - abs(d.z);
		c += liftColor * lift * (.35 + .65 * toward * toward) * (.5 + .5 * plane * plane);
	}
	c *= skyK*opacity;
	fragColor = vec4(pow(max(c, vec3(0.)), vec3(1./2.2)), fade);
}
