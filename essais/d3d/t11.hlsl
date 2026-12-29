// Essai Direct3D 11 : cube texture, triangle sans tampon, et un shader qui passe par beaucoup d'instructions.
cbuffer Cadre : register(b0) { float4x4 mvp; float4 teinte; float4 table[8]; uint4 entiers; };
struct Entree { float3 pos : POSITION; float2 uv : TEXCOORD0; float4 col : COLOR0; };
struct Lien { float4 pos : SV_Position; float2 uv : TEXCOORD0; float4 col : COLOR0; nointerpolation uint face : FACE; };
Texture2D image : register(t0);
SamplerState lisse : register(s0);
Lien vs(Entree e, uint n : SV_VertexID) {
	Lien s;
	s.pos = mul(float4(e.pos, 1), mvp);
	s.uv = e.uv;
	s.col = e.col;
	s.face = n / 6;
	return s;
}
float4 ps(Lien l) : SV_Target { return image.Sample(lisse, l.uv) * l.col * teinte; }
Lien vs_tri(uint n : SV_VertexID, uint i : SV_InstanceID) {
	static const float2 p[3] = { float2(0, 0.8), float2(0.8, -0.7), float2(-0.8, -0.7) };
	static const float3 c[3] = { float3(1, 0, 0), float3(0, 0, 1), float3(0, 1, 0) };
	Lien s;
	s.pos = float4(p[n % 3] * (i ? 0.45 : 1) + float2(i * 0.5, i * 0.4), 0.5 - i * 0.1, 1);
	s.uv = 0;
	s.col = float4(c[n % 3], i ? 0.6 : 1);
	s.face = i;
	return s;
}
float4 ps_tri(Lien l) : SV_Target { return l.col; }
float4 ps_calc(Lien l) : SV_Target {
	float2 q = l.uv;
	uint x = (uint)l.pos.x, y = (uint)l.pos.y;
	float4 r = 0;
	int bande = (int)(q.y * 6);
	[branch] if (bande == 0) {
		uint h = x * 2654435761u ^ (y >> 3);
		r = float4((h >> 24) / 255.0, ((h >> 8) & 255) / 255.0, countbits(x) / 16.0, 1);
	} else if (bande == 1) {
		float s, c;
		sincos(q.x * 12.566, s, c);
		r = float4(s * 0.5 + 0.5, c * 0.5 + 0.5, frac(q.x * 5), 1);
	} else if (bande == 2) {
		float t = 0;
		[loop] for (uint i = 0; i < entiers.x; i++) { if (i == entiers.y) continue; t += table[i & 7].x; }
		r = float4(t, table[(x / 40) % 8].y, table[(x / 40) % 8].z, 1);
	} else if (bande == 3) {
		[forcecase] switch (x / 64) {
		case 0: r = float4(1, 0.5, 0, 1); break;
		case 1: r = float4(sqrt(q.x), rsqrt(q.x + 1), rcp(q.x + 1), 1); break;
		case 2: r = float4(pow(q.x, 2.2), exp(-q.x), log(q.x + 1), 1); break;
		default: r = float4(saturate(q.x * 3 - 2), abs(-q.x), max(q.x, 0.9), 1); break;
		}
	} else if (bande == 4) {
		int a = (int)x - 160;
		uint w, h;
		image.GetDimensions(w, h);
		float4 t = image.Load(int3(x % w, y % h, 0));
		r = float4(t.rgb * float3(a < 0 ? 1.0 : 0.5, (uint)abs(a) % 7 / 7.0, min(a, 40) / 40.0), 1);
	} else {
		if (((x / 8) + (y / 8)) % 2 == 0) discard;
		r = float4(image.SampleLevel(lisse, q * 2, 0).rgb, f16tof32(f32tof16(q.x)));
		r.a = 1;
	}
	return r * teinte;
}
