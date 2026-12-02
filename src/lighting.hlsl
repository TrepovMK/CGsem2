#include "atmosphere.hlsli"

Texture2D gAlbedoMap : register(t0);
Texture2D gNormalMap : register(t1);
Texture2D gDepthMap : register(t2);
Texture2DArray gShadowMap : register(t3);
SamplerState gSampler : register(s0);
SamplerComparisonState gShadowSampler : register(s1);

cbuffer cbLighting : register(b0)
{
    float3 gLightPos;
    float gLightIntensity;
    float3 gLightColor;
    float gLightRange;
    float3 gLightDir;
    float gSpotAngle;
    float3 gAmbientColor;
    int gLightType;
    float3 gCameraPos;
    float padding;
};

cbuffer cbCamera : register(b1)
{
    float4x4 mInvViewProj;
    float3 mCameraPos;
    float padding1;
    float2 mScreenSize;
    float2 padding2;
    float3 gSunDirection;
    float gRayleighScale;
    float gMieCoefficient;
    uint gAtmosphereOnObjects;
    float2 gAtmospherePadding;
};

cbuffer cbShadow : register(b2)
{
    float4x4 gLightViewProj[3];
    float4 gCascadeSplits;
    float4 gLightDirection;
};

static const int kNumCascades = 3;
static const float kShadowMapSize = 1024.0f;

static const int LIGHT_AMBIENT = 0;
static const int LIGHT_DIRECTIONAL = 1;
static const int LIGHT_POINT = 2;
static const int LIGHT_SPOT = 3;

struct VSInput
{
    uint vertexId : SV_VertexID;
};

struct PSInput
{
    float4 PosH : SV_POSITION;
    float2 TexC : TEXCOORD;
};

float3 ReconstructWorldPos(float2 texCoord, float depth, float4x4 invViewProj)
{
    float x = texCoord.x * 2.0f - 1.0f;
    float y = (1.0f - texCoord.y) * 2.0f - 1.0f;
    float4 clipPos = float4(x, y, depth, 1.0f);
    float4 worldPos = mul(clipPos, invViewProj);
    return worldPos.xyz / max(worldPos.w, 1e-5f);
}

// Выбор каскада по линеаризованной глубине + PCF 3x3 через SampleCmp.
float ComputeShadowFactor(float3 worldPos, float3 normalW, float depth)
{
    const float nearZ = 0.1f;
    const float farZ = gCascadeSplits.z;
    float viewDepth = nearZ * farZ / (farZ - depth * (farZ - nearZ));

    int cascadeIndex = kNumCascades - 1;
    for (int i = 0; i < kNumCascades - 1; ++i)
    {
        if (viewDepth < ((i == 0) ? gCascadeSplits.x : ((i == 1) ? gCascadeSplits.y : gCascadeSplits.z)))
        {
            cascadeIndex = i;
            break;
        }
    }

    float4 shadowPos = mul(float4(worldPos, 1.0f), gLightViewProj[cascadeIndex]);
    float3 projCoords = shadowPos.xyz / max(shadowPos.w, 1e-5f);
    projCoords.xy = projCoords.xy * 0.5f + 0.5f;
    projCoords.y = 1.0f - projCoords.y;

    if (projCoords.x < 0.0f || projCoords.x > 1.0f ||
        projCoords.y < 0.0f || projCoords.y > 1.0f ||
        projCoords.z < 0.0f || projCoords.z > 1.0f)
    {
        return 1.0f;
    }

    float3 lightDir = normalize(-gLightDirection.xyz);
    float ndotl = saturate(dot(normalW, lightDir));
    // Bias с запасом под тексель 1024-карт + рост по каскадам (дальние каскады грубее).
    float bias = (0.0004f + (1.0f - ndotl) * 0.0015f) * (1.0f + 0.35f * (float)cascadeIndex);

    float shadow = 0.0f;
    float2 texelSize = 1.0f / kShadowMapSize;
    for (int x = -1; x <= 1; ++x)
    {
        for (int y = -1; y <= 1; ++y)
        {
            float2 offset = float2((float)x, (float)y) * texelSize;
            shadow += gShadowMap.SampleCmpLevelZero(
                gShadowSampler,
                float3(projCoords.xy + offset, (float)cascadeIndex),
                saturate(projCoords.z - bias));
        }
    }
    return shadow / 9.0f;
}

