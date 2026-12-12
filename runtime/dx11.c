/* DirectX 11 - apresentacao (etapa 1). Sem import libs: d3d11.dll e d3dcompiler_47.dll sao carregadas na hora. */
#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "dx11.h"

static const char *k_hlsl =
"cbuffer C : register(b0) { float4 p; float4 q; };\n"      /* p.x=largura do jogo p.y=altura do jogo p.z=efeito p.w=suavizacao */
"Texture2D tx : register(t0);\n"
"Texture2D tx2 : register(t1);\n"
"SamplerState sm : register(s0);\n"
"struct VO { float4 pos : SV_Position; float2 uv : TEXCOORD0; };\n"
"VO vs_main(uint id : SV_VertexID) {\n"
"  VO o; float2 t = float2((id << 1) & 2, id & 2);\n"
"  o.uv = t; o.pos = float4(t * float2(2, -2) + float2(-1, 1), 0, 1); return o; }\n"
"float3 S(float2 u) { return tx.SampleLevel(sm, u, 0).rgb; }\n"
"float W(float x, float B, float C) { x = abs(x); if (x < 1.0) return ((12.0 - 9.0 * B - 6.0 * C) * x * x * x + (-18.0 + 12.0 * B + 6.0 * C) * x * x + (6.0 - 2.0 * B)) / 6.0; if (x < 2.0) return ((-B - 6.0 * C) * x * x * x + (6.0 * B + 30.0 * C) * x * x + (-12.0 * B - 48.0 * C) * x + (8.0 * B + 24.0 * C)) / 6.0; return 0.0; }\n"
"float3 cubic(float2 uv, float B, float C) {\n"
"  float2 tc = uv * p.xy - 0.5; float2 fi = floor(tc); float2 f = tc - fi; float3 s = float3(0, 0, 0); float ws = 0.0;\n"
"  for (int y = -1; y <= 2; y++) { float wy = W(f.y - y, B, C); for (int x = -1; x <= 2; x++) { float w = wy * W(f.x - x, B, C); int2 qq = clamp(int2(fi) + int2(x, y), int2(0, 0), int2(p.xy) - 1); s += w * tx.Load(int3(qq, 0)).rgb; ws += w; } }\n"
"  return s / ws; }\n"
"float4 ps_main(VO i) : SV_Target {\n"
"  int fx = (int)(p.z + 0.5); int pw = (int)(p.w + 0.5); int aa = pw & 3; int ovl = (pw >> 2) & 1; int sh = (int)(q.x + 0.5); int sc = (int)(q.y + 0.5); float2 c = i.uv; float2 cc = c * 2.0 - 1.0; float r2 = dot(cc, cc);\n"
"  if (ovl > 0) { float4 fo = tx2.Load(int3(int2(i.uv * p.xy), 0)); if (fo.a < 0.5) return float4(fo.rgb, 1); }\n"
"  bool crt = (fx >= 2 && fx <= 5); bool curve = (fx == 2 || fx == 3); bool scan = (fx == 1 || fx == 3 || fx == 5);\n"
"  if (curve) { cc *= 1.0 + 0.045 * r2; c = cc * 0.5 + 0.5; if (c.x < 0 || c.x > 1 || c.y < 0 || c.y > 1) return float4(0, 0, 0, 1); }\n"
"  float3 col = (sc == 1) ? cubic(c, 0.0, 0.5) : (sc == 2) ? cubic(c, 0.3333, 0.3333) : S(c);\n"
"  if (aa > 0) {\n"
"    float2 rc = 1.0 / p.xy; float3 K = float3(0.299, 0.587, 0.114);\n"
"    float3 nw = S(c + float2(-1, -1) * rc), ne = S(c + float2(1, -1) * rc), sw = S(c + float2(-1, 1) * rc), se = S(c + float2(1, 1) * rc);\n"
"    float lnw = dot(nw, K), lne = dot(ne, K), lsw = dot(sw, K), lse = dot(se, K), lm = dot(col, K);\n"
"    float lmin = min(lm, min(min(lnw, lne), min(lsw, lse))), lmax = max(lm, max(max(lnw, lne), max(lsw, lse)));\n"
"    float2 d; d.x = -((lnw + lne) - (lsw + lse)); d.y = ((lnw + lsw) - (lne + lse));\n"
"    float dr = max((lnw + lne + lsw + lse) * 0.03125, 0.0078125); float rd = 1.0 / (min(abs(d.x), abs(d.y)) + dr);\n"
"    float span = (aa == 1) ? 4.0 : (aa == 2) ? 8.0 : 16.0; d = clamp(d * rd, -span, span) * rc;\n"
"    float3 A = 0.5 * (S(c + d * (1.0 / 3.0 - 0.5)) + S(c + d * (2.0 / 3.0 - 0.5)));\n"
"    float3 B = A * 0.5 + 0.25 * (S(c + d * -0.5) + S(c + d * 0.5));\n"
"    float lb = dot(B, K); float3 fx3 = (lb < lmin || lb > lmax) ? A : B; float stg = (aa == 1) ? 0.5 : (aa == 2) ? 0.85 : 1.0; col = lerp(col, fx3, stg); }\n"
"  if (sh > 0) { float2 rs = 1.0 / p.xy; float3 n0 = S(c + float2(rs.x, 0)), n1 = S(c - float2(rs.x, 0)), n2 = S(c + float2(0, rs.y)), n3 = S(c - float2(0, rs.y)); float3 bl = (n0 + n1 + n2 + n3) * 0.25; float3 mn = min(min(n0, n1), min(n2, n3)), mx = max(max(n0, n1), max(n2, n3)); float k = (sh == 1) ? 0.45 : 0.9; col = clamp(col + (col - bl) * k, min(mn, col), max(mx, col)); }\n"
"  if (scan) { float s = sin(c.y * p.y * 6.2831853 - 1.5707963) * 0.5 + 0.5; col *= 0.62 + 0.38 * s; col *= 1.12; }\n"
"  if (crt) { int m = (int)fmod(i.pos.x, 3.0); float3 mk = float3(m == 0 ? 1.0 : 0.72, m == 1 ? 1.0 : 0.72, m == 2 ? 1.0 : 0.72); col *= lerp(float3(1, 1, 1), mk, 0.6); if (curve) col *= max(0.55, 1.0 - 0.28 * r2 * r2); col *= 1.1; }\n"
"  return float4(saturate(col), 1); }\n";

