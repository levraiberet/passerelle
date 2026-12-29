// Direct3D 11 : shaders de calcul (tampons structures et bruts, memoire de groupe, atomiques, images) et de geometrie.
struct P { float2 pos; uint col; float r; };
StructuredBuffer<P> entree : register(t0);
RWStructuredBuffer<uint> sortie : register(u0);
RWByteAddressBuffer brut : register(u1);
RWTexture2D<float4> image : register(u2);
RWTexture2D<uint> compte : register(u3);
cbuffer C : register(b0) { uint biais; uint3 vide; };
groupshared uint part[64];
[numthreads(64, 1, 1)]
void cs_somme(uint3 id : SV_DispatchThreadID, uint li : SV_GroupIndex, uint3 g : SV_GroupID) {
	part[li] = id.x * id.x;
	GroupMemoryBarrierWithGroupSync();
	uint s = 0;
	for (uint i = 0; i <= li; i++) s += part[i];
	uint nb, pas;
	entree.GetDimensions(nb, pas);
	sortie[id.x] = s + (uint)entree[id.x % nb].pos.x + biais + g.x * 1000000 + pas;
	brut.InterlockedAdd(0, id.x);
	brut.InterlockedMax(4, id.x * 3);
	brut.InterlockedMin(8, id.x + 5);
	brut.InterlockedOr(12, 1u << (id.x & 31));
	brut.Store(16 + id.x * 4, id.x ^ entree[1].col);
}
[numthreads(8, 8, 1)]
void cs_image(uint3 id : SV_DispatchThreadID) {
	image[id.xy] = float4(id.x / 320.0, id.y / 240.0, (id.x / 16 + id.y / 16) & 1, 1);
	InterlockedAdd(compte[uint2(id.x % 4, 0)], 1);
}
[numthreads(4, 1, 1)]
void cs_relit(uint3 id : SV_DispatchThreadID) { sortie[id.x] = compte[uint2(id.x, 0)] + compte[uint2(0, 0)]; }
struct V { float4 pos : SV_Position; float4 col : COLOR; float t : TAILLE; };
struct G { float4 pos : SV_Position; float4 col : COLOR; float2 uv : TEXCOORD; };
V vs_pt(uint i : SV_VertexID) {
	V v;
	float a = i * 0.785398;
	v.pos = float4(cos(a) * 0.65, sin(a) * 0.7, 0, 1);
	v.col = float4((i & 1) != 0, (i & 2) != 0, (i & 4) != 0, 1) * 0.7 + 0.3;
	v.t = 0.05 + 0.012 * i;
	return v;
}
[maxvertexcount(4)]
void gs_point(point V p[1], uint n : SV_PrimitiveID, inout TriangleStream<G> s) {
	for (uint k = 0; k < 4; k++) {
		G g;
		float2 c = float2(k & 1, k >> 1);
		g.pos = p[0].pos + float4((c - 0.5) * p[0].t * 2, 0, 0);
		g.col = p[0].col * ((n & 1) != 0 ? 0.6 : 1);
		g.uv = c;
		s.Append(g);
	}
}
[maxvertexcount(6)]
void gs_tri(triangle V t[3], inout TriangleStream<G> s) {
	float4 m = (t[0].pos + t[1].pos + t[2].pos) / 3;
	for (int c = 0; c < 2; c++) {
		for (int k = 0; k < 3; k++) {
			G g;
			g.pos = lerp(t[k].pos, m, 0.55 + 0.2 * c) * float4(c ? -1 : 1, c ? -1 : 1, 1, 1);
			g.col = t[k].col;
			g.uv = float2(k == 1, k == 2);
			s.Append(g);
		}
		s.RestartStrip();
	}
}
float4 ps_gs(G g) : SV_Target { return float4(g.col.rgb * (0.5 + 0.5 * g.uv.x), 1); }
