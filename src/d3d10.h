// Direct3D 10 et 10.1 par-dessus le 11 (inclus a la fin de d3d11.c, dont il appelle les fonctions). Le peripherique 10 reunit
// le peripherique et le contexte ; les objets sont ceux du 11 avec d'autres tables de methodes (ressources, vues, etats).
static WINAPI uint32_t d10_AddRef(Com *o) { retient(o->dev); return ((Device *)o->dev)->o.ref; }
static WINAPI uint32_t d10_Release(Com *o) { uint32_t n = ((Device *)o->dev)->o.ref - 1; lache(o->dev); return n; }
static WINAPI HR d10_QueryInterface(Com *o, const Guid *g, void **out) {
	if (est(g, 0) || est(g, 0x9b7e4c0f) || est(g, 0x9b7e4c8f)) { *out = o; retient(o->dev); return S_OK; }
	return dev_QueryInterface(o->dev, g, out); // IDXGIDevice
}
#define D10 Device *d = o->dev
#define CTX ((Context *)((Device *)o->dev)->ctx)
static Com *dix(Device *d) { return d->dix; }
// objet cree par le 11 : table et identifiant du 10
static HR en10(HR r, void *obj, void *const *vt, uint32_t iid) {
	if (r == S_OK && obj) { Com *c = *(Com **)obj; c->vt = vt; c->iid = iid; }
	return r;
}
static WINAPI void o10_GetDevice(Com *o, void **out) { *out = dix(o->dev); retient(o->dev); }

