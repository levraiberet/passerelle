// Essai Direct3D 9 : shaders 3.0 (boucle, registres constants, texture) et 2.0.
float4x4 mvp : register(c0);
float4 lumiere : register(c4);
float4 table[4] : register(c5);
int tours;
bool inverse : register(b0);
sampler2D image : register(s0);
struct Entree { float3 pos : POSITION; float3 n : NORMAL; float2 uv : TEXCOORD0; };
struct Lien { float4 pos : POSITION; float2 uv : TEXCOORD0; float3 n : TEXCOORD1; float4 col : COLOR0; };
Lien vs(Entree e) {
	Lien s;
	s.pos = mul(float4(e.pos, 1), mvp);
	s.uv = e.uv;
	s.n = e.n;
	float4 c = 0;
	[loop] for (int i = 0; i < tours; i++) c += table[i] * saturate(dot(e.n, table[i].xyz * 2 - 1) + 0.6);
	s.col = float4(c.rgb * 0.5 + 0.3, 1);
	return s;
}
float4 ps(Lien l) : COLOR0 {
	float d = saturate(dot(normalize(l.n), normalize(lumiere.xyz)));
	float4 t = tex2D(image, l.uv * 2);
	float3 r = t.rgb * l.col.rgb * (0.3 + 0.7 * d);
	r = lerp(r, frac(l.uv.xyx * 4), 0.2);
	if (inverse) r = r.bgr;
	float s, co;
	sincos(l.uv.x * 6, s, co);
	r += float3(s, co, s * co) * 0.08;
	clip(length(l.uv - 0.5) - 0.12);
	return float4(r + pow(abs(d), 8) * 0.3, 1);
}
Lien vs_deux(Entree e) {
	Lien s;
	s.pos = mul(float4(e.pos, 1), mvp);
	s.uv = e.uv;
	s.n = e.n;
	s.col = float4(abs(e.n) * 0.5 + 0.5, 1);
	return s;
}
float4 ps_deux(Lien l) : COLOR0 {
	float4 t = tex2D(image, l.uv);
	float d = saturate(dot(l.n, lumiere.xyz));
	return float4(t.rgb * l.col.rgb * (0.4 + 0.6 * d), 1);
}
