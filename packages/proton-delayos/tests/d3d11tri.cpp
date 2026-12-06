// Proton smoke test: D3D11 through DXVK, rendered off screen (no window, so it runs on lavapipe in a VM).
//   d3d11tri.exe out.ppm          one frame: clear + a colour-interpolated triangle, read back, written as PPM;
//                                 prints "OK d3d11 <adapter> <checksum>" after checking known pixels
//   d3d11tri.exe bench N          N frames of 2000 instanced triangles, each frame waited for: "bench d3d11 N <ms per frame>"
//   d3d11tri.exe draws N K        N frames of K separate draws, each with its own constant buffer update
//                                 (Map WRITE_DISCARD) and shader/buffer binds: DXVK's CPU-side work per draw call.
//                                 A 64x64 target keeps the rasteriser's share small. "draws d3d11 N K <ms per frame>"
// Shaders are compiled at run time with D3DCompile (Proton's d3dcompiler_47).
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

static const char *kShader = R"(
struct VSOut { float4 pos : SV_Position; float3 col : COLOR; };
VSOut vs(uint id : SV_VertexID, uint inst : SV_InstanceID) {
    float2 p[3] = { float2(0.0, 0.8), float2(0.8, -0.8), float2(-0.8, -0.8) };
    float3 c[3] = { float3(1,0,0), float3(0,1,0), float3(0,0,1) };
    VSOut o;
    float s = inst == 0 ? 1.0 : 0.05;
    float2 off = inst == 0 ? float2(0,0) : float2((inst % 40) / 20.0 - 1.0, (inst / 40) / 25.0 - 1.0);
    o.pos = float4(p[id] * s + off, 0, 1); o.col = c[id];
    return o;
}
float4 ps(VSOut i) : SV_Target { return float4(i.col, 1); }
)";

static const char *kDrawShader = R"(
cbuffer cb : register(b0) { float4 offscale; float4 tint; };
struct VSOut { float4 pos : SV_Position; float3 col : COLOR; };
VSOut vs(uint id : SV_VertexID) {
    float2 p[3] = { float2(0.0, 0.8), float2(0.8, -0.8), float2(-0.8, -0.8) };
    VSOut o; o.pos = float4(p[id] * offscale.z + offscale.xy, 0, 1); o.col = tint.rgb; return o;
}
float4 ps(VSOut i) : SV_Target { return float4(i.col, 1); }
)";

#define CHECK(x) do { HRESULT hr_ = (x); if (FAILED(hr_)) { printf("FAIL %s hr=%08lx\n", #x, (unsigned long)hr_); return 1; } } while (0)

static ID3DBlob *compile(const char *entry, const char *target, const char *src = kShader)
{
    ID3DBlob *code = nullptr, *err = nullptr;
    if (FAILED(D3DCompile(src, strlen(src), "tri", nullptr, nullptr, entry, target, 0, 0, &code, &err))) {
        printf("FAIL compile %s: %s\n", entry, err ? (const char *)err->GetBufferPointer() : "?");
        return nullptr;
    }
    return code;
}