// --- creations ---
typedef struct { unsigned octets, usage, bind, cpu, misc; } Buf10Desc;
static WINAPI HR d10_CreateBuffer(Com *o, const Buf10Desc *b, const Init *init, Res **out) {
	D10;
	if (!b) return E_INVALIDARG;
	BufferDesc v = {b->octets, b->usage, b->bind, b->cpu, b->misc, 0};
	return en10(dev_CreateBuffer(d, &v, init, out), out, vt_ID3D10Buffer, 0x9b7e4c02);
}
static WINAPI HR d10_CreateTexture1D(Com *o, const unsigned *v, const Init *init, Res **out) { D10; return en10(dev_CreateTexture1D(d, v, init, out), out, vt_ID3D10Texture1D, 0x9b7e4c03); }
static WINAPI HR d10_CreateTexture2D(Com *o, const Tex2DDesc *v, const Init *init, Res **out) { D10; return en10(dev_CreateTexture2D(d, v, init, out), out, vt_ID3D10Texture2D, 0x9b7e4c04); }
static WINAPI HR d10_CreateTexture3D(Com *o, const unsigned *v, const Init *init, Res **out) { D10; return en10(dev_CreateTexture3D(d, v, init, out), out, vt_ID3D10Texture3D, 0x9b7e4c05); }
static WINAPI HR d10_CreateShaderResourceView(Com *o, Res *r, const unsigned *desc, View **out) { D10; return en10(dev_CreateShaderResourceView(d, r, desc, out), out, vt_ID3D10ShaderResourceView1, 0x9b7e4c07); }
static WINAPI HR d10_CreateRenderTargetView(Com *o, Res *r, const unsigned *desc, View **out) { D10; return en10(dev_CreateRenderTargetView(d, r, desc, out), out, vt_ID3D10RenderTargetView, 0x9b7e4c08); }
static WINAPI HR d10_CreateDepthStencilView(Com *o, Res *r, const unsigned *desc, View **out) {
	D10;
	unsigned v[6] = {0};
	if (desc) { v[0] = desc[0]; v[1] = desc[1]; memcpy(v + 3, desc + 2, 12); } // le 11 a des drapeaux en plus
	return en10(dev_CreateDepthStencilView(d, r, desc ? v : NULL, out), out, vt_ID3D10DepthStencilView, 0x9b7e4c09);
}
static WINAPI HR d10_CreateInputLayout(Com *o, const ElemDesc *e, unsigned n, const void *c, size_t t, Layout **out) { D10; return en10(dev_CreateInputLayout(d, e, n, c, t, out), out, vt_ID3D10InputLayout, 0x9b7e4c0b); }
static WINAPI HR d10_CreateVertexShader(Com *o, const void *c, size_t n, Sh **out) { D10; return en10(dev_CreateVertexShader(d, c, n, NULL, out), out, vt_ID3D10VertexShader, 0x9b7e4c0a); }
static WINAPI HR d10_CreateGeometryShader(Com *o, const void *c, size_t n, Sh **out) { D10; return en10(dev_CreateGeometryShader(d, c, n, NULL, out), out, vt_ID3D10VertexShader, 0x6316be88); }
static WINAPI HR d10_CreatePixelShader(Com *o, const void *c, size_t n, Sh **out) { D10; return en10(dev_CreatePixelShader(d, c, n, NULL, out), out, vt_ID3D10VertexShader, 0x4968b601); }
typedef struct { BOOL couverture, actif[8]; unsigned src, dst, op, srca, dsta, opa; uint8_t masque[8]; } Blend10Desc;
static WINAPI HR d10_CreateBlendState(Com *o, const Blend10Desc *b, Blend **out) {
	D10;
	if (!b) return E_INVALIDARG;
	struct { unsigned couverture, independant; CibleMelange rt[8]; } v = {b->couverture, 1};
	for (int i = 0; i < 8; i++) v.rt[i] = (CibleMelange){b->actif[i], b->src, b->dst, b->op, b->srca, b->dsta, b->opa, b->masque[i], {0}};
	return en10(dev_CreateBlendState(d, &v, out), out, vt_ID3D10BlendState1, 0xedad8d19);
}
static WINAPI HR d10_CreateBlendState1(Com *o, const void *b, Blend **out) { D10; return en10(dev_CreateBlendState(d, b, out), out, vt_ID3D10BlendState1, 0xedad8d99); }
static WINAPI HR d10_CreateDepthStencilState(Com *o, const void *b, Depth **out) { D10; return en10(dev_CreateDepthStencilState(d, b, out), out, vt_ID3D10DepthStencilState, 0x2b4b1cc8); }
static WINAPI HR d10_CreateRasterizerState(Com *o, const void *b, Raster **out) { D10; return en10(dev_CreateRasterizerState(d, b, out), out, vt_ID3D10RasterizerState, 0xa2a07292); }
static WINAPI HR d10_CreateSamplerState(Com *o, const unsigned *b, Sampler **out) { D10; return en10(dev_CreateSamplerState(d, b, out), out, vt_ID3D10SamplerState, 0x9b7e4c0c); }
static WINAPI HR d10_CreateQuery(Com *o, const unsigned *b, Query **out) { D10; return en10(dev_CreateQuery(d, b, out), out, vt_ID3D10Query, 0x9b7e4c0e); }
static WINAPI HR d10_CheckFormatSupport(Com *o, unsigned f, unsigned *out) { D10; return dev_CheckFormatSupport(d, f, out); }
static WINAPI HR d10_CheckMultisampleQualityLevels(Com *o, unsigned f, unsigned n, unsigned *out) { D10; return dev_CheckMultisampleQualityLevels(d, f, n, out); }
static WINAPI int d10_GetFeatureLevel(Com *o) { return 0xa100; }
static WINAPI unsigned d10_zero(Com *o) { return 0; }

// --- etat et dessin (les fonctions du contexte 11) ---
#define D1(nom, T1) static WINAPI void d10_##nom(Com *o, T1 a) { ctx_##nom(CTX, a); }
#define D2(nom, T1, T2) static WINAPI void d10_##nom(Com *o, T1 a, T2 b) { ctx_##nom(CTX, a, b); }
#define D3(nom, T1, T2, T3) static WINAPI void d10_##nom(Com *o, T1 a, T2 b, T3 c) { ctx_##nom(CTX, a, b, c); }
#define D10_ETAGE(X) D3(X##SetConstantBuffers, unsigned, unsigned, Res **) D3(X##SetShaderResources, unsigned, unsigned, View **) D3(X##SetSamplers, unsigned, unsigned, Sampler **) \
	static WINAPI void d10_##X##SetShader(Com *o, Sh *s) { ctx_##X##SetShader(CTX, s, NULL, 0); }