typedef HRESULT (WINAPI *PFN_CD)(IDXGIAdapter *, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL *, UINT, UINT, const DXGI_SWAP_CHAIN_DESC *, IDXGISwapChain **, ID3D11Device **, D3D_FEATURE_LEVEL *, ID3D11DeviceContext **);
typedef HRESULT (WINAPI *PFN_COMPILE)(const void *, SIZE_T, const char *, const void *, void *, const char *, const char *, UINT, UINT, ID3DBlob **, ID3DBlob **);

static ID3D11Device *g_dev; static ID3D11DeviceContext *g_ctx; static IDXGISwapChain *g_sc; static ID3D11RenderTargetView *g_rtv;
static ID3D11VertexShader *g_vs; static ID3D11PixelShader *g_ps; static ID3D11Buffer *g_cb; static ID3D11SamplerState *g_sl, *g_sp;
static ID3D11Texture2D *g_tex, *g_tex2; static ID3D11ShaderResourceView *g_srv, *g_srv2; static int g_tw2, g_th2; static int g_tw, g_th, g_bw, g_bh; static HWND g_hw; static int g_ok;

static const GUID k_iid_tex2d = {0x6f15aaf2, 0xd208, 0x4e89, {0x9a, 0xb4, 0x48, 0x95, 0x35, 0xd3, 0x4f, 0x9c}};

static void rel(void *p) { if (p) ((IUnknown *)p)->lpVtbl->Release((IUnknown *)p); }