static int draws(int frames, int k)
{
    const UINT W = 64, H = 64;
    ID3D11Device *dev; ID3D11DeviceContext *ctx; D3D_FEATURE_LEVEL fl;
    CHECK(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &dev, &fl, &ctx));
    D3D11_TEXTURE2D_DESC td = {}; td.Width = W; td.Height = H; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM; td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_RENDER_TARGET;
    ID3D11Texture2D *rt; CHECK(dev->CreateTexture2D(&td, nullptr, &rt));
    ID3D11RenderTargetView *rtv; CHECK(dev->CreateRenderTargetView(rt, nullptr, &rtv));
    ID3DBlob *vsb = compile("vs", "vs_5_0", kDrawShader), *psb = compile("ps", "ps_5_0", kDrawShader);
    if (!vsb || !psb) return 1;
    ID3D11VertexShader *vs; ID3D11PixelShader *ps;
    CHECK(dev->CreateVertexShader(vsb->GetBufferPointer(), vsb->GetBufferSize(), nullptr, &vs));
    CHECK(dev->CreatePixelShader(psb->GetBufferPointer(), psb->GetBufferSize(), nullptr, &ps));
    D3D11_BUFFER_DESC bd = {}; bd.ByteWidth = 32; bd.Usage = D3D11_USAGE_DYNAMIC; bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    ID3D11Buffer *cb[2]; CHECK(dev->CreateBuffer(&bd, nullptr, &cb[0])); CHECK(dev->CreateBuffer(&bd, nullptr, &cb[1]));
    D3D11_QUERY_DESC qd = { D3D11_QUERY_EVENT, 0 }; ID3D11Query *q; CHECK(dev->CreateQuery(&qd, &q));
    D3D11_VIEWPORT vp = { 0, 0, (float)W, (float)H, 0, 1 };
    const float clear[4] = { 0.1f, 0.2f, 0.3f, 1.0f };
    LARGE_INTEGER f, t0, t1; QueryPerformanceFrequency(&f);
    for (int i = 0; i < frames; i++) {
        if (i == 1) QueryPerformanceCounter(&t0);
        ctx->OMSetRenderTargets(1, &rtv, nullptr); ctx->RSSetViewports(1, &vp);
        ctx->ClearRenderTargetView(rtv, clear);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        for (int d = 0; d < k; d++) {
            ID3D11Buffer *b = cb[d & 1];
            D3D11_MAPPED_SUBRESOURCE m; CHECK(ctx->Map(b, 0, D3D11_MAP_WRITE_DISCARD, 0, &m));
            float *v = (float *)m.pData;
            v[0] = (d % 32) / 16.0f - 1.0f; v[1] = (d / 32 % 32) / 16.0f - 1.0f; v[2] = 0.04f; v[3] = 0;
            v[4] = (d & 255) / 255.0f; v[5] = (i & 255) / 255.0f; v[6] = 0.5f; v[7] = 1;
            ctx->Unmap(b, 0);
            ctx->VSSetShader(vs, nullptr, 0); ctx->PSSetShader(ps, nullptr, 0);
            ctx->VSSetConstantBuffers(0, 1, &b); ctx->PSSetConstantBuffers(0, 1, &b);
            ctx->Draw(3, 0);
        }
        ctx->End(q);
        while (ctx->GetData(q, nullptr, 0, 0) == S_FALSE) {}
    }
    QueryPerformanceCounter(&t1);
    printf("draws d3d11 %d %d %.3f\n", frames, k, frames > 1 ? (t1.QuadPart - t0.QuadPart) * 1000.0 / f.QuadPart / (frames - 1) : 0.0);
    return 0;
}

