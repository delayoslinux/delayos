// Proton smoke test: D3D12 through vkd3d-proton, rendered off screen (no window: runs on lavapipe in a VM).
//   d3d12tri.exe out.ppm   one frame: clear + a colour-interpolated triangle, copied to a readback buffer,
//                          written as PPM; prints "OK d3d12 <checksum>" after checking known pixels
// The same picture as d3d11tri.exe, so the two outputs can be compared with each other as well.
//   d3d12tri.exe draws N K  N frames: reset + record a command list of K draws, each with its own root constants,
//                          execute, wait on a fence: vkd3d-proton's CPU-side work. "draws d3d12 N K <ms per frame>"
#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

static const char *kShader = R"(
struct VSOut { float4 pos : SV_Position; float3 col : COLOR; };
VSOut vs(uint id : SV_VertexID) {
    float2 p[3] = { float2(0.0, 0.8), float2(0.8, -0.8), float2(-0.8, -0.8) };
    float3 c[3] = { float3(1,0,0), float3(0,1,0), float3(0,0,1) };
    VSOut o; o.pos = float4(p[id], 0, 1); o.col = c[id]; return o;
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
    ID3D12Device *dev;
    CHECK(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), (void **)&dev));
    D3D12_COMMAND_QUEUE_DESC qd = {}; qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    ID3D12CommandQueue *queue; CHECK(dev->CreateCommandQueue(&qd, __uuidof(ID3D12CommandQueue), (void **)&queue));
    ID3D12CommandAllocator *alloc; CHECK(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator), (void **)&alloc));
    D3D12_HEAP_PROPERTIES hp = {}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC rd = {}; rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; rd.Width = W; rd.Height = H;
    rd.DepthOrArraySize = 1; rd.MipLevels = 1; rd.Format = DXGI_FORMAT_R8G8B8A8_UNORM; rd.SampleDesc.Count = 1;
    rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    const float clear[4] = { 0.1f, 0.2f, 0.3f, 1.0f };
    D3D12_CLEAR_VALUE cv = {}; cv.Format = rd.Format; memcpy(cv.Color, clear, sizeof clear);
    ID3D12Resource *rt;
    CHECK(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_RENDER_TARGET, &cv, __uuidof(ID3D12Resource), (void **)&rt));
    D3D12_DESCRIPTOR_HEAP_DESC dh = {}; dh.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV; dh.NumDescriptors = 1;
    ID3D12DescriptorHeap *heap; CHECK(dev->CreateDescriptorHeap(&dh, __uuidof(ID3D12DescriptorHeap), (void **)&heap));
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = heap->GetCPUDescriptorHandleForHeapStart();
    dev->CreateRenderTargetView(rt, nullptr, rtv);
    // root signature: 8 root constants at b0
    D3D12_ROOT_PARAMETER rp = {}; rp.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    rp.Constants.ShaderRegister = 0; rp.Constants.Num32BitValues = 8; rp.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    D3D12_ROOT_SIGNATURE_DESC rsd = {}; rsd.NumParameters = 1; rsd.pParameters = &rp;
    ID3DBlob *rsb, *rse;
    CHECK(D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1, &rsb, &rse));
    ID3D12RootSignature *rs; CHECK(dev->CreateRootSignature(0, rsb->GetBufferPointer(), rsb->GetBufferSize(), __uuidof(ID3D12RootSignature), (void **)&rs));
    ID3DBlob *vsb = compile("vs", "vs_5_0", kDrawShader), *psb = compile("ps", "ps_5_0", kDrawShader);
    if (!vsb || !psb) return 1;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pd = {};
    pd.pRootSignature = rs;
    pd.VS = { vsb->GetBufferPointer(), vsb->GetBufferSize() }; pd.PS = { psb->GetBufferPointer(), psb->GetBufferSize() };
    pd.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    pd.SampleMask = 0xffffffff;
    pd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID; pd.RasterizerState.CullMode = D3D12_CULL_MODE_NONE; pd.RasterizerState.DepthClipEnable = TRUE;
    pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pd.NumRenderTargets = 1; pd.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM; pd.SampleDesc.Count = 1;
    ID3D12PipelineState *pso; CHECK(dev->CreateGraphicsPipelineState(&pd, __uuidof(ID3D12PipelineState), (void **)&pso));
    ID3D12GraphicsCommandList *cl;
    CHECK(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc, pso, __uuidof(ID3D12GraphicsCommandList), (void **)&cl));
    CHECK(cl->Close());
    ID3D12Fence *fence; CHECK(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), (void **)&fence));
    HANDLE ev = CreateEventA(nullptr, FALSE, FALSE, nullptr);
    D3D12_VIEWPORT vp = { 0, 0, (float)W, (float)H, 0, 1 }; D3D12_RECT sc = { 0, 0, (LONG)W, (LONG)H };
    LARGE_INTEGER f, t0, t1; QueryPerformanceFrequency(&f);
    for (int i = 0; i < frames; i++) {
        if (i == 1) QueryPerformanceCounter(&t0);
        CHECK(alloc->Reset()); CHECK(cl->Reset(alloc, pso));
        cl->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        cl->ClearRenderTargetView(rtv, clear, 0, nullptr);
        cl->SetGraphicsRootSignature(rs); cl->RSSetViewports(1, &vp); cl->RSSetScissorRects(1, &sc);
        cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        for (int d = 0; d < k; d++) {
            float v[8] = { (d % 32) / 16.0f - 1.0f, (d / 32 % 32) / 16.0f - 1.0f, 0.04f, 0,
                           (d & 255) / 255.0f, (i & 255) / 255.0f, 0.5f, 1 };
            cl->SetGraphicsRoot32BitConstants(0, 8, v, 0);
            cl->DrawInstanced(3, 1, 0, 0);
        }
        CHECK(cl->Close());
        ID3D12CommandList *lists[] = { cl };
        queue->ExecuteCommandLists(1, lists);
        CHECK(queue->Signal(fence, i + 1)); CHECK(fence->SetEventOnCompletion(i + 1, ev));
        if (WaitForSingleObject(ev, 30000) != WAIT_OBJECT_0) { printf("FAIL fence timeout\n"); return 1; }
    }
    QueryPerformanceCounter(&t1);
    printf("draws d3d12 %d %d %.3f\n", frames, k, frames > 1 ? (t1.QuadPart - t0.QuadPart) * 1000.0 / f.QuadPart / (frames - 1) : 0.0);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc >= 4 && !strcmp(argv[1], "draws")) return draws(atoi(argv[2]), atoi(argv[3]));
    const UINT W = 256, H = 256, PITCH = W * 4;   // 1024: a multiple of D3D12_TEXTURE_DATA_PITCH_ALIGNMENT (256)
    ID3D12Device *dev;
    CHECK(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), (void **)&dev));
    D3D12_COMMAND_QUEUE_DESC qd = {}; qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    ID3D12CommandQueue *queue; CHECK(dev->CreateCommandQueue(&qd, __uuidof(ID3D12CommandQueue), (void **)&queue));
    ID3D12CommandAllocator *alloc; CHECK(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator), (void **)&alloc));

    // render target
    D3D12_HEAP_PROPERTIES hp = {}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC rd = {}; rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; rd.Width = W; rd.Height = H;
    rd.DepthOrArraySize = 1; rd.MipLevels = 1; rd.Format = DXGI_FORMAT_R8G8B8A8_UNORM; rd.SampleDesc.Count = 1;
    rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    const float clear[4] = { 0.1f, 0.2f, 0.3f, 1.0f };
    D3D12_CLEAR_VALUE cv = {}; cv.Format = rd.Format; memcpy(cv.Color, clear, sizeof clear);
    ID3D12Resource *rt;
    CHECK(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_RENDER_TARGET, &cv, __uuidof(ID3D12Resource), (void **)&rt));
    // readback buffer
    D3D12_HEAP_PROPERTIES rp = {}; rp.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC bd = {}; bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = PITCH * H; bd.Height = 1;
    bd.DepthOrArraySize = 1; bd.MipLevels = 1; bd.SampleDesc.Count = 1; bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ID3D12Resource *rb;
    CHECK(dev->CreateCommittedResource(&rp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, __uuidof(ID3D12Resource), (void **)&rb));
    // RTV
    D3D12_DESCRIPTOR_HEAP_DESC dh = {}; dh.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV; dh.NumDescriptors = 1;
    ID3D12DescriptorHeap *heap; CHECK(dev->CreateDescriptorHeap(&dh, __uuidof(ID3D12DescriptorHeap), (void **)&heap));
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = heap->GetCPUDescriptorHandleForHeapStart();
    dev->CreateRenderTargetView(rt, nullptr, rtv);

    // root signature (empty) and pipeline
    D3D12_ROOT_SIGNATURE_DESC rsd = {}; ID3DBlob *rsb, *rse;
    CHECK(D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1, &rsb, &rse));
    ID3D12RootSignature *rs; CHECK(dev->CreateRootSignature(0, rsb->GetBufferPointer(), rsb->GetBufferSize(), __uuidof(ID3D12RootSignature), (void **)&rs));
    ID3DBlob *vsb = compile("vs", "vs_5_0"), *psb = compile("ps", "ps_5_0");
    if (!vsb || !psb) return 1;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pd = {};
    pd.pRootSignature = rs;
    pd.VS = { vsb->GetBufferPointer(), vsb->GetBufferSize() }; pd.PS = { psb->GetBufferPointer(), psb->GetBufferSize() };
    pd.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    pd.SampleMask = 0xffffffff;
    pd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID; pd.RasterizerState.CullMode = D3D12_CULL_MODE_NONE; pd.RasterizerState.DepthClipEnable = TRUE;
    pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pd.NumRenderTargets = 1; pd.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM; pd.SampleDesc.Count = 1;
    ID3D12PipelineState *pso; CHECK(dev->CreateGraphicsPipelineState(&pd, __uuidof(ID3D12PipelineState), (void **)&pso));

    ID3D12GraphicsCommandList *cl;
    CHECK(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc, pso, __uuidof(ID3D12GraphicsCommandList), (void **)&cl));
    D3D12_VIEWPORT vp = { 0, 0, (float)W, (float)H, 0, 1 }; D3D12_RECT sc = { 0, 0, (LONG)W, (LONG)H };
    cl->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    cl->ClearRenderTargetView(rtv, clear, 0, nullptr);
    cl->SetGraphicsRootSignature(rs); cl->RSSetViewports(1, &vp); cl->RSSetScissorRects(1, &sc);
    cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cl->DrawInstanced(3, 1, 0, 0);
    D3D12_RESOURCE_BARRIER b = {}; b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; b.Transition.pResource = rt;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET; b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    cl->ResourceBarrier(1, &b);
    D3D12_TEXTURE_COPY_LOCATION src = {}, dst = {};
    src.pResource = rt; src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; src.SubresourceIndex = 0;
    dst.pResource = rb; dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    dst.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM; dst.PlacedFootprint.Footprint.Width = W;
    dst.PlacedFootprint.Footprint.Height = H; dst.PlacedFootprint.Footprint.Depth = 1; dst.PlacedFootprint.Footprint.RowPitch = PITCH;
    cl->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    CHECK(cl->Close());
    ID3D12CommandList *lists[] = { cl };
    queue->ExecuteCommandLists(1, lists);
    ID3D12Fence *fence; CHECK(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), (void **)&fence));
    HANDLE ev = CreateEventA(nullptr, FALSE, FALSE, nullptr);
    CHECK(queue->Signal(fence, 1)); CHECK(fence->SetEventOnCompletion(1, ev));
    if (WaitForSingleObject(ev, 30000) != WAIT_OBJECT_0) { printf("FAIL fence timeout\n"); return 1; }

    void *data; D3D12_RANGE r = { 0, PITCH * H }; CHECK(rb->Map(0, &r, &data));
    std::vector<unsigned char> px(W * H * 3); unsigned sum = 0;
    for (UINT y = 0; y < H; y++)
        for (UINT x = 0; x < W; x++) {
            const unsigned char *s = (const unsigned char *)data + y * PITCH + x * 4;
            for (int c = 0; c < 3; c++) { px[(y * W + x) * 3 + c] = s[c]; sum = sum * 16777619u ^ s[c]; }
        }
    D3D12_RANGE none = { 0, 0 }; rb->Unmap(0, &none);
    auto at = [&](UINT x, UINT y, int c) { return (int)px[(y * W + x) * 3 + c]; };
    if (abs(at(2, 2, 0) - 26) > 1 || abs(at(2, 2, 1) - 51) > 1 || abs(at(2, 2, 2) - 77) > 1) { printf("FAIL clear colour %d %d %d\n", at(2, 2, 0), at(2, 2, 1), at(2, 2, 2)); return 1; }
    if (at(128, 140, 0) < 40 || at(128, 140, 1) < 40 || at(128, 140, 2) < 40) { printf("FAIL triangle %d %d %d\n", at(128, 140, 0), at(128, 140, 1), at(128, 140, 2)); return 1; }
    if (argc >= 2) {
        FILE *o = fopen(argv[1], "wb");
        if (o) { fprintf(o, "P6\n%u %u\n255\n", W, H); fwrite(px.data(), 1, px.size(), o); fclose(o); }
    }
    printf("OK d3d12 %08x\n", sum);
    return 0;
}