D10_ETAGE(VS) D10_ETAGE(GS) D10_ETAGE(PS)
D1(IASetInputLayout, Layout *) D3(IASetIndexBuffer, Res *, unsigned, unsigned) D1(IASetPrimitiveTopology, unsigned)
static WINAPI void d10_IASetVertexBuffers(Com *o, unsigned s, unsigned n, Res **b, const unsigned *pas, const unsigned *off) { ctx_IASetVertexBuffers(CTX, s, n, b, pas, off); }
D2(Draw, unsigned, unsigned) D3(DrawIndexed, unsigned, unsigned, int)
static WINAPI void d10_DrawInstanced(Com *o, unsigned n, unsigned i, unsigned s, unsigned si) { ctx_DrawInstanced(CTX, n, i, s, si); }
static WINAPI void d10_DrawIndexedInstanced(Com *o, unsigned n, unsigned i, unsigned s, int b, unsigned si) { ctx_DrawIndexedInstanced(CTX, n, i, s, b, si); }
D3(OMSetRenderTargets, unsigned, View **, View *) D3(OMSetBlendState, Blend *, const float *, unsigned) D2(OMSetDepthStencilState, Depth *, unsigned)
D1(RSSetState, Raster *) D2(RSSetScissorRects, unsigned, const int *)
static WINAPI void d10_RSSetViewports(Com *o, unsigned n, const int *v) { // TopLeftX, TopLeftY, Width, Height entiers, puis profondeurs
	float f[6] = {0};
	if (n && v) { for (int i = 0; i < 4; i++) f[i] = v[i]; memcpy(f + 4, v + 4, 8); }
	ctx_RSSetViewports(CTX, n && v ? 1 : 0, f);
}
static WINAPI void d10_CopySubresourceRegion(Com *o, Res *dst, unsigned ds, unsigned x, unsigned y, unsigned z, Res *src, unsigned ss, const Box *b) { ctx_CopySubresourceRegion(CTX, dst, ds, x, y, z, src, ss, b); }
D2(CopyResource, Res *, Res *)
static WINAPI void d10_UpdateSubresource(Com *o, Res *r, unsigned sub, const Box *b, const void *src, unsigned pas, unsigned tr) { ctx_UpdateSubresource(CTX, r, sub, b, src, pas, tr); }
D2(ClearRenderTargetView, View *, const float *)
static WINAPI void d10_ClearDepthStencilView(Com *o, View *v, unsigned quoi, float z, unsigned s) { ctx_ClearDepthStencilView(CTX, v, quoi, z, s); }
D1(GenerateMips, View *)
static WINAPI void d10_ResolveSubresource(Com *o, Res *dst, unsigned ds, Res *src, unsigned ss, unsigned f) { ctx_ResolveSubresource(CTX, dst, ds, src, ss, f); }
static WINAPI void d10_ClearState(Com *o) { ctx_ClearState(CTX); }
static WINAPI void d10_Flush(Com *o) { ctx_Flush(CTX); }
D3(OMGetRenderTargets, unsigned, View **, View **)

// --- ressources : Map sur l'objet lui-meme ---
typedef struct { void *p; unsigned pas; } Mapped10;
static HR map10(Res *r, unsigned sub, unsigned type, unsigned drapeaux, Mapped *m) { return ctx_Map((Context *)((Device *)r->o.dev)->ctx, r, sub, type, drapeaux, m); }
static WINAPI HR buf10_Map(Res *r, unsigned type, unsigned drapeaux, void **p) {
	Mapped m = {0};
	HR h = map10(r, 0, type, drapeaux, &m);
	if (p) *p = m.p;
	return h;
}
static WINAPI void buf10_Unmap(Res *r) { ctx_Unmap((Context *)((Device *)r->o.dev)->ctx, r, 0); }
static WINAPI HR tex10_Map(Res *r, unsigned sub, unsigned type, unsigned drapeaux, Mapped10 *out) {
	Mapped m = {0};
	HR h = map10(r, sub, type, drapeaux, &m);
	if (out) *out = (Mapped10){m.p, m.pas};
	return h;
}
static WINAPI HR tex3_10_Map(Res *r, unsigned sub, unsigned type, unsigned drapeaux, Mapped *out) { return map10(r, sub, type, drapeaux, out); }
static WINAPI void tex10_Unmap(Res *r, unsigned sub) { ctx_Unmap((Context *)((Device *)r->o.dev)->ctx, r, sub); }
static WINAPI void buf10_GetDesc(Res *r, Buf10Desc *d) { *d = (Buf10Desc){r->bd.octets, r->bd.usage, r->bd.bind, r->bd.cpu, r->bd.misc}; }
static WINAPI void dsv10_GetDesc(View *v, unsigned *d) { d[0] = v->desc[0]; d[1] = v->desc[1]; memcpy(d + 2, v->desc + 3, 12); }
static WINAPI void rs10_GetDesc(Com *o, void *d) { memcpy(d, (char *)o + sizeof(Com), 40); }
static WINAPI void ds10_GetDesc(Com *o, void *d) { memcpy(d, (char *)o + sizeof(Com), 52); }
static WINAPI void bl10_GetDesc(Blend *b, Blend10Desc *d) {
	*d = (Blend10Desc){b->couverture, {0}, b->rt[0].src, b->rt[0].dst, b->rt[0].op, b->rt[0].srca, b->rt[0].dsta, b->rt[0].opa, {0}};
	for (int i = 0; i < 8; i++) { d->actif[i] = b->rt[i].actif; d->masque[i] = b->rt[i].masque; }
}
static WINAPI void bl10_GetDesc1(Com *o, void *d) { memcpy(d, (char *)o + sizeof(Com), 264); }
static WINAPI void q10_Begin(Query *q) {}
static WINAPI void q10_End(Query *q) {}
static WINAPI HR q10_GetData(Query *q, void *o, unsigned n, unsigned f) { return ctx_GetData((Context *)((Device *)q->o.dev)->ctx, q, o, n, f); }