int main(int argc, char **argv)
{
    const UINT W = 256, H = 256;
    if (argc >= 4 && !strcmp(argv[1], "draws")) return draws(atoi(argv[2]), atoi(argv[3]));
    bool bench = argc >= 3 && !strcmp(argv[1], "bench");
    int frames = bench ? atoi(argv[2]) : 1;
    ID3D11Device *dev; ID3D11DeviceContext *ctx; D3D_FEATURE_LEVEL fl;
    CHECK(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &dev, &fl, &ctx));

    D3D11_TEXTURE2D_DESC td = {}; td.Width = W; td.Height = H; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM; td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_RENDER_TARGET;
    ID3D11Texture2D *rt; CHECK(dev->CreateTexture2D(&td, nullptr, &rt));
    ID3D11RenderTargetView *rtv; CHECK(dev->CreateRenderTargetView(rt, nullptr, &rtv));
    td.Usage = D3D11_USAGE_STAGING; td.BindFlags = 0; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ID3D11Texture2D *staging; CHECK(dev->CreateTexture2D(&td, nullptr, &staging));

    ID3DBlob *vsb = compile("vs", "vs_5_0"), *psb = compile("ps", "ps_5_0");
    if (!vsb || !psb) return 1;
    ID3D11VertexShader *vs; ID3D11PixelShader *ps;
    CHECK(dev->CreateVertexShader(vsb->GetBufferPointer(), vsb->GetBufferSize(), nullptr, &vs));
    CHECK(dev->CreatePixelShader(psb->GetBufferPointer(), psb->GetBufferSize(), nullptr, &ps));
    D3D11_QUERY_DESC qd = { D3D11_QUERY_EVENT, 0 }; ID3D11Query *q; CHECK(dev->CreateQuery(&qd, &q));

    D3D11_VIEWPORT vp = { 0, 0, (float)W, (float)H, 0, 1 };
    const float clear[4] = { 0.1f, 0.2f, 0.3f, 1.0f };
    LARGE_INTEGER f, t0, t1; QueryPerformanceFrequency(&f);
    for (int i = 0; i < frames; i++) {
        if (i == 1) QueryPerformanceCounter(&t0);   // the first frame builds pipelines: not timed
        ctx->OMSetRenderTargets(1, &rtv, nullptr); ctx->RSSetViewports(1, &vp);
        ctx->ClearRenderTargetView(rtv, clear);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->VSSetShader(vs, nullptr, 0); ctx->PSSetShader(ps, nullptr, 0);
        ctx->DrawInstanced(3, bench ? 2000 : 1, 0, 0);
        ctx->End(q);
        while (ctx->GetData(q, nullptr, 0, 0) == S_FALSE) {}
    }
    QueryPerformanceCounter(&t1);
    if (bench) {
        printf("bench d3d11 %d %.3f\n", frames, frames > 1 ? (t1.QuadPart - t0.QuadPart) * 1000.0 / f.QuadPart / (frames - 1) : 0.0);
        return 0;
    }

    ctx->CopyResource(staging, rt);
    D3D11_MAPPED_SUBRESOURCE m; CHECK(ctx->Map(staging, 0, D3D11_MAP_READ, 0, &m));
    std::vector<unsigned char> px(W * H * 3); unsigned sum = 0;
    for (UINT y = 0; y < H; y++)
        for (UINT x = 0; x < W; x++) {
            const unsigned char *s = (const unsigned char *)m.pData + y * m.RowPitch + x * 4;
            for (int c = 0; c < 3; c++) { px[(y * W + x) * 3 + c] = s[c]; sum = sum * 16777619u ^ s[c]; }
        }
    ctx->Unmap(staging, 0);
    auto at = [&](UINT x, UINT y, int c) { return (int)px[(y * W + x) * 3 + c]; };
    // corner: the clear colour (0.1, 0.2, 0.3) -> 26, 51, 77 (+-1); centre: inside the triangle, all channels lit
    if (abs(at(2, 2, 0) - 26) > 1 || abs(at(2, 2, 1) - 51) > 1 || abs(at(2, 2, 2) - 77) > 1) { printf("FAIL clear colour %d %d %d\n", at(2, 2, 0), at(2, 2, 1), at(2, 2, 2)); return 1; }
    if (at(128, 140, 0) < 40 || at(128, 140, 1) < 40 || at(128, 140, 2) < 40) { printf("FAIL triangle %d %d %d\n", at(128, 140, 0), at(128, 140, 1), at(128, 140, 2)); return 1; }
    if (argc >= 2) {
        FILE *o = fopen(argv[1], "wb");
        if (o) { fprintf(o, "P6\n%u %u\n255\n", W, H); fwrite(px.data(), 1, px.size(), o); fclose(o); }
    }
    IDXGIDevice *dx; IDXGIAdapter *ad; DXGI_ADAPTER_DESC desc = {}; char name[128] = "?";
    if (SUCCEEDED(dev->QueryInterface(__uuidof(IDXGIDevice), (void **)&dx)) && SUCCEEDED(dx->GetAdapter(&ad)) && SUCCEEDED(ad->GetDesc(&desc)))
        WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name, sizeof name, nullptr, nullptr);
    for (char *c = name; *c; c++) if (*c == ' ') *c = '_';
    printf("OK d3d11 %s %08x\n", name, sum);
    return 0;
}