PSInput VS(VSInput vin)
{
    PSInput vout;
    float2 texCoord = float2((vin.vertexId << 1) & 2, vin.vertexId & 2);
    vout.TexC = texCoord;
    vout.PosH = float4(texCoord.x * 2.0f - 1.0f, -(texCoord.y * 2.0f - 1.0f), 0.0f, 1.0f);
    return vout;
}

float4 PS(PSInput pin) : SV_Target
{
    float4 albedo = gAlbedoMap.Sample(gSampler, pin.TexC);
    float3 normal = normalize(gNormalMap.Sample(gSampler, pin.TexC).xyz);
    float depth = gDepthMap.Load(int3(int2(pin.PosH.xy), 0)).r;
    float3 worldPos = ReconstructWorldPos(pin.TexC, depth, mInvViewProj);
    // Geometry and scattering distances both use metres.
    float3 viewSegment = worldPos - mCameraPos;
    float viewDistance = length(viewSegment);
    float3 viewDirection = viewSegment / max(viewDistance, 1e-5f);

    Atmosphere medium;
    medium.Rayleigh = float3(6.95e-6f, 1.18e-5f, 2.44e-5f) * gRayleighScale;
    medium.Mie = gMieCoefficient;
    medium.SunDirection = gSunDirection;
    medium.SunIntensity = 18.0f;

    if (depth >= 1.0f)
    {
        if (gLightType == LIGHT_AMBIENT)
            return float4(AtmosphereSky(medium, viewDirection), 0.0f);
        return 0.0f;
    }
    float3 result = float3(0.0f, 0.0f, 0.0f);

    if (gLightType == LIGHT_AMBIENT)
    {
        result = albedo.rgb * gAmbientColor;
    }
    else if (gLightType == LIGHT_DIRECTIONAL)
    {
        float3 lightDir = normalize(-gLightDir);
        float diff = max(dot(normal, lightDir), 0.0f);
        result = diff * gLightColor * gLightIntensity * albedo.rgb;
        // Каскадные тени с PCF только для направленного света.
        result *= ComputeShadowFactor(worldPos, normal, depth);
        if (gAtmosphereOnObjects)
            result *= SunIrradiance(medium) / medium.SunIntensity;
    }
    else if (gLightType == LIGHT_POINT)
    {
        float3 lightDir = gLightPos - worldPos;
        float distance = length(lightDir);
        lightDir = normalize(lightDir);
        float attenuation = 1.0f - saturate(distance / gLightRange);
        attenuation *= attenuation;
        float diff = max(dot(normal, lightDir), 0.0f);
        result = diff * gLightColor * gLightIntensity * albedo.rgb * attenuation;
    }
    else if (gLightType == LIGHT_SPOT)
    {
        float3 lightDir = gLightPos - worldPos;
        float distance = length(lightDir);
        lightDir = normalize(lightDir);
        float3 spotDir = normalize(gLightDir);
        float cosAngle = dot(lightDir, spotDir);
        float cosCone = cos(gSpotAngle * 0.5f);

        if (cosAngle > cosCone)
        {
            float attenuation = 1.0f - saturate(distance / gLightRange);
            attenuation *= attenuation;
            float spotFactor = saturate((cosAngle - cosCone) / (1.0f - cosCone));
            float diff = max(dot(normal, lightDir), 0.0f);
            result = diff * gLightColor * gLightIntensity * albedo.rgb * attenuation * spotFactor;
        }
    }

    if (gAtmosphereOnObjects)
    {
        result *= AtmosphereTransmittance(medium, viewDistance);
        // Add medium radiance once in the ambient draw of the additive lighting pass.
        if (gLightType == LIGHT_AMBIENT)
            result += SurfaceInScattering(medium, dot(viewDirection, medium.SunDirection), viewDistance);
    }

    return float4(result, 0.0f);
}
