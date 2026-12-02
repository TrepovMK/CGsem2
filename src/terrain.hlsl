Texture2D gAlbedoMap : register(t0);
Texture2D gNormalMap : register(t1);
SamplerState gSampler : register(s0);

#include "motion.hlsli"

cbuffer cbPerObject : register(b0)
{
    float4x4 mWorld;
    float4x4 mWorldViewProj;
    float4 mUVTransform;
    float4 mCurtainParams;
    float4 mTerrainParams;
    float4x4 mCurrentUnjitteredWvp;
    float4x4 mPreviousUnjitteredWvp;
    float4 mPreviousCurtainParams;
};

struct VSInput
{
    float3 Pos : POSITION;
    float3 Normal : NORMAL;
    float2 Tex : TEXCOORD;
};

struct VSOutput
{
    float4 PosH : SV_POSITION;
    float3 WorldPos : POSITION0;
    float3 Normal : NORMAL0;
    float2 TexC : TEXCOORD0;
    float4 CurrentClip : TEXCOORD1;
    float4 PreviousClip : TEXCOORD2;
};

struct PSOutput
{
    float4 Albedo : SV_Target0;
    float4 Normal : SV_Target1;
    float Depth : SV_Target2;
    float2 Motion : SV_Target3;
};

VSOutput VS(VSInput vin)
{
    VSOutput vout;
    float4 worldPos = mul(float4(vin.Pos, 1.0f), mWorld);
    vout.PosH = mul(float4(vin.Pos, 1.0f), mWorldViewProj);
    vout.CurrentClip = mul(float4(vin.Pos, 1.0f), mCurrentUnjitteredWvp);
    vout.PreviousClip = mul(float4(vin.Pos, 1.0f), mPreviousUnjitteredWvp);
    vout.WorldPos = worldPos.xyz;
    vout.Normal = normalize(mul(vin.Normal, (float3x3)mWorld));
    vout.TexC = vin.Tex;
    return vout;
}

float3 LodColor(uint level)
{
    if (level == 0) return float3(0.10f, 0.20f, 1.00f);
    if (level == 1) return float3(0.10f, 0.90f, 0.95f);
    if (level == 2) return float3(0.20f, 0.95f, 0.25f);
    if (level == 3) return float3(1.00f, 0.85f, 0.10f);
    return float3(1.00f, 0.15f, 0.05f);
}

PSOutput PS(VSOutput pin)
{
    PSOutput pout;

    // Ограничиваем UV половиной текселя, чтобы на краях карты не было шва.
    uint width = 0;
    uint height = 0;
    gAlbedoMap.GetDimensions(width, height);
    float2 uv = (saturate(pin.TexC) * (float2(width, height) - 1.0f) + 0.5f) / float2(width, height);

    float4 albedo = gAlbedoMap.Sample(gSampler, uv);
    float3 normalW = normalize(pin.Normal);

    // Normals_Out.png хранит нормали в мировых осях (Y вверх), поэтому
    // TBN-базис не нужен. Для вертикальных шторок оставляем нормаль вершины.
    if (normalW.y > 0.2f)
    {
        float3 sampled = gNormalMap.Sample(gSampler, uv).xyz * 2.0f - 1.0f;
        if (dot(sampled, sampled) > 0.0001f)
        {
            normalW = normalize(sampled);
        }
    }

    if (mTerrainParams.x > 0.5f && mTerrainParams.x < 1.5f)
    {
        albedo = float4(normalW * 0.5f + 0.5f, 1.0f);
    }
    else if (mTerrainParams.x > 1.5f)
    {
        albedo = float4(LodColor((uint)mTerrainParams.y), 1.0f);
        normalW = normalize(pin.Normal);
    }

    pout.Albedo = albedo;
    pout.Normal = float4(normalW, 1.0f);
    pout.Depth = pin.PosH.z;
    pout.Motion = MotionVector(pin.CurrentClip, pin.PreviousClip);
    return pout;
}
