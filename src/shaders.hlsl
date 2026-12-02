Texture2D gDiffuseMap : register(t0);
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
    float4 mDemoColor;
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

float3 AnimateCurtain(VSInput vin, float4 params)
{
    float pinned = saturate(vin.Tex.y);
    float freeEdge = 1.0f - pinned;
    float wavePhase = vin.Pos.x * params.z + vin.Pos.y * 1.35f + params.x * params.w;
    float secondaryPhase = vin.Pos.z * (params.z * 0.5f) - params.x * (params.w * 0.7f);
    float flutter = sin(wavePhase) + 0.5f * sin(secondaryPhase);

    float3 animatedPos = vin.Pos;
    animatedPos.z += flutter * params.y * freeEdge;
    animatedPos.x += cos(wavePhase * 0.6f) * (params.y * 0.35f) * freeEdge;

    return animatedPos;
}

VSOutput VS(VSInput vin)
{
    VSOutput vout;
    float3 animatedPos = AnimateCurtain(vin, mCurtainParams);
    float3 previousPos = AnimateCurtain(vin, mPreviousCurtainParams);
    vout.CurrentClip = mul(float4(animatedPos, 1.0f), mCurrentUnjitteredWvp);
    vout.PreviousClip = mul(float4(previousPos, 1.0f), mPreviousUnjitteredWvp);
    float4 worldPos = mul(float4(animatedPos, 1.0f), mWorld);
    vout.PosH = mul(float4(animatedPos, 1.0f), mWorldViewProj);
    vout.WorldPos = worldPos.xyz;
    vout.Normal = normalize(mul(vin.Normal, (float3x3)mWorld));
    vout.TexC = vin.Tex * mUVTransform.xy + mUVTransform.zw;

    return vout;
}

PSOutput PS(VSOutput pin)
{
    PSOutput pout;
    pout.Albedo = gDiffuseMap.Sample(gSampler, pin.TexC);
    if (mDemoColor.a > 0.0f)
        pout.Albedo = mDemoColor;
    pout.Normal = float4(normalize(pin.Normal), 1.0f);
    pout.Depth = pin.PosH.z;
    pout.Motion = MotionVector(pin.CurrentClip, pin.PreviousClip);
    return pout;
}

// Проход глубины для каскадных теневых карт: только позиция в light space.
struct ShadowVSInput
{
    float3 Pos : POSITION;
    float3 Normal : NORMAL;
    float2 Tex : TEXCOORD;
};

struct ShadowVSOut
{
    float4 PosH : SV_POSITION;
};

ShadowVSOut VS_Shadow(ShadowVSInput vin)
{
    ShadowVSOut vout;
    vout.PosH = mul(float4(vin.Pos, 1.0f), mWorldViewProj);
    return vout;
}