static void remplit10(void) {
	#define M10(m) METHODE(ID3D10Device1, m, d10_##m)
	M10(QueryInterface); M10(AddRef); M10(Release);
	M10(CreateBuffer); M10(CreateTexture1D); M10(CreateTexture2D); M10(CreateTexture3D); M10(CreateShaderResourceView); M10(CreateRenderTargetView);
	M10(CreateDepthStencilView); M10(CreateInputLayout); M10(CreateVertexShader); M10(CreateGeometryShader); M10(CreatePixelShader); M10(CreateBlendState);
	M10(CreateBlendState1); M10(CreateDepthStencilState); M10(CreateRasterizerState); M10(CreateSamplerState); M10(CreateQuery); M10(CheckFormatSupport);
	M10(CheckMultisampleQualityLevels); M10(GetFeatureLevel);
	METHODE(ID3D10Device1, CreatePredicate, d10_CreateQuery); METHODE(ID3D10Device1, CreateShaderResourceView1, d10_CreateShaderResourceView);
	METHODE(ID3D10Device1, GetCreationFlags, d10_zero); METHODE(ID3D10Device1, GetDeviceRemovedReason, d10_zero); METHODE(ID3D10Device1, GetExceptionMode, d10_zero);
	M10(VSSetConstantBuffers); M10(VSSetShaderResources); M10(VSSetSamplers); M10(VSSetShader); M10(GSSetConstantBuffers); M10(GSSetShaderResources);
	M10(GSSetSamplers); M10(GSSetShader); M10(PSSetConstantBuffers); M10(PSSetShaderResources); M10(PSSetSamplers); M10(PSSetShader);
	M10(IASetInputLayout); M10(IASetVertexBuffers); M10(IASetIndexBuffer); M10(IASetPrimitiveTopology); M10(Draw); M10(DrawIndexed); M10(DrawInstanced);
	M10(DrawIndexedInstanced); M10(OMSetRenderTargets); M10(OMSetBlendState); M10(OMSetDepthStencilState); M10(OMGetRenderTargets); M10(RSSetState);
	M10(RSSetViewports); M10(RSSetScissorRects); M10(CopySubresourceRegion); M10(CopyResource); M10(UpdateSubresource); M10(ClearRenderTargetView);
	M10(ClearDepthStencilView); M10(GenerateMips); M10(ResolveSubresource); M10(ClearState); M10(Flush);
	#define E10(i) METHODE(i, QueryInterface, o_QueryInterface); METHODE(i, AddRef, o_AddRef); METHODE(i, Release, o_Release); METHODE(i, GetDevice, o10_GetDevice); \
		METHODE(i, GetPrivateData, o_getpriv); METHODE(i, SetPrivateData, o_ok3); METHODE(i, SetPrivateDataInterface, o_ok2)
	#define R10(i) E10(i); METHODE(i, GetType, r_GetType); METHODE(i, SetEvictionPriority, r_prio); METHODE(i, GetEvictionPriority, r_getprio)
	R10(ID3D10Buffer); METHODE(ID3D10Buffer, Map, buf10_Map); METHODE(ID3D10Buffer, Unmap, buf10_Unmap); METHODE(ID3D10Buffer, GetDesc, buf10_GetDesc);
	R10(ID3D10Texture1D); METHODE(ID3D10Texture1D, Map, tex10_Map); METHODE(ID3D10Texture1D, Unmap, tex10_Unmap); METHODE(ID3D10Texture1D, GetDesc, tex1_GetDesc);
	R10(ID3D10Texture2D); METHODE(ID3D10Texture2D, Map, tex10_Map); METHODE(ID3D10Texture2D, Unmap, tex10_Unmap); METHODE(ID3D10Texture2D, GetDesc, tex_GetDesc);
	R10(ID3D10Texture3D); METHODE(ID3D10Texture3D, Map, tex3_10_Map); METHODE(ID3D10Texture3D, Unmap, tex10_Unmap); METHODE(ID3D10Texture3D, GetDesc, tex3_GetDesc);
	#define V10(i) E10(i); METHODE(i, GetResource, view_GetResource)
	V10(ID3D10ShaderResourceView1); METHODE(ID3D10ShaderResourceView1, GetDesc, view_GetDesc); METHODE(ID3D10ShaderResourceView1, GetDesc1, view_GetDesc);
	V10(ID3D10RenderTargetView); METHODE(ID3D10RenderTargetView, GetDesc, view_GetDesc);
	V10(ID3D10DepthStencilView); METHODE(ID3D10DepthStencilView, GetDesc, dsv10_GetDesc);
	E10(ID3D10VertexShader); E10(ID3D10InputLayout);
	E10(ID3D10SamplerState); METHODE(ID3D10SamplerState, GetDesc, samp_GetDesc);
	E10(ID3D10BlendState1); METHODE(ID3D10BlendState1, GetDesc, bl10_GetDesc); METHODE(ID3D10BlendState1, GetDesc1, bl10_GetDesc1);
	E10(ID3D10RasterizerState); METHODE(ID3D10RasterizerState, GetDesc, rs10_GetDesc);
	E10(ID3D10DepthStencilState); METHODE(ID3D10DepthStencilState, GetDesc, ds10_GetDesc);
	E10(ID3D10Query); METHODE(ID3D10Query, Begin, q10_Begin); METHODE(ID3D10Query, End, q10_End); METHODE(ID3D10Query, GetData, q10_GetData);
	METHODE(ID3D10Query, GetDataSize, q_GetDataSize); METHODE(ID3D10Query, GetDesc, q_GetDesc);
}