static int make_rtv(void) {
    ID3D11Texture2D *bb = NULL; RECT rc; GetClientRect(g_hw, &rc); g_bw = rc.right - rc.left; g_bh = rc.bottom - rc.top;
    if (FAILED(IDXGISwapChain_GetBuffer(g_sc, 0, &k_iid_tex2d, (void **)&bb))) return 0;
    HRESULT hr = ID3D11Device_CreateRenderTargetView(g_dev, (ID3D11Resource *)bb, NULL, &g_rtv);
    rel(bb); return SUCCEEDED(hr);
}

int dx11_init(void *hwnd) {
    if (g_ok) return 1;
    g_hw = (HWND)hwnd; if (!g_hw || !IsWindow(g_hw)) return 0;
    HMODULE d3d = LoadLibraryA("d3d11.dll"), cmp = LoadLibraryA("d3dcompiler_47.dll"); if (!cmp) cmp = LoadLibraryA("d3dcompiler_43.dll");
    if (!d3d || !cmp) { fprintf(stderr, "[dx11] d3d11.dll ou d3dcompiler nao encontrados\n"); return 0; }
    PFN_CD cd = (PFN_CD)(void *)GetProcAddress(d3d, "D3D11CreateDeviceAndSwapChain"); PFN_COMPILE comp = (PFN_COMPILE)(void *)GetProcAddress(cmp, "D3DCompile");
    if (!cd || !comp) { fprintf(stderr, "[dx11] funcoes nao encontradas\n"); return 0; }
    RECT rc; GetClientRect(g_hw, &rc);
    DXGI_SWAP_CHAIN_DESC sd; memset(&sd, 0, sizeof sd);
    sd.BufferDesc.Width = (UINT)(rc.right - rc.left > 0 ? rc.right - rc.left : 640); sd.BufferDesc.Height = (UINT)(rc.bottom - rc.top > 0 ? rc.bottom - rc.top : 480);
    sd.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM; sd.SampleDesc.Count = 1; sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.BufferCount = 1; sd.OutputWindow = g_hw; sd.Windowed = TRUE; sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    D3D_FEATURE_LEVEL fl[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0}, got;
    HRESULT hr = cd(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, fl, 3, D3D11_SDK_VERSION, &sd, &g_sc, &g_dev, &got, &g_ctx);
    if (FAILED(hr)) { hr = cd(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, fl, 3, D3D11_SDK_VERSION, &sd, &g_sc, &g_dev, &got, &g_ctx); if (FAILED(hr)) { fprintf(stderr, "[dx11] CreateDevice falhou 0x%lx\n", (unsigned long)hr); return 0; } }
    if (!make_rtv()) { fprintf(stderr, "[dx11] sem render target\n"); return 0; }
    ID3DBlob *vb = NULL, *pb = NULL, *er = NULL;
    hr = comp(k_hlsl, strlen(k_hlsl), "dx11", NULL, NULL, "vs_main", "vs_4_0", 0, 0, &vb, &er);
    if (FAILED(hr)) { fprintf(stderr, "[dx11] shader de vertice: %s\n", er ? (const char *)ID3D10Blob_GetBufferPointer(er) : "?"); return 0; }
    hr = comp(k_hlsl, strlen(k_hlsl), "dx11", NULL, NULL, "ps_main", "ps_4_0", 0, 0, &pb, &er);
    if (FAILED(hr)) { fprintf(stderr, "[dx11] shader de pixel: %s\n", er ? (const char *)ID3D10Blob_GetBufferPointer(er) : "?"); return 0; }
    if (FAILED(ID3D11Device_CreateVertexShader(g_dev, ID3D10Blob_GetBufferPointer(vb), ID3D10Blob_GetBufferSize(vb), NULL, &g_vs)) ||
        FAILED(ID3D11Device_CreatePixelShader(g_dev, ID3D10Blob_GetBufferPointer(pb), ID3D10Blob_GetBufferSize(pb), NULL, &g_ps))) { fprintf(stderr, "[dx11] CreateShader falhou\n"); return 0; }
    rel(vb); rel(pb); rel(er);
    D3D11_BUFFER_DESC bd; memset(&bd, 0, sizeof bd); bd.ByteWidth = 32; bd.Usage = D3D11_USAGE_DYNAMIC; bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER; bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(ID3D11Device_CreateBuffer(g_dev, &bd, NULL, &g_cb))) { fprintf(stderr, "[dx11] CreateBuffer falhou\n"); return 0; }
    D3D11_SAMPLER_DESC ss; memset(&ss, 0, sizeof ss); ss.AddressU = ss.AddressV = ss.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; ss.ComparisonFunc = D3D11_COMPARISON_NEVER; ss.MaxLOD = 1000.0f;
    ss.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; ID3D11Device_CreateSamplerState(g_dev, &ss, &g_sl);
    ss.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT; ID3D11Device_CreateSamplerState(g_dev, &ss, &g_sp);
    if (!g_sl || !g_sp) { fprintf(stderr, "[dx11] CreateSampler falhou\n"); return 0; }
    fprintf(stderr, "[dx11] iniciado (nivel de recursos 0x%x, %dx%d)\n", (unsigned)got, g_bw, g_bh);
    g_ok = 1; return 1;
}

