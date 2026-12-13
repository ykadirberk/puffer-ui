// PufferUI SlangRHI 2D UI mesh and filtered-blit shader.
// Compiled through Slang into DXIL (D3D12), SPIR-V (Vulkan), DXBC (D3D11),
// MSL (Metal), or WGSL (WebGPU) depending on the active rhi::DeviceType.

struct VsIn
{
    float2 pos : POSITION;
    float2 uv  : TEXCOORD0;
    float4 col : COLOR0;
};

struct VsOut
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
    float4 col : COLOR0;
};

float2 invSize; // (2.0 / width, 2.0 / height)
Texture2D<float4> tex;
SamplerState samp;

[shader("vertex")]
VsOut vs_main(VsIn v)
{
    VsOut o;
    o.pos = float4(v.pos.x * invSize.x - 1.0,
                   1.0 - v.pos.y * invSize.y,
                   0.0, 1.0);
    o.uv = v.uv;
    o.col = v.col;
    return o;
}

[shader("fragment")]
float4 fs_main(VsOut i) : SV_Target
{
    return i.col * tex.Sample(samp, i.uv);
}
