// The render target stores current UV minus previous UV, with Y pointing down.
float2 MotionVector(float4 currentClip, float4 previousClip)
{
    if (previousClip.w <= 0.00001f)
        return float2(2.0f, 2.0f); // Force rejection for points behind the old camera.

    float2 ndcDelta = currentClip.xy / currentClip.w - previousClip.xy / previousClip.w;
    return ndcDelta * float2(0.5f, -0.5f);
}
