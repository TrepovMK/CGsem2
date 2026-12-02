Texture2D<float4> gCurrent : register(t0);
Texture2D<float4> gHistory : register(t1);
Texture2D<float2> gMotion : register(t2);
SamplerState gLinearClamp : register(s0);

cbuffer ResolveSettings : register(b0)
{
    uint gHasHistory;
    uint gReproject;
    uint gClampHistory;
    uint gShowMotion;
};

float4 Resolve(float4 position)
{
    int2 pixel = int2(position.xy);
    float2 motion = gMotion.Load(int3(pixel, 0));
    if (gShowMotion)
        return float4(saturate(0.5f + motion * 16.0f), 0.5f, 1.0f);

    float3 current = gCurrent.Load(int3(pixel, 0)).rgb;
    if (!gHasHistory)
        return float4(current, 1.0f);

    uint width, height;
    gCurrent.GetDimensions(width, height);
    float2 uv = position.xy / float2(width, height);
    // Keep the accumulation grid fixed as the projection samples move within a pixel.
    float2 historyUV = uv - (gReproject ? motion : float2(0.0f, 0.0f));
    if (any(historyUV < 0.0f) || any(historyUV >= 1.0f))
        return float4(current, 1.0f);

    float3 history = gHistory.SampleLevel(gLinearClamp, historyUV, 0).rgb;
    if (gClampHistory)
    {
        float3 minimum = current;
        float3 maximum = current;
        int2 lastPixel = int2(width, height) - 1;
        [unroll] for (int y = -1; y <= 1; ++y)
        {
            [unroll] for (int x = -1; x <= 1; ++x)
            {
                int2 neighbor = clamp(pixel + int2(x, y), int2(0, 0), lastPixel);
                float3 color = gCurrent.Load(int3(neighbor, 0)).rgb;
                minimum = min(minimum, color);
                maximum = max(maximum, color);
            }
        }
        history = clamp(history, minimum, maximum);
    }

    return float4(lerp(current, history, 0.9f), 1.0f);
}

void PS(float4 position : SV_Position, out float4 history : SV_Target0, out float4 display : SV_Target1)
{
    history = Resolve(position);
    if (gShowMotion)
    {
        display = history;
        return;
    }

    float3 radiance = max(history.rgb, 0.0f);
    float luminance = dot(radiance, float3(0.2126f, 0.7152f, 0.0722f));
    float3 mapped = radiance / (1.0f + luminance);
    float3 srgb = lerp(12.92f * mapped, 1.055f * pow(mapped, 1.0f / 2.4f) - 0.055f,
                      step(0.0031308f, mapped));
    display = float4(srgb, 1.0f);
}