static int ensure_tex2(int w, int h) {
    if (g_tex2 && g_tw2 == w && g_th2 == h) return 1;
    rel(g_srv2); g_srv2 = NULL; rel(g_tex2); g_tex2 = NULL;
    D3D11_TEXTURE2D_DESC td; memset(&td, 0, sizeof td); td.Width = (UINT)w; td.Height = (UINT)h; td.MipLevels = 1; td.ArraySize = 1; td.Format = DXGI_FORMAT_B8G8R8A8_UNORM; td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DYNAMIC; td.BindFlags = D3D11_BIND_SHADER_RESOURCE; td.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &td, NULL, &g_tex2))) return 0;
    if (FAILED(ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)g_tex2, NULL, &g_srv2))) return 0;
    g_tw2 = w; g_th2 = h; return 1;
}
static int ensure_tex(int w, int h) {
    if (g_tex && g_tw == w && g_th == h) return 1;
    rel(g_srv); g_srv = NULL; rel(g_tex); g_tex = NULL;
    D3D11_TEXTURE2D_DESC td; memset(&td, 0, sizeof td); td.Width = (UINT)w; td.Height = (UINT)h; td.MipLevels = 1; td.ArraySize = 1; td.Format = DXGI_FORMAT_B8G8R8A8_UNORM; td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DYNAMIC; td.BindFlags = D3D11_BIND_SHADER_RESOURCE; td.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &td, NULL, &g_tex))) return 0;
    if (FAILED(ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)g_tex, NULL, &g_srv))) return 0;
    g_tw = w; g_th = h; return 1;
}

