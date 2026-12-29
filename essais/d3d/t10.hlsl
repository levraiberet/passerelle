// Direct3D 10 : shaders 4.0 (tampon constant, texture, geometrie).
cbuffer C : register(b0) { float4x4 mvp; float4 teinte; };
Texture2D image : register(t0);
SamplerState s : register(s0);
struct E { float3 pos : POSITION; float2 uv : TEXCOORD; };
struct L { float4 pos : SV_Position; float2 uv : TEXCOORD; };
L vs(E e) { L l; l.pos = mul(float4(e.pos, 1), mvp); l.uv = e.uv; return l; }
[maxvertexcount(3)]
void gs(triangle L t[3], inout TriangleStream<L> o) {
	float4 m = (t[0].pos + t[1].pos + t[2].pos) / 3;
	for (int k = 0; k < 3; k++) { L l = t[k]; l.pos = lerp(t[k].pos, m, 0.12); o.Append(l); }
}
float4 ps(L l) : SV_Target { return image.Sample(s, l.uv) * teinte; }