// --- points d'entree ---
static HR cree10(SwapDesc *desc, Swap **sc, Com **out) {
	if (out) *out = NULL;
	if (sc) *sc = NULL;
	Device *d = NULL;
	int niveau = 0xb000;
	HR r = cree(NULL, 0, out || (desc && sc) ? &d : NULL, &niveau, NULL);
	if (r || !d) return r;
	Com *c = objet(sizeof *c, vt_ID3D10Device1, 0x9b7e4c0f, NULL, NULL);
	c->dev = d; // sans le retenir : il vit et meurt avec le peripherique
	d->dix = c;
	if (desc && sc && (r = chaine(d, desc, sc))) { lache(d); return r; }
	if (out) *out = c; else lache(d);
	return S_OK;
}
W(HR, D3D10CreateDevice, void *a, int pilote, void *logiciel, unsigned drapeaux, unsigned sdk, Com **out) { return cree10(NULL, NULL, out); }
W(HR, D3D10CreateDevice1, void *a, int pilote, void *logiciel, unsigned drapeaux, unsigned niveau, unsigned sdk, Com **out) { return cree10(NULL, NULL, out); }
W(HR, D3D10CreateDeviceAndSwapChain, void *a, int pilote, void *logiciel, unsigned drapeaux, unsigned sdk, SwapDesc *desc, Swap **sc, Com **out) { return cree10(desc, sc, out); }
W(HR, D3D10CreateDeviceAndSwapChain1, void *a, int pilote, void *logiciel, unsigned drapeaux, unsigned niveau, unsigned sdk, SwapDesc *desc, Swap **sc, Com **out) { return cree10(desc, sc, out); }