static int frame_impl(const unsigned *bgra, const unsigned *ov, int w, int h, int mode, int fxaa, int sync, int *rx, int *ry, int *rw, int *rh) {
    if (!g_ok || w <= 0 || h <= 0) return 0;
    int fx = fxaa & 255, aa = (fxaa >> 8) & 3, shp = (fxaa >> 10) & 3, scl = (fxaa >> 12) & 3;
    RECT rc; GetClientRect(g_hw, &rc); int cw = rc.right - rc.left, ch = rc.bottom - rc.top; if (cw <= 0 || ch <= 0) return 0;
    if (cw != g_bw || ch != g_bh) {
        ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 0, NULL, NULL); rel(g_rtv); g_rtv = NULL;
        if (FAILED(IDXGISwapChain_ResizeBuffers(g_sc, 0, 0, 0, DXGI_FORMAT_UNKNOWN, 0)) || !make_rtv()) return 0;
    }
    if (!ensure_tex(w, h)) return 0;
    if (ov && !ensure_tex2(w, h)) ov = NULL;
    D3D11_MAPPED_SUBRESOURCE ms;
    if (FAILED(ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)g_tex, 0, D3D11_MAP_WRITE_DISCARD, 0, &ms))) return 0;
    for (int y = 0; y < h; y++) memcpy((char *)ms.pData + (size_t)y * ms.RowPitch, bgra + (size_t)y * w, (size_t)w * 4);
    ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)g_tex, 0);
    if (ov) { if (SUCCEEDED(ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)g_tex2, 0, D3D11_MAP_WRITE_DISCARD, 0, &ms))) { for (int y = 0; y < h; y++) memcpy((char *)ms.pData + (size_t)y * ms.RowPitch, ov + (size_t)y * w, (size_t)w * 4); ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)g_tex2, 0); } else ov = NULL; }
    if (SUCCEEDED(ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)g_cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &ms))) { float *f = (float *)ms.pData; f[0] = (float)w; f[1] = (float)h; f[2] = (float)fx; f[3] = (float)(aa + (ov ? 4 : 0)); f[4] = (float)shp; f[5] = (float)scl; f[6] = 0; f[7] = 0; ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)g_cb, 0); }
    double sx = (double)cw / w, sy = (double)ch / h, s = sx < sy ? sx : sy; int dw, dh;
    if (mode == 1) { dw = cw; dh = ch; }
    else { if (mode == 2) { s = floor(s); if (s < 1) s = 1; } dw = (int)(w * s + 0.5); dh = (int)(h * s + 0.5); }
    int dl = (cw - dw) / 2, dt = (ch - dh) / 2;
    float black[4] = {0, 0, 0, 1};
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 1, &g_rtv, NULL);
    ID3D11DeviceContext_ClearRenderTargetView(g_ctx, g_rtv, black);
    D3D11_VIEWPORT vp; vp.TopLeftX = (float)dl; vp.TopLeftY = (float)dt; vp.Width = (float)dw; vp.Height = (float)dh; vp.MinDepth = 0; vp.MaxDepth = 1;
    ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &vp);
    ID3D11DeviceContext_IASetInputLayout(g_ctx, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(g_ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(g_ctx, g_vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(g_ctx, g_ps, NULL, 0);
    ID3D11DeviceContext_PSSetConstantBuffers(g_ctx, 0, 1, &g_cb);
    { ID3D11ShaderResourceView *sv[2]; sv[0] = g_srv; sv[1] = ov ? g_srv2 : NULL; ID3D11DeviceContext_PSSetShaderResources(g_ctx, 0, 2, sv); }
    { ID3D11SamplerState *smp = (!aa && !scl && (mode == 2 || (dw == w && dh == h))) ? g_sp : g_sl; ID3D11DeviceContext_PSSetSamplers(g_ctx, 0, 1, &smp); }
    ID3D11DeviceContext_Draw(g_ctx, 3, 0);
    IDXGISwapChain_Present(g_sc, sync ? 1 : 0, 0);
    if (rx) *rx = dl; if (ry) *ry = dt; if (rw) *rw = dw; if (rh) *rh = dh;
    return 1;
}

int dx11_frame(const unsigned *bgra, int w, int h, int mode, int fxaa, int sync, int *rx, int *ry, int *rw, int *rh) { return frame_impl(bgra, NULL, w, h, mode, fxaa, sync, rx, ry, rw, rh); }
/* final = quadro completo (cena + menus/HUD, com alfa 0 onde o pixel difere da cena); cena = so a cena 3D. Os filtros so atingem a cena. */
int dx11_frame2(const unsigned *final_, const unsigned *cena, int w, int h, int mode, int fxaa, int sync, int *rx, int *ry, int *rw, int *rh) { return frame_impl(cena, final_, w, h, mode, fxaa, sync, rx, ry, rw, rh); }
void dx11_shutdown(void) { rel(g_srv2); rel(g_tex2); rel(g_srv); rel(g_tex); rel(g_cb); rel(g_sl); rel(g_sp); rel(g_ps); rel(g_vs); rel(g_rtv); rel(g_sc); rel(g_ctx); rel(g_dev); g_ok = 0; }
